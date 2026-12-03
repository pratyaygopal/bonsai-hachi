#!/usr/bin/env python3
"""Serve ranges of the pinned GGUF to one directly connected Kria during inference."""
import argparse
import contextlib
import hashlib
import hmac
import os
from pathlib import Path
import secrets
import shlex
import socket
import struct
import subprocess
import threading
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def receive(sock, count):
    data = bytearray()
    while len(data) < count:
        part = sock.recv(count - len(data))
        if not part:
            if not data:
                return None
            raise EOFError("incomplete weight request")
        data.extend(part)
    return bytes(data)


def serve(address, token, model, size, stopping, packed_file=None):
    while not stopping.is_set():
        try:
            client = socket.create_connection(address, timeout=2)
        except (ConnectionRefusedError, TimeoutError):
            stopping.wait(0.5)
            continue
        with client:
            client.settimeout(30)
            client.sendall(token[:16])
            if not hmac.compare_digest(receive(client, 16) or b"", token[16:]):
                raise ValueError("invalid board session token")
            client.settimeout(None)
            total = 0
            while request := receive(client, 12):
                offset, length = struct.unpack("!QI", request)
                packed = bool(length & 0x80000000)
                length &= 0x7fffffff
                if not 0 < length <= 32 * 1024**2 or offset + length > size:
                    raise ValueError("weight request outside the exported checkpoint")
                source = model
                if packed:
                    if packed_file is None or length % 18:
                        raise ValueError("invalid packed weight request")
                    source = packed_file
                    offset = offset * 5 // 6
                    length = length // 18 * 15
                if client.sendfile(source, offset, length) != length:
                    raise IOError("short checkpoint read")
                total += length
            print(f"Transferred {total:,} projection bytes over Ethernet.", flush=True)
            return


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", help="SSH destination")
    parser.add_argument("mode", choices=["chat", "probe", "bench"], default="chat", nargs="?")
    args = parser.parse_args()
    if args.board.startswith("-"):
        parser.error("invalid SSH destination")
    ssh = ["ssh"]
    if config := os.environ.get("BONSAI_SSH_CONFIG"):
        ssh.extend(["-F", config])
    if os.environ.get("BONSAI_SSH_CONFIG"):
        return run(ssh, args.board, args.mode)
    with tempfile.TemporaryDirectory(prefix="bonsai-ssh-") as directory:
        ssh += ["-o", "ControlMaster=auto", "-o", "ControlPersist=60",
                "-o", f"ControlPath={directory}/master"]
        try:
            return run(ssh, args.board, args.mode)
        finally:
            subprocess.run([*ssh, "-O", "exit", args.board], stderr=subprocess.DEVNULL)


def run(ssh, board, mode):
    threads = int(os.environ.get("BONSAI_THREADS", "1"))
    if not 1 <= threads <= 4:
        raise ValueError("BONSAI_THREADS must be between 1 and 4")
    max_tokens = int(os.environ.get("BONSAI_MAX_TOKENS", "8"))
    if max_tokens < 1:
        raise ValueError("BONSAI_MAX_TOKENS must be positive")
    remote = [*ssh, board]
    lip, _, bip, _ = subprocess.check_output(
        [*remote, 'printf "%s" "$SSH_CONNECTION"'], text=True).split()
    lock = dict(line.split("=", 1) for line in (ROOT / "sources.env").read_text().splitlines())
    model_path = ROOT / "assets" / lock["MODEL_LOCAL"]
    packed_path = ROOT / "assets" / lock["TRIT_FILE"]
    with contextlib.ExitStack() as files:
        model = files.enter_context(model_path.open("rb"))
        size = os.fstat(model.fileno()).st_size
        if size != int(lock["MODEL_BYTES"]) or hashlib.file_digest(model, "sha256").hexdigest() != lock["MODEL_SHA"]:
            raise ValueError("checkpoint does not match sources.env")
        packed_file = None
        if os.environ.get("BONSAI_NATIVE_WEIGHTS") != "1":
            if not packed_path.exists():
                print("Preparing packed weights for this checkpoint.", flush=True)
                subprocess.run([ROOT / "runtime/pack-weights.py"], check=True)
            packed_file = files.enter_context(packed_path.open("rb"))
            if hashlib.file_digest(packed_file, "sha256").hexdigest() != lock["TRIT_SHA"]:
                raise ValueError("packed file does not match sources.env")
        port = 49152 + secrets.randbelow(16384)
        token = secrets.token_bytes(32)
        config = f"{bip} {lip} {port} {token.hex()}\n"
        if packed_file is not None:
            config += "trit-v1\n"
        path = subprocess.check_output([*remote, 'f=$(mktemp) && cat > "$f" && echo "$f"'],
                                       input=config, text=True).strip()
        stopping = threading.Event()
        worker = threading.Thread(target=serve, args=((bip, port), token, model, size, stopping, packed_file), daemon=True)
        worker.start()
        try:
            print(f"Serving verified weights from {lip} to {bip}. Inference runs on the KV260.", flush=True)
            cmd = (f'cd ~/bonsai-kv260 && BONSAI_WEIGHT_SOURCE={shlex.quote(path)} '
                   f'BONSAI_THREADS={threads} BONSAI_MAX_TOKENS={max_tokens} ./run.sh fpga {mode}')
            return subprocess.call([*ssh, "-t", board, cmd])
        finally:
            stopping.set()
            with contextlib.suppress(subprocess.SubprocessError):
                subprocess.run([*remote, f"rm -f -- {shlex.quote(path)}"], check=True)
            worker.join(timeout=2)


if __name__ == "__main__":
    raise SystemExit(main())
