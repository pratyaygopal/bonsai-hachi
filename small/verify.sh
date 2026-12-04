#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
mkdir -p build/small
rm -f build/small/simulated.sha256
./small/host-build.sh >build/small/host-build.log 2>&1
./small/demo.py --sim verify >build/small/verify.log 2>&1
./small/demo.py --sim --bitnet-prompts verify >build/small/verify-bitnet.log 2>&1
g++ -O2 -std=gnu++17 -Ibuild/small small/runner.cpp small/test/token_budget.cpp -o build/small/token-budget
python3 small/test/long_context.py >build/small/verify-long.log 2>&1
g++ -O3 -march=native -std=gnu++17 -Ibuild/small -DBONSAI_TEST_FINAL_POSITION \
    small/decoder.cpp small/runner.cpp -o build/small/boundary-sim
build/small/boundary-sim build/small/weights.bin 1 16 >build/small/final-position.sim
cd build/small
for target in projection attention; do
    SMALL_RTL_TEST=$target "${XILINX_ROOT:-/tools/Xilinx/2026.1}/Vitis/bin/vitis-run" --mode hls --tcl "$root/small/test/rtl.tcl" >"rtl-$target.log" 2>&1
    grep -Eq 'Verilog[[:space:]]*\|[[:space:]]*Pass' "rtl-test-$target/kernel/sim/report/test_${target}_cosim.rpt"
done
cd "$root"
sha256sum small/decoder.cpp small/decoder.h build/small/layout.h >build/small/simulated.sha256
