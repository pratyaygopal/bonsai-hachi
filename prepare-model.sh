#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
if [[ $# -gt 1 || ( $# == 1 && $1 != banked ) ]]; then
    echo 'Usage: bash prepare-model.sh [banked]' >&2
    exit 2
fi

out=build/small
cache=build/u55c
receipt="$PWD/small/u55c/model.sha256"
mkdir -p "$out" "$cache"
exec 8>"$cache/prepare-model.lock"
flock 8
if (cd "$out" && sha256sum --status -c "$receipt" 2>/dev/null); then
    echo "Ready: $out/weights.bin"
    exit 0
fi

work=$(mktemp -d "$cache/prepare-model.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
python=${PYTHON:-python3}
abi=$("$python" -c 'import platform, sys
if platform.machine() != "x86_64" or not (3,10) <= sys.version_info[:2] <= (3,12):
    sys.exit("Use x86-64 Python 3.10–3.12 for HFT model preparation.")
print(f"cp{sys.version_info.major}{sys.version_info.minor}")')
numpy_dir="$cache/numpy-1.26.4-$abi"
if [[ ! -d $numpy_dir ]]; then
    read -r digest url < <(grep -F -- "-$abi-$abi-" small/u55c/numpy-wheels.sha256)
    curl -fLsS --retry 3 "$url" -o "$work/numpy.whl"
    printf '%s  %s\n' "$digest" "$work/numpy.whl" | sha256sum -c
    "$python" -m zipfile -e "$work/numpy.whl" "$work/numpy"
    mv -- "$work/numpy" "$numpy_dir"
fi

./small/fetch.sh
./fetch.sh llama
source sources.env
# Extract the pinned reader and its dependencies as a namespace package.
# The upstream package initializer also imports unrelated writer and chat tools.
reader="llama.cpp-$LLAMA_REV/gguf-py"
tar xf assets/llama-cpp.tar.gz -C "$work" "$reader"/gguf/{gguf_reader,constants,quants,lazy}.py
echo 'Packing and verifying the 32K model.'
BONSAI_GGUF_PY="$PWD/$work/$reader" PYTHONPATH="$PWD/$numpy_dir" "$python" -S small/pack.py --output "$work/packed"
(cd "$work/packed" && sha256sum -c "$receipt")
# Publish the weights last, only after every staged file passes the release hashes.
for file in layout.h vocab.gguf weights.bin; do
    mv -f -- "$work/packed/$file" "$out/$file"
done
echo "Ready: $out/weights.bin"
