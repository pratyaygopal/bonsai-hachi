#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
cross=${CROSS_COMPILE:-/tools/Xilinx/2026.1/gnu/aarch64/lin/aarch64-linux/bin/aarch64-linux-gnu-}
"${cross}g++" -static -std=gnu++17 -O2 -Ibuild/small -DBOARD small/runner.cpp -o build/small/board-runner
source sources.env
src=build/llama.cpp-$LLAMA_REV
"${cross}g++" -static -O2 -I"$src/include" -I"$src/ggml/include" small/tokens.cpp -o build/small/tokens-arm \
    -Lbuild/kv260/src -Lbuild/kv260/ggml/src -Wl,--start-group -lllama -lggml -lggml-cpu -lggml-base -Wl,--end-group -lpthread -ldl
