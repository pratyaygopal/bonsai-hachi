#!/usr/bin/env bash
# Simulate the compiled kernel object, including its generated floating-point IP.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
xo=$(realpath -e "${1:-$root/build/u55c/bonsai_hbm.xo}")
weights=$(realpath -e "${2:-$root/build/small/weights.bin}")
out=${BONSAI_XSIM_DIR:-$root/build/u55c/xsim}
mkdir -p "$out"
cd "$out"
unzip -oq "$xo" 'ip_repo/*/hdl/verilog/*' 'ip_repo/*/subcore_prj/*.gen/*/ip/*/sim/*.vhd'
rtl=(ip_repo/*/hdl/verilog)
cp "${rtl[0]}"/*.dat .
g++ -O2 -std=gnu++14 -fPIC -shared -I"$root/build/small" "$root/small/u55c/test/memory.cpp" -o memory.so
xvhdl ip_repo/*/subcore_prj/*.gen/*/ip/*/sim/*.vhd
xvlog "${rtl[0]}"/*.v
xvlog -sv "$root/small/u55c/test/decode_tb.sv"
xelab work.decode_tb -s decode_tb -sv_lib memory -L xpm -L unisims_ver
xsim decode_tb -testplusarg "weights=$weights" -testplusarg "outputs=${BONSAI_TEST_OUTPUTS:-1}" -runall | tee run.log
grep -F 'PASS full XO RTL' run.log
