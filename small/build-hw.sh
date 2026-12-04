#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
xilinx=${XILINX_ROOT:-/tools/Xilinx/2026.1}
"$root/small/verify.sh"
export BONSAI_HW_DIR=${BONSAI_HW_DIR:-$root/build/small/hardware}
mkdir -p "$BONSAI_HW_DIR"
cd "$BONSAI_HW_DIR"
"$xilinx/Vitis/bin/vitis-run" --mode hls --tcl "$root/small/hls.tcl" >hls.log 2>&1
"$xilinx/Vivado/bin/vivado" -mode batch -source "$root/small/system.tcl" >vivado.log 2>&1
"$root/small/package.sh"
