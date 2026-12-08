#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
export BONSAI_RTL_BUILD=1
export BONSAI_HW_DIR
BONSAI_HW_DIR=$(realpath -m "${BONSAI_HW_DIR:-$root/build/small/hardware-rtl}")
mkdir -p "$BONSAI_HW_DIR"
rm -f "$BONSAI_HW_DIR/synthesized.sha256"
./small/rtl/verify.sh
cd "$BONSAI_HW_DIR"
"${XILINX_ROOT:-/tools/Xilinx/2026.1}/Vivado/bin/vivado" -mode batch -source "$root/small/system.tcl" >vivado.log 2>&1
"$root/small/rtl/sources.sh" | cmp - rtl-simulated.sha256
"$root/small/package.sh"
cp rtl-simulated.sha256 synthesized.sha256
