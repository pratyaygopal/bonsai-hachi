#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p build/small
case "${1:-xrt}" in
    sim)
        exec "${CXX:-g++}" -O3 -march=native -ffp-contract=off -std=gnu++17 -DBONSAI_U55C \
            -Ibuild/small small/{runner,decoder}.cpp -o build/small/hbm-sim ;;
    xrt) ;;
    *) echo "usage: $0 [xrt|sim]" >&2; exit 2 ;;
esac
xrt=${XILINX_XRT:-/opt/xilinx/xrt}
"${CXX:-g++}" -O2 -std=gnu++17 -DBONSAI_U55C -DBONSAI_XRT -Ibuild/small \
    -I"$xrt/include" small/runner.cpp -L"$xrt/lib" -lxrt_coreutil -pthread -o build/small/xrt-runner
