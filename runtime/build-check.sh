#!/usr/bin/env bash
set -eu -o pipefail
cd "$(dirname "$0")/.."
source sources.env
cross=${CROSS_COMPILE:-/tools/Xilinx/2026.1/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-}
src=build/llama.cpp-$LLAMA_REV
# Link the independent ARM reference from the CPU build.
"${cross}gcc" -std=c11 -O3 -Wall -Wextra -I"$src/ggml/include" -c runtime/check.c -o build/pl/check.o
"${cross}gcc" -std=c11 -O3 -Wall -Wextra -c runtime/projection.c -o build/pl/projection.o
"${cross}gcc" -std=c11 -O3 -Wall -Wextra -c runtime/weight_source.c -o build/pl/weight_source.o
"${cross}g++" -static -o build/pl/check build/pl/{check,projection,weight_source}.o \
    -Lbuild/kv260/ggml/src -Wl,--start-group -lggml -lggml-cpu -lggml-base -Wl,--end-group -lpthread -lm
