#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env
target=${1:-host}
flags=()
case $target in
    host) ;;
    kv260)
        cross=${CROSS_COMPILE:-/tools/Xilinx/2026.1/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-}
        flags=(
            -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64
            "-DCMAKE_C_COMPILER=${cross}gcc" "-DCMAKE_CXX_COMPILER=${cross}g++"
            -DCMAKE_EXE_LINKER_FLAGS=-static -DGGML_CPU_ARM_ARCH=armv8-a
            -DGGML_OPENMP=OFF
        )
        ;;
    *) echo 'Usage: ./build.sh [host|kv260]' >&2; exit 2 ;;
esac

src=build/llama.cpp-$LLAMA_REV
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
cmake -S "$src" -B "build/$target" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DGGML_NATIVE=OFF -DGGML_CPU_REPACK=OFF -DGGML_CCACHE=OFF \
    -DLLAMA_OPENSSL=OFF -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
    -DLLAMA_BUILD_APP=OFF -DLLAMA_BUILD_SERVER=ON \
    "${flags[@]}"
cmake --build "build/$target" --target llama-completion llama-cli -j "${BUILD_JOBS:-4}"
