#!/usr/bin/env python3
"""Compare the full FPGA C model with llama.cpp beyond the previous limits."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
out = root / "build/small"
for prompt_tokens, output_tokens in ((520, 9), (32, 300)):
    ids = [1502, 25] + [13] * (prompt_tokens - 8) + [22691, 0, 128009, 72803, 25, 220]
    prompt = " ".join(map(str, ids))
    oracle = subprocess.check_output(
        [out / "tokens", root / "assets/bonsai-1.7b.gguf", "oracle-ids-stdin", str(output_tokens)],
        input=prompt, text=True, stderr=subprocess.DEVNULL,
    ).split()
    actual = subprocess.check_output(
        [out / "sim", out / "weights.bin", str(output_tokens), "--stdin"],
        input=prompt, text=True,
    ).split()
    if len(actual) != output_tokens or actual != oracle:
        raise SystemExit(f"token mismatch with {prompt_tokens} prompt and {output_tokens} output tokens")
    print(f"{prompt_tokens} prompt tokens, {len(actual)} output IDs matched llama.cpp")
