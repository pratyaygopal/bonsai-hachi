#!/usr/bin/env python3
"""Run single-stream greedy generation and check the KV260 against llama.cpp."""
import argparse
import os
import platform
from pathlib import Path
import shlex
import subprocess
import sys

HERE = Path(__file__).resolve().parent
LOCAL_BOARD = platform.machine() == "aarch64" and (HERE / "board-runner").exists()
ROOT = HERE.parent
OUT = ROOT / "build/small"
MODEL = ROOT / "assets/bonsai-1.7b.gguf"
CASES = {
    8: "The first ten prime numbers in order are",
    32: ("A list of the planets in order from the Sun starts with Mercury, Venus, Earth, "
         "and Mars. Continue the list with the four remaining outer planets in order"),
}
# Numeric stimuli from the project's published RC7 clean profile.
BITNET_CASES = {n: [1502,25] + [13]*(n-8) + [22691,0,128009,72803,25,220] for n in (8,32)}

def tokens(mode, *args):
    binary = HERE / "tokens-arm" if LOCAL_BOARD else OUT / "tokens"
    model = HERE / "vocab.gguf" if LOCAL_BOARD else MODEL
    if LOCAL_BOARD and mode.startswith(("oracle","score")):
        model = HERE / "bonsai-1.7b.gguf"
        if not model.is_file():
            raise ValueError("the board CPU reference needs bonsai-1.7b.gguf in the installed directory")
    return subprocess.check_output([binary, model, mode, *map(str, args)],
                                   text=True, stderr=subprocess.DEVNULL)

def template(turns):
    return "".join(f"<|im_start|>{role}\n{text}<|im_end|>\n" for role, text in turns) + \
        "<|im_start|>assistant\n<think>\n\n</think>\n\n"

def reference(args, mode, prompt, *values):
    if isinstance(prompt,list):
        prompt = " ".join(map(str,prompt))
        mode += "-ids"
    if args.reference == "host" or LOCAL_BOARD:
        return tokens(mode, prompt, *values)
    ssh = ["ssh"]
    if cfg := os.getenv("BONSAI_SSH_CONFIG"):
        ssh += ["-F", cfg]
    cmd = shlex.join(["./tokens-arm", "bonsai-1.7b.gguf", mode, prompt, *map(str,values)])
    return subprocess.check_output([*ssh,args.board,"cd ~/bonsai-kv260/small && "+cmd],
                                   text=True,stderr=subprocess.DEVNULL)

def run(args, prompt, n, verify=False, context=None):
    ids = list(map(str,prompt)) if isinstance(prompt,list) else tokens("ids", prompt).split()
    if len(ids) + n - 1 > 256:
        raise ValueError("prompt and generation exceed the 256-token hardware context")
    if context is not None and len(ids) != context:
        raise ValueError(f"tokenizer returned {len(ids)} tokens for the {context}-token case")
    if args.sim:
        cmd = [OUT / "sim", OUT / "weights.bin", str(n), *ids]
    elif LOCAL_BOARD:
        cmd = ["sudo", HERE / "board-runner", HERE / "weights.bin", str(n), *ids]
    else:
        ssh = ["ssh"]
        if cfg := os.getenv("BONSAI_SSH_CONFIG"):
            ssh += ["-F", cfg]
        remote = shlex.join(["sudo", "./board-runner", "weights.bin", str(n), *ids])
        cmd = [*ssh, "-t", args.board, "cd ~/bonsai-kv260/small && " + remote]
    # A PTY can merge the board's stdout and stderr. Parse the numeric ID line
    # and preserve timing, authentication prompts and status in the terminal.
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    transcript = bytearray()
    pending = b""
    while chunk := os.read(proc.stdout.fileno(), 4096):
        transcript.extend(chunk)
        if not args.sim and not LOCAL_BOARD:
            lines = (pending + chunk).split(b"\n")
            pending = lines.pop()
            for line in lines:
                if line.strip() and not all(s.isdigit() for s in line.split()):
                    print(line.decode(errors="replace").rstrip(),file=sys.stderr,flush=True)
            if b"password" in pending.lower() and pending.rstrip().endswith(b":"):
                sys.stderr.buffer.write(pending)
                sys.stderr.buffer.flush()
                pending = b""
    generated = None
    for line in transcript.decode(errors="replace").splitlines():
        parts = line.strip().split()
        if parts and all(s.isascii() and s.isdecimal() for s in parts):
            generated = parts
    if proc.wait() or not generated:
        raise RuntimeError("generation failed")
    if verify:
        ref = reference(args, "oracle", prompt, n).split()
        if generated != ref:
            scores = reference(args, "score", prompt, *generated).strip()
            raise ValueError(f"generated {generated}, reference {ref}\n"
                             f"chosen, CPU best, CPU rank, logit gap on that prefix\n{scores}")
        print("Matched llama.cpp token IDs " + " ".join(ref), file=sys.stderr, flush=True)
    return tokens("text", *generated)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--board", default="ubuntu@10.42.0.104")
    p.add_argument("--sim", action="store_true")
    p.add_argument("--bitnet-prompts", action="store_true", help="use the RC7 numeric benchmark inputs")
    p.add_argument("--reference", choices=["host","board"], default="board" if LOCAL_BOARD else "host")
    p.add_argument("--tokens", type=int, default=24)
    p.add_argument("mode", choices=["bench", "chat", "complete", "verify"])
    p.add_argument("prompt", nargs="?")
    a = p.parse_args()
    if not 1 <= a.tokens <= 256:
        p.error("--tokens must be between 1 and 256")
    if a.mode in ("bench","verify"):
        errors = []
        for length, prompt in (BITNET_CASES if a.bitnet_prompts else CASES).items():
            for _ in range(2 if a.mode=="bench" else 1):
                try:
                    print(run(a,prompt,9,True,length),flush=True)
                except ValueError as exc:
                    errors.append(str(exc))
                    print(exc,file=sys.stderr)
        if a.mode=="verify":
            print(run(a,template([("user","What is 2 + 2? Answer with just the number.")]),4,True))
        if errors: raise SystemExit(1)
    elif a.mode=="complete":
        if not a.prompt: p.error("complete needs a prompt")
        print(run(a,a.prompt,a.tokens))
    elif a.prompt:
        print(run(a,template([("user",a.prompt)]),a.tokens))
    else:
        history=[]
        while True:
            try: question=input("You> ")
            except EOFError: break
            if question=="/exit": break
            if question=="/clear": history=[]; continue
            turns=history+[("user",question)]
            try: answer=run(a,template(turns),a.tokens)
            except ValueError as exc: print(exc,file=sys.stderr); continue
            print(answer,flush=True)
            history=turns+[("assistant",answer)]
if __name__=="__main__":
    main()
