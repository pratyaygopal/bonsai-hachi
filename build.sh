#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env
target=${1:-host}
flags=()
case $target in
    host|tokenizer) ;;
    kv260|fpga)
        cross=${CROSS_COMPILE:-/tools/Xilinx/2026.1/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-}
        flags=(
            -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64
            "-DCMAKE_C_COMPILER=${cross}gcc" "-DCMAKE_CXX_COMPILER=${cross}g++"
            -DCMAKE_EXE_LINKER_FLAGS=-static -DGGML_CPU_ARM_ARCH=armv8-a
            -DGGML_OPENMP=OFF
        )
        ;;
    *) echo 'Usage: ./build.sh [host|tokenizer|kv260|fpga]' >&2; exit 2 ;;
esac

src=build/llama.cpp-$LLAMA_REV
obj=build/$target
targets=(llama-completion llama-cli)
if [[ $target == tokenizer ]]; then
    obj=build/host
    targets=(llama)
fi
if [[ $target == fpga ]]; then
    digest=$(sha256sum runtime/llama.patch | cut -c1-16)
    src=build/llama-fpga-$LLAMA_REV-$digest
    obj=build/obj-fpga-$LLAMA_REV-$digest
    flags+=(-DGGML_LLAMAFILE=OFF)
fi
mkdir -p build
(
    flock 9
    if [[ ! -d $src ]]; then
        printf '%s  %s\n' "$LLAMA_SHA" assets/llama-cpp.tar.gz | sha256sum --check
        staging=$(mktemp -d build/llama-src.XXXXXX)
        tar xf assets/llama-cpp.tar.gz --strip-components=1 -C "$staging"
        if [[ $target == fpga ]]; then
            patch -s -d "$staging" -p1 < runtime/llama.patch
            for file in projection.c projection.h weight_source.c weight_source.h; do
                ln -s "$PWD/runtime/$file" "$staging/ggml/src/ggml-cpu/$file"
            done
        fi
        mv -T -- "$staging" "$src"
    fi
) 9>build/llama-source.lock
cmake -S "$src" -B "$obj" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DGGML_NATIVE=OFF -DGGML_CPU_REPACK=OFF -DGGML_CCACHE=OFF \
    -DLLAMA_OPENSSL=OFF -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF \
    -DLLAMA_BUILD_APP=OFF -DLLAMA_BUILD_SERVER=ON \
    "${flags[@]}"
cmake --build "$obj" --target "${targets[@]}" -j "${BUILD_JOBS:-4}"
if [[ $target == tokenizer ]]; then
    ./small/host-build.sh tokens
fi
if [[ $target == fpga ]]; then
    mkdir -p build/fpga/bin
    cp "$obj"/bin/{llama-completion,llama-cli} build/fpga/bin/
fi
