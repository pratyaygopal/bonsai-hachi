#!/usr/bin/env python3
"""Run single-stream greedy generation and compare FPGA output with llama.cpp."""
import argparse
import codecs
from contextlib import ExitStack
import os
import platform
from pathlib import Path
import shlex
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
LOCAL_BOARD = platform.machine() == "aarch64" and (HERE / "board-runner").exists()
ROOT = HERE.parent
OUT = ROOT / "build/small"
MODEL = ROOT / "assets/bonsai-1.7b.gguf"
CONTEXT = 32768  # qwen3.context_length in the pinned checkpoint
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
    if not LOCAL_BOARD and mode in ("text", "ids") and (OUT / "vocab.gguf").is_file():
        model = OUT / "vocab.gguf"
    if LOCAL_BOARD and mode.startswith(("oracle","score")):
        model = HERE / "bonsai-1.7b.gguf"
        if not model.is_file():
            raise ValueError("the board CPU reference needs bonsai-1.7b.gguf in the installed directory")
    if mode=="text":
        return subprocess.check_output([binary,model,mode,*map(str,args)],text=True,
                                       stderr=subprocess.DEVNULL)
    prompt,*values=args
    return subprocess.check_output([binary,model,mode+"-stdin",*map(str,values)],input=str(prompt),
                                   text=True,stderr=subprocess.DEVNULL)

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
    cmd = shlex.join(["./tokens-arm", "bonsai-1.7b.gguf", mode+"-stdin", *map(str,values)])
    return subprocess.check_output([*ssh,args.board,"cd ~/bonsai-kv260/small && "+cmd],
                                   input=prompt,text=True,stderr=subprocess.DEVNULL)

def output_chunks(cmd, session, ids, limit):
    if session is not None:
        session.stdin.write((" ".join([str(limit), *ids]) + "\n").encode())
        session.stdin.flush()
        for line in session.stdout:
            if line == b"DONE\n":
                return
            yield line
        raise RuntimeError("U55C session stopped before the request completed")
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while chunk := os.read(proc.stdout.fileno(), 65536):
            yield chunk
        if proc.wait():
            raise RuntimeError("generation failed")

def run(args, prompt, n, verify=False, context=None):
    ids = list(map(str,prompt)) if isinstance(prompt,list) else tokens("ids", prompt).split()
    if not 1 <= len(ids) <= CONTEXT:
        raise ValueError(f"prompt uses {len(ids):,} positions, hardware limit is {CONTEXT:,}")
    available=CONTEXT-len(ids)+1
    n=available if n is None else min(n,available)
    if context is not None and len(ids) != context:
        raise ValueError(f"tokenizer returned {len(ids)} tokens for the {context}-token case")
    stream=args.mode in ("chat","complete")
    flags=["--stream"] if stream else []
    if args.u55c:
        cmd = [OUT / "xrt-runner", args.u55c, *flags, OUT / "weights.bin", str(n), *ids]
    elif args.sim or args.u55c_sim:
        runner = "hbm-sim" if args.u55c_sim else "sim"
        cmd = [OUT / runner, *flags, OUT / "weights.bin", str(n), *ids]
    elif LOCAL_BOARD:
        cmd = ["sudo", HERE / "board-runner", *flags, HERE / "weights.bin", str(n), *ids]
    else:
        ssh = ["ssh"]
        if cfg := os.getenv("BONSAI_SSH_CONFIG"):
            ssh += ["-F", cfg]
        # SSH sends a single remote command argument. Large lists exceed the
        # Linux per-argument limit. Upload them over standard input while
        # keeping a terminal available to sudo.
        if sum(len(i)+1 for i in ids)>48000:
            path=subprocess.check_output([*ssh,args.board,
                'umask 077; f=$(mktemp /tmp/bonsai-ids.XXXXXXXXXX) && cat > "$f" && echo "$f"'],
                input=" ".join(ids),text=True).strip()
            if not re.fullmatch(r"/tmp/bonsai-ids\.[A-Za-z0-9]+",path):
                raise RuntimeError("board failed to stage token IDs")
            remote=f"trap 'rm -f {path}' EXIT; "+shlex.join(["sudo","./board-runner",*flags,"weights.bin",str(n),"--stdin"])+f" < {path}"
        else:
            remote=shlex.join(["sudo","./board-runner",*flags,"weights.bin",str(n),*ids])
        cmd = [*ssh, "-t", args.board, "cd ~/bonsai-kv260/small && " + remote]
    # A PTY can merge the board's stdout and stderr. Parse the numeric ID line
    # and preserve timing, authentication prompts and status in the terminal.
    generated=[]
    pieces=[]
    decoder=codecs.getincrementaldecoder("utf-8")(errors="replace")
    with ExitStack() as stack:
        if stream:
            binary=HERE/"tokens-arm" if LOCAL_BOARD else OUT/"tokens"
            vocab=HERE/"vocab.gguf" if LOCAL_BOARD else OUT/"vocab.gguf"
            detok=stack.enter_context(subprocess.Popen([binary,vocab,"text-lines"],
                stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL))
        pending=b""
        for chunk in output_chunks(cmd, getattr(args, "session", None), ids, n):
            lines=(pending+chunk).split(b"\n")
            pending=lines.pop()
            for line in lines:
                fields=line.split()
                if stream and len(fields)==2 and fields[0]==b"TOKEN" and fields[1].isdigit():
                    generated.append(fields[1].decode())
                    detok.stdin.write(fields[1]+b"\n")
                    detok.stdin.flush()
                    framed=detok.stdout.readline()
                    if not framed: raise RuntimeError("tokenizer stopped during generation")
                    piece=decoder.decode(bytes.fromhex(framed.decode()))
                    pieces.append(piece)
                    print(piece,end="",flush=True)
                elif fields and all(s.isdigit() for s in fields):
                    generated=[s.decode() for s in fields]
                elif line.strip():
                    print(line.decode(errors="replace").rstrip(),file=sys.stderr,flush=True)
            if b"password" in pending.lower() and pending.rstrip().endswith(b":"):
                sys.stderr.buffer.write(pending)
                sys.stderr.buffer.flush()
                pending=b""
        if stream:
            detok.stdin.close()
            if detok.wait(): raise RuntimeError("tokenizer failed")
        if not generated: raise RuntimeError("generation failed")
    if stream:
        tail=decoder.decode(b"",final=True)
        print(tail,flush=True)
        return "".join(pieces)+tail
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
    target = p.add_mutually_exclusive_group()
    target.add_argument("--sim", action="store_true")
    target.add_argument("--u55c-sim", action="store_true", help="run the HBM kernel in C simulation")
    target.add_argument("--u55c", metavar="XCLBIN", help="run on a local Alveo U55C using XRT")
    p.add_argument("--bitnet-prompts", action="store_true", help="use the RC7 numeric benchmark inputs")
    p.add_argument("--reference", choices=["host","board"], default="board" if LOCAL_BOARD else "host")
    p.add_argument("--tokens", type=lambda s: None if s.lower()=="max" else int(s), default=None,
                   help="maximum generated tokens (default: all remaining positions, until EOS)")
    p.add_argument("mode", choices=["bench", "chat", "complete", "verify"])
    p.add_argument("prompt", nargs="?")
    a = p.parse_args()
    if a.tokens is not None and not 1 <= a.tokens <= CONTEXT:
        p.error(f"--tokens must be max or between 1 and {CONTEXT}")
    if a.prompt=="-" and a.mode in ("chat","complete"):
        a.prompt=sys.stdin.read()
        if not a.prompt: p.error("standard input contains no prompt")
    with ExitStack() as stack:
        a.session = None
        if (a.u55c or a.u55c_sim) and (a.mode == "bench" or (a.mode == "chat" and not a.prompt)):
            cmd = [OUT / "xrt-runner", a.u55c] if a.u55c else [OUT / "hbm-sim"]
            cmd.append("--session")
            if a.mode == "chat":
                cmd.append("--stream")
            a.session = stack.enter_context(subprocess.Popen([*cmd, OUT / "weights.bin"],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE))
            stack.callback(a.session.stdin.close)
            if a.session.stdout.readline() != b"READY\n":
                raise RuntimeError("U55C model upload failed")
        dispatch(a, p)

def dispatch(a, p):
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
        run(a,a.prompt,a.tokens)
    elif a.prompt:
        run(a,template([("user",a.prompt)]),a.tokens)
    else:
        history=[]
        while True:
            try: question=input("You> ")
            except EOFError: break
            if question in ("/exit","/quit"): break
            if question in ("/clear","/reset"): history=[]; continue
            if not question.strip(): continue
            turns=history+[("user",question)]
            if a.u55c or a.u55c_sim:
                print("Bonsai> ", end="", flush=True)
            try: answer=run(a,template(turns),a.tokens)
            except ValueError as exc: print(exc,file=sys.stderr); continue
            history=turns+[("assistant",answer)]
if __name__=="__main__":
    try:
        main()
    except ValueError as exc:
        raise SystemExit(str(exc))
