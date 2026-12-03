#!/usr/bin/env python3
"""Losslessly pack the pinned GGUF's projection tensors for the Bonsai FPGA."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
LOCK = dict(line.split("=", 1) for line in (ROOT / "sources.env").read_text().splitlines())
PACKED = ROOT / "assets" / LOCK["TRIT_FILE"]


def pack():
    sys.path.insert(0, str(ROOT / "build" / ("llama.cpp-" + LOCK["LLAMA_REV"]) / "gguf-py"))
    import numpy as np
    from gguf import GGUFReader

    src = ROOT / "assets" / LOCK["MODEL_LOCAL"]
    with src.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != LOCK["MODEL_SHA"]:
            raise ValueError("GGUF hash differs from sources.env")
    reader = GGUFReader(src)
    # A group of five consecutive two-bit fields indexes this small table.
    table = np.full(1024, 255, dtype=np.uint8)
    for packed in range(243):
        value = packed
        code = 0
        for lane in range(5):
            code |= (value % 3) << (2 * lane)
            value //= 3
        table[code] = packed

    raw_bytes = 0
    tmp = tempfile.NamedTemporaryFile(dir=PACKED.parent, prefix=".trit-", delete=False)
    try:
        with tmp as out:
            for t in sorted(reader.tensors, key=lambda t: t.data_offset):
                if t.tensor_type.name != "Q2_0" or t.name == "token_embd.weight":
                    continue
                blocks = t.data.reshape(-1, 18)
                # Every requested tile begins on a GGUF block boundary.
                # This mapping also works for subranges inside the tensor.
                out.seek(t.data_offset * 5 // 6)
                for start in range(0, len(blocks), 131072):
                    q = blocks[start:start + 131072]
                    d = np.empty((len(q), 15), dtype=np.uint8)
                    d[:, :2] = q[:, :2]
                    for group in range(12):
                        byte, shift = divmod(10 * group, 8)
                        pair = q[:, 2+byte].astype(np.uint16)
                        pair |= q[:, 3+byte].astype(np.uint16) << 8
                        d[:, 2+group] = table[(pair >> shift) & 1023]
                    d[:, 14] = table[q[:, 17]]
                    if (d[:, 2:] == 255).any():
                        raise ValueError(f"non-ternary weight in {t.name}")
                    out.write(d.tobytes())
                raw_bytes += blocks.nbytes
        if raw_bytes != 7199539200:
            raise ValueError(f"unexpected projection inventory: {raw_bytes} bytes")
        with open(tmp.name, "rb") as f:
            digest = hashlib.file_digest(f, "sha256").hexdigest()
        if digest != LOCK["TRIT_SHA"]:
            raise ValueError("packed weights differ from the pinned conversion")
        os.replace(tmp.name, PACKED)
        print(f"{raw_bytes:,} projection bytes -> {raw_bytes*5//6:,}; file SHA-256 {digest}", flush=True)
    finally:
        Path(tmp.name).unlink(missing_ok=True)


if __name__ == "__main__":
    pack()
