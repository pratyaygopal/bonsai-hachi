#!/usr/bin/env python3
"""Compare the full FPGA C model with llama.cpp beyond the previous limits."""
import argparse
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
out = root / "build/small"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--u55c", action="store_true", help="use the banked U55C C model")
runner = out / ("hbm-sim" if parser.parse_args().u55c else "sim")
for prompt_tokens, output_tokens in ((520, 9), (32, 300)):
    ids = [1502, 25] + [13] * (prompt_tokens - 8) + [22691, 0, 128009, 72803, 25, 220]
    prompt = " ".join(map(str, ids))
    oracle = subprocess.check_output(
        [out / "tokens", root / "assets/bonsai-1.7b.gguf", "oracle-ids-stdin", str(output_tokens)],
        input=prompt, text=True, stderr=subprocess.DEVNULL,
    ).split()
    actual = subprocess.check_output(
        [runner, out / "weights.bin", str(output_tokens), "--stdin"],
        input=prompt, text=True,
    ).split()
    if len(actual) != output_tokens or actual != oracle:
        raise SystemExit(f"token mismatch with {prompt_tokens} prompt and {output_tokens} output tokens")
    print(f"{prompt_tokens} prompt tokens, {len(actual)} output IDs matched llama.cpp")

# Exhaust the host protocol without spending days running the model. The stub
# validates every input ID and the absolute start of every accelerator command.
for prompt_tokens, output_tokens in ((32768, 1), (1, 32768)):
    ids = [str((i + 1) % 127) for i in range(prompt_tokens)]
    text = subprocess.check_output(
        [out / "token-budget", out / "weights.bin", str(output_tokens), "--stdin"],
        input=" ".join(ids), text=True, stderr=subprocess.DEVNULL,
    )
    expected = [str((prompt_tokens + i + 1) % 127) for i in range(output_tokens)]
    if text.split() != expected:
        raise SystemExit("maximum token buffer or cross-command feedback mismatch")
    print(f"driver fixture passed with {prompt_tokens} prompt and {output_tokens} output tokens")
