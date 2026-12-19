"""Run the numeric demo, checked benchmark or chat on one resident Bonsai kernel."""
import csv
from pathlib import Path
from statistics import mean
import subprocess
import sys

SMALL = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SMALL))
from demo import CONTEXT, template


def generate(worker, prompt, limit, on_token=None):
    worker.stdin.write(" ".join(map(str, [limit, *prompt])) + "\n")
    worker.stdin.flush()
    ids = []
    timing = None
    for line in worker.stdout:
        fields = line.split()
        if fields[:1] == ["TOKEN"] and len(fields) == 2 and on_token:
            token = int(fields[1])
            ids.append(token)
            on_token(token)
        elif fields[:1] == ["TIMING"] and len(fields) == 3:
            timing = tuple(map(float, fields[1:]))
        elif fields == ["DONE"]:
            if not (0 < len(ids) <= limit and timing is not None):
                raise RuntimeError("incomplete generation result")
            return ids, timing
        elif not on_token and fields and all(s.isdecimal() for s in fields):
            ids = list(map(int, fields))
        else:
            raise RuntimeError(f"unexpected kernel runner output: {line.strip()}")
    raise RuntimeError("kernel runner exited during generation")


def checked(worker, label, prompt, wanted):
    actual, (prefill, decode) = generate(worker, prompt, len(wanted))
    if actual != wanted:
        raise RuntimeError(f"{label}: expected {wanted}, got {actual}")
    rate = (len(actual) - 1) / decode if decode else 0
    print(f"{label} PASS: {actual}  prefill {prefill:.3f} s, decode {rate:.3f} tok/s", flush=True)
    return rate


def benchmark(worker):
    with (SMALL.parent / "results/u55c/tokens.tsv").open() as f:
        for row in csv.DictReader(f, delimiter="\t"):
            prompt = list(map(int, row["prompt_ids"].split()))
            wanted = list(map(int, row["llama_cpp"].split()))
            label = f"Context {len(prompt)}"
            rates = [checked(worker, label, prompt, wanted) for _ in range(2)]
            print(f"{label} mean decode: {mean(rates):.3f} tok/s", flush=True)


def chat(worker, tokenizer, limit):
    from tokenizers.decoders import DecodeStream

    history = []
    end_turn = tokenizer.encode("<|im_end|>\n", add_special_tokens=False).ids
    print("Bonsai FPGA chat — /reset clears context; /quit exits.", flush=True)
    while True:
        try:
            text = input("You: ")
        except EOFError:
            return
        if text.strip() in ("/quit", "/exit"):
            return
        if text.strip() in ("/reset", "/clear"):
            worker.stdin.write("RESET\n")
            worker.stdin.flush()
            if worker.stdout.readline() != "CLEARED\n":
                raise RuntimeError("context reset failed")
            history.clear()
            print("Context cleared.")
            continue
        if not text.strip():
            continue
        prompt = history + tokenizer.encode(template([("user", text)]), add_special_tokens=False).ids
        available = CONTEXT - len(prompt) + 1
        if available < 1:
            print("Context is full. Use /reset before sending another message.")
            continue
        decoder = DecodeStream(skip_special_tokens=True)
        def emit(token):
            piece = decoder.step(tokenizer, token)
            if piece:
                print(piece, end="", flush=True)

        print("Assistant: ", end="", flush=True)
        ids, (first, decode) = generate(worker, prompt, min(limit, available), emit)
        # Close the assistant turn exactly once, including replies cut at the launch limit.
        history = prompt + ids
        if ids[-1] in (128247, 151643, 151645, 151662, 151663, 151664):
            history.pop()
        history.extend(end_turn)
        speed = f"{(len(ids)-1)/decode:.3f} tok/s" if len(ids)>1 and decode else "n/a"
        print(f"\n[{len(ids)} output tokens, first token {first:.3f} s, decode {speed}]", flush=True)


def main():
    mode, image, weights, runner, *options = sys.argv[1:]
    cmd = [runner, image, "--session-stats"]
    if mode == "chatbot":
        from tokenizers import Tokenizer
        tokenizer = Tokenizer.from_file(options[0])
        limit = CONTEXT if options[1] == "max" else int(options[1])
        cmd.append("--stream")
    with subprocess.Popen([*cmd, weights], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, bufsize=1) as worker:
        try:
            if worker.stdout.readline() != "READY\n":
                raise RuntimeError("card startup failed; see the XRT diagnostic above")
            if mode == "chatbot":
                chat(worker, tokenizer, limit)
            else:
                checked(worker, "Numeric smoke", [16], [25, 16])
                checked(worker, "Hello demo", [9707], [25, 358])
                if mode == "bench":
                    benchmark(worker)
        finally:
            worker.stdin.close()
        if worker.wait():
            raise RuntimeError("kernel runner failed")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as error:
        sys.exit(str(error))
