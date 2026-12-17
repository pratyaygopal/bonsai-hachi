#!/usr/bin/env bash
# Simulate the XO's Verilog schedule with latency-matched floating-point models.
set -euo pipefail
root=$(cd "$(dirname "$0")/../../.." && pwd)
testdir="$root/small/u55c/test"
xo=$(realpath -e "${1:-$root/build/u55c/bonsai_hbm.xo}")
weights=$(realpath -e "${2:-$root/build/small/weights.bin}")
fpo=${BONSAI_FPO_DIR:-${XILINX_VITIS:-/tools/Xilinx/2026.1/Vitis}/lnx64/tools/fpo_v7_1}
out=${BONSAI_VERILATOR_DIR:-$root/build/u55c/verilator}
mkdir -p "$out"
cd "$out"
unzip -oq "$xo" 'ip_repo/*/hdl/verilog/*'
rtl=(ip_repo/*/hdl/verilog)
# Verilator 5.020 cannot schedule the HLS time-zero register initializers.
# Apply them in the initial block before the first clock edge.
sed -i 's/^#0 //g' "${rtl[0]}"/*.v
cp "${rtl[0]}"/*.dat .
python3 "$testdir/verilator_models.py" "$xo"
verilator --unroll-count 1024 -I"${rtl[0]}" -Wno-fatal --timing --binary -j 4 \
    --top-module decode_tb -CFLAGS "-I$root/build/small -I$fpo" \
    -LDFLAGS "-L$fpo -lIp_floating_point_v7_1_bitacc_cmodel -Wl,-rpath-link,$fpo" \
    "${rtl[0]}"/*.v fp.sv "$PWD/fp.cpp" "$testdir/decode_tb.sv" "$testdir/memory.cpp" > compile.log 2>&1
LD_LIBRARY_PATH="$fpo${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" obj_dir/Vdecode_tb "+weights=$weights" "+outputs=${BONSAI_TEST_OUTPUTS:-1}" | tee run.log
grep -F 'PASS full XO RTL' run.log
