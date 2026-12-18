#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
source sources.env
src=build/llama.cpp-$LLAMA_REV
mkdir -p build/small
case ${1:-all} in
    all) "${CXX:-g++}" -O3 -march=native -std=gnu++17 -Wno-unknown-pragmas -Ibuild/small small/decoder.cpp small/runner.cpp -o build/small/sim ;;
    tokens) ;;
    *) echo 'Usage: small/host-build.sh [tokens]' >&2; exit 2 ;;
esac
"${CXX:-g++}" -O2 -std=c++17 -I"$src/include" -I"$src/ggml/include" small/tokens.cpp -o build/small/tokens \
    -Lbuild/host/src -Lbuild/host/ggml/src -Wl,--start-group -lllama -lggml -lggml-cpu -lggml-base -Wl,--end-group -lgomp -lpthread -ldl
