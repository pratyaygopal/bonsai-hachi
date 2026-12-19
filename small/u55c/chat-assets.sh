#!/usr/bin/env bash
# Install only the pinned tokenizer files needed by the terminal chat.
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
cache=build/u55c/chat-tokenizers-0.21.4
json_sha=aeb13307a71acd8fe81861d94ad54ab689df773318809eed3cbe794b4492dae4
wheel_sha=51b7eabb104f46c1c50b486520555715457ae833d5aee9ff6ae853d1130506ff
mkdir -p "$cache"
exec 8>"$cache/install.lock"
flock 8
if [[ -d $cache/lib ]] && printf '%s  %s\n' "$json_sha" "$cache/tokenizer.json" | sha256sum --status -c; then
    exit 0
fi
work=$(mktemp -d "$cache/setup.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
curl -fsSL --retry 3 --connect-timeout 15 'https://huggingface.co/prism-ml/Ternary-Bonsai-1.7B-unpacked/resolve/3aca840085293d026ce6f6b80fafdae937fd2eeb/tokenizer.json' -o "$work/tokenizer.json"
printf '%s  %s\n' "$json_sha" "$work/tokenizer.json" | sha256sum -c
if [[ ! -d $cache/lib ]]; then
    curl -fsSL --retry 3 --connect-timeout 15 'https://files.pythonhosted.org/packages/f2/90/273b6c7ec78af547694eddeea9e05de771278bd20476525ab930cecaf7d8/tokenizers-0.21.4-cp39-abi3-manylinux_2_17_x86_64.manylinux2014_x86_64.whl' -o "$work/tokenizers.whl"
    printf '%s  %s\n' "$wheel_sha" "$work/tokenizers.whl" | sha256sum -c
    "${PYTHON:-python3}" -m zipfile -e "$work/tokenizers.whl" "$work/lib"
    mv -- "$work/lib" "$cache/lib"
fi
mv -- "$work/tokenizer.json" "$cache/tokenizer.json"
