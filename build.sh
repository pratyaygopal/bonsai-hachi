#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env
target=${1:-host}
case $target in
    host|tokenizer) ;;
    *) echo 'Usage: ./build.sh [host|tokenizer]' >&2; exit 2 ;;
esac

src=build/llama.cpp-$LLAMA_REV
obj=build/$target
targets=(llama-completion llama-cli)
if [[ $target == tokenizer ]]; then
    obj=build/host
    targets=(llama)
fi
mkdir -p build
(
    flock 9
    if [[ ! -d $src ]]; then
        printf '%s  %s\n' "$LLAMA_SHA" assets/llama-cpp.tar.gz | sha256sum --check
        staging=$(mktemp -d build/llama-src.XXXXXX)
        tar xf assets/llama-cpp.tar.gz --strip-components=1 -C "$staging"
        mv -T -- "$staging" "$src"
    fi
) 9>build/llama-source.lock
cmake -S "$src" -B "$obj" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DGGML_NATIVE=OFF -DGGML_CPU_REPACK=OFF -DGGML_CCACHE=OFF \
    -DLLAMA_OPENSSL=OFF -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
    -DLLAMA_BUILD_APP=OFF -DLLAMA_BUILD_SERVER=ON
cmake --build "$obj" --target "${targets[@]}" -j "${BUILD_JOBS:-4}"
if [[ $target == tokenizer ]]; then
    ./small/host-build.sh tokens
fi
