#!/usr/bin/env bash
set -eu -o pipefail
cd "$(dirname "$0")/.."
root=$PWD
tools=${XILINX_ROOT:-/tools/Xilinx/2026.1}
mkdir -p build/pl
cd build/pl
"$tools/Vitis/bin/vitis-run" --mode hls --tcl "$root/hardware/hls.tcl"
rm -f bonsai.bit
"$tools/Vivado/bin/vivado" -mode batch -source "$root/hardware/system.tcl"
"$root/hardware/package.sh"
