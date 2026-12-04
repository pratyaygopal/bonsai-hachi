#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
source sources.env
src=build/llama.cpp-$LLAMA_REV
g++ -O3 -march=native -std=gnu++17 -Wno-unknown-pragmas -Ibuild/small small/decoder.cpp small/runner.cpp -o build/small/sim
g++ -O2 -I"$src/include" -I"$src/ggml/include" small/tokens.cpp -o build/small/tokens \
    -Lbuild/host/src -Lbuild/host/ggml/src -Wl,--start-group -lllama -lggml -lggml-cpu -lggml-base -Wl,--end-group -lgomp -lpthread -ldl
