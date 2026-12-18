#!/usr/bin/env python3
"""Export the pinned Bonsai 1.7B checkpoint into the FPGA's striped DDR layout."""
import argparse
import hashlib
import lzma
import os
import sys
from pathlib import Path

import numpy as np

root = Path(__file__).resolve().parents[1]
gguf_src = os.environ.get("BONSAI_GGUF_PY") or next((root / "build").glob("llama.cpp-*/gguf-py"))
sys.path.insert(0, str(gguf_src))
from gguf.gguf_reader import GGUFReader

model = root / "assets/bonsai-1.7b.gguf"
digest = "6d0ecb3d9055969b5cde332b6fdb60e67ed3599e9f73e56b977731e1467e5c91"
with model.open("rb") as f:
    sha = hashlib.sha256()
    for chunk in iter(lambda: f.read(1 << 20), b""):
        sha.update(chunk)
    if sha.hexdigest() != digest:
        raise ValueError("unexpected 1.7B checkpoint")
reader = GGUFReader(model)
tensors = {t.name: t for t in reader.tensors}
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--output", type=Path, default=root / "build/small")
out = parser.parse_args().output
out.mkdir(parents=True, exist_ok=True)
# Keep the actual tokenizer and chat metadata on the board without a second
# 490 MB copy of the projection tensors.
with model.open("rb") as src:
    vocab = bytearray(src.read(min(t.field.offset for t in reader.tensors)))
vocab[8:16] = bytes(8)
vocab.extend(bytes((-len(vocab)) % 32))
(out / "vocab.gguf").write_bytes(vocab)
constants = {}
with (out / "weights.bin.tmp").open("wb") as f:
    def mark(name):
        f.write(bytes((-f.tell()) % 256))
        return f.tell() // 16

    def write(name, tensor, matrix=False):
        address = mark(name)
        t = tensors[tensor + ".weight"]
        if not matrix:
            f.write(t.data.tobytes())
            return address
        width, rows = map(int, t.shape)
        assert t.tensor_type.name == 'Q2_0' and width % 64 == 0
        groups = width // 64
        # Consecutive quarters use separate AXI ports. Pad the tied vocabulary head.
        padded = (rows + 63) // 64 * 64
        data = np.zeros((padded, groups, 18), dtype=np.uint8)
        data[:rows] = t.data.reshape(rows, groups, 18)
        for tile in data.reshape(-1, 16, groups, 18):
            codes = tile[:, :, 2:]
            if np.any(codes & (codes >> 1) & 0x55):
                raise ValueError(f"non-ternary code in {tensor}")
            scales = tile[:, :, 0].astype(np.uint16) | (tile[:, :, 1].astype(np.uint16) << 8)
            if np.any((scales & 0x7c00) == 0x7c00):
                raise ValueError(f"non-finite projection scale in {tensor}")
            blocks = tile.transpose(1, 0, 2)
            words = np.empty((groups, 18, 16), dtype=np.uint8)
            words[:, :2] = blocks[:, :, :2].reshape(groups, 2, 16)
            words[:, 2:] = blocks[:, :, 2:]
            f.write(words.tobytes())
        return address

    context = int(reader.fields['qwen3.context_length'].contents())
    assert context == 32768
    constants['CONTEXT'] = context
    constants['EXACT_PREFIX'] = 512
    constants['HEAD'] = write('head', 'token_embd', True)
    constants['FINAL_NORM'] = write('norm', 'output_norm')
    constants['ROPE'] = mark('rope')
    # Use the exact FP32 YaRN values from the validated image. Host libm and
    # NumPy SIMD dispatch can round some entries to different FP32 values.
    with lzma.open(root / "artifacts/small/rope-f32le.xz") as src:
        rope = src.read()
    if len(rope) != context * 64 * 2 * 4 or hashlib.sha256(rope).hexdigest() != (
        "8c1f8f542a140d1566e8566394e17936c42f7e3ade7285fe646bd7c12815b59d"
    ):
        raise ValueError("unexpected 32K rotary table")
    f.write(rope)
    names = ['attn_norm','attn_q_norm','attn_k_norm','ffn_norm','attn_q','attn_k',
             'attn_v','attn_output','ffn_gate','ffn_up','ffn_down']
    for layer in range(28):
        base = mark('layer')
        if layer == 0:
            constants['LAYERS'] = base
        if layer == 1:
            constants['LAYER_STRIDE'] = base - constants['LAYERS']
        for j, name in enumerate(names):
            rel = write(name, f'blk.{layer}.{name}', j >= 4) - base
            if layer == 0:
                constants[name.upper()] = rel
            assert constants[name.upper()] == rel
        if layer:
            assert base == constants['LAYERS'] + layer * constants['LAYER_STRIDE']
    constants['KV'] = mark('kv')
    constants['MAIL'] = constants['KV'] + 28 * 8 * (512*64 + (context-512)*13)
    assert (constants['MAIL'] + 2*context + 1)*16 <= 2**31 - 4096
header = "#pragma once\nnamespace layout {\n" + "".join(
    f"constexpr unsigned {k} = {v};\n" for k,v in constants.items()) + "}\n"
(out / 'layout.h').write_text(header)
(out / 'weights.bin.tmp').replace(out / 'weights.bin')
print(header)
