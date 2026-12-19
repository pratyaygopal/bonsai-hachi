#!/usr/bin/env python3
"""Compare Bonsai and BitNet sequentially on the hft03 U55C."""
import argparse
import csv
import fcntl
import os
from pathlib import Path
import re
import socket
from statistics import mean
import subprocess
import sys
from tempfile import mkdtemp, TemporaryDirectory

ROOT = Path(__file__).resolve().parent
BITNET_URL = "https://github.com/kyleStadler1/fpga_transformer.git"
BITNET_REV = "09d36bc51ed6a0db78fa675fe3d731d209149810"
NUMBER = r"\d+(?:\.\d+)?(?:[eE][+-]?\d+)?"
# A fresh conversation per case. Only the follow-up uses retained history.
DIALOGUES = (
    (("short-answer", "What is 7 times 8? Answer with just the number."),),
    (("long-prefill", " ".join(f"Bin {i} holds {i + 12} bolts." for i in range(1, 41))
       + " How many bolts are in bin 25? Answer with just the number."),),
    (("explanation", "Explain how a bicycle's gears work to a beginner in five sentences."),
     ("follow-up", "Now summarize that explanation in one sentence.")),
)
FIELDS = ("model", "revision", "host", "scenario", "repeat", "samples", "output_limit", "output_tokens",
          "first_token_s", "decode_tok_s")


def bitnet_checkout(cache):
    repo = cache / BITNET_REV
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / "checkout.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not repo.exists():
            with TemporaryDirectory(dir=cache) as tmp:
                stage = Path(tmp) / "repo"
                subprocess.run(["git", "init", "-q", stage], check=True)
                subprocess.run(["git", "fetch", "--depth", "1", BITNET_URL, BITNET_REV],
                               cwd=stage, check=True)
                subprocess.run(["git", "checkout", "-q", "--detach", BITNET_REV], cwd=stage,
                               env={**os.environ, "GIT_LFS_SKIP_SMUDGE": "1"}, check=True)
                stage.rename(repo)
    return repo


def run_demo(repo, args, log, lines=()):
    print(f"Running bash demo.sh {' '.join(args)}  [{log}]", flush=True)
    with log.open("w") as out:
        status = subprocess.run(["bash", "demo.sh", *args], cwd=repo, text=True,
                                input="".join(line + "\n" for line in lines),
                                stdout=out, stderr=subprocess.STDOUT).returncode
    if status:
        raise ValueError(f"demo exited with status {status}. See {log}")
    return log.read_text(errors="replace")


def numeric_rows(model, output):
    separator = " mean decode: " if model == "Bonsai" else r" \| mean decode tokens/s: "
    unit = " tok/s" if model == "Bonsai" else ""
    matches = re.findall(r"^Context (\d+)" + separator + f"({NUMBER}){unit}$", output, re.M)
    if [n for n, _ in matches] != ["8", "32"]:
        raise ValueError("missing or unexpected numeric benchmark summaries")
    for context, rate in matches:
        yield dict(scenario="numeric-" + context, samples=2, output_limit=9,
                   output_tokens=9, decode_tok_s=float(rate))


def chat_plan(repeats):
    lines, labels = [], []
    for repeat in range(1, repeats + 1):
        for dialogue in DIALOGUES:
            lines.append("/reset")
            for scenario, prompt in dialogue:
                lines.append(prompt)
                labels.append((scenario, repeat))
    return lines + ["/quit"], labels


def chat_rows(model, output, labels, limit):
    if model == "Bonsai":
        pattern = rf"^\[(\d+) output tokens, first token ({NUMBER}) s, decode (?:({NUMBER}) tok/s|n/a)\]$"
    else:
        pattern = (rf"^\[(\d+) tokens \| first token ({NUMBER}) s \| decode "
                   rf"(?:({NUMBER}) tok/s|n/a \(one token\)) \| generation {NUMBER} s \| context \d+/4096\]$")
    measurements = re.findall(pattern, output, re.M)
    if len(measurements) != len(labels):
        raise ValueError(f"expected {len(labels)} chat replies, found {len(measurements)}")
    for (scenario, repeat), (count, first, rate) in zip(labels, measurements):
        if not 1 <= int(count) <= limit:
            raise ValueError(f"unexpected output length for {scenario}: {count}")
        yield dict(scenario=scenario, repeat=repeat, samples=1, output_limit=limit,
                   output_tokens=int(count), first_token_s=float(first),
                   decode_tok_s=float(rate) if rate else None)


def print_summary(rows):
    def cell(samples, metric):
        values = [r[metric] for r in samples if r.get(metric) is not None]
        return f"{mean(values):.3f}" if values else "—"

    models = list(dict.fromkeys(r["model"] for r in rows))
    columns = [(model, metric, unit) for metric, unit in
               (("first_token_s", "first s"), ("decode_tok_s", "tok/s")) for model in models]
    print("\n" + f"{'Scenario':<14}" + "".join(f"{model + ' ' + unit:>16}" for model, _, unit in columns))
    for name in dict.fromkeys(r["scenario"] for r in rows):
        values = []
        for model, metric, _ in columns:
            samples = [r for r in rows if r["model"] == model and r["scenario"] == name]
            values.append(cell(samples, metric))
        print(f"{name:<14}" + "".join(f"{value:>16}" for value in values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", choices=("bonsai", "bitnet", "both"), default="both")
    parser.add_argument("--bitnet-dir", type=Path, help="reuse an existing BitNet u55c-demo checkout")
    parser.add_argument("--suite", choices=("all", "numeric", "chat"), default="all")
    parser.add_argument("--tokens", type=int, default=32, help="per-reply chat cap, 1–4096 (default 32)")
    parser.add_argument("--chat-repeats", type=int, default=2, help="chat trials per scenario (default 2)")
    parser.add_argument("--output-dir", type=Path, default=ROOT / "build/hft-comparison",
                        help="parent directory for per-run CSV and logs")
    args = parser.parse_args()
    if not 1 <= args.tokens <= 4096 or args.chat_repeats < 1:
        parser.error("use 1–4096 tokens and at least one chat repeat")
    if args.model == "both" and os.environ.get("BONSAI_HFT_BDF", "0000:83:00.1") != "0000:83:00.1":
        parser.error("both demos must use the hft03 device 0000:83:00.1")
    targets = []
    if args.model in ("both", "bonsai"):
        targets.append(("Bonsai", ROOT))
    if args.model in ("both", "bitnet"):
        bitnet = args.bitnet_dir.resolve() if args.bitnet_dir else bitnet_checkout(ROOT / "build/bitnet-demo")
        if not (bitnet / "artifacts/u55c-banked16/bitnet_u55c.xclbin").is_file():
            parser.error(f"BitNet banked image missing under {bitnet}. Use its u55c-demo checkout.")
        targets.append(("BitNet", bitnet))
    args.output_dir.mkdir(parents=True, exist_ok=True)
    out = Path(mkdtemp(prefix="run-", dir=args.output_dir.resolve()))
    host = socket.gethostname()
    print(f"Host {host} | results {out}", flush=True)
    rows = []
    with (out / "measurements.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=FIELDS)
        writer.writeheader()
        for model, repo in targets:
            rev = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=repo, text=True).strip()
            for suite in ("numeric", "chat"):
                if args.suite not in ("all", suite):
                    continue
                log = out / f"{model.lower()}-{suite}.log"
                if suite == "numeric":
                    data = run_demo(repo, ["banked", "bench"], log)
                    records = numeric_rows(model, data)
                else:
                    lines, labels = chat_plan(args.chat_repeats)
                    data = run_demo(repo, ["chatbot", str(args.tokens)], log, lines)
                    records = chat_rows(model, data, labels, args.tokens)
                try:
                    batch = [dict(model=model, revision=rev, host=host, **record)
                             for record in records]
                except ValueError as error:
                    raise ValueError(f"{error}. See {log}") from error
                writer.writerows(batch)
                f.flush()
                rows.extend(batch)
    print_summary(rows)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
