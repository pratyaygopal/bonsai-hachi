#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
tools=${XILINX_ROOT:-/tools/Xilinx/2026.1}/Vivado/bin
cd "${BONSAI_HW_DIR:-build/small}"
mkdir -p firmware/bonsai-small
cd firmware/bonsai-small
printf 'all: { ../../small.bit }\n' >overlay.bif
"$tools/bootgen" -arch zynqmp -image overlay.bif -process_bitstream bin -w
mv ../../small.bit.bin bonsai-small.bit.bin
"$tools/dtc" -@ -I dts -O dtb -o bonsai-small.dtbo "$root/small/bonsai-small.dts"
cp "$root/hardware/shell.json" .
rm overlay.bif
cd ../..
sha256sum firmware/bonsai-small/{bonsai-small.bit.bin,bonsai-small.dtbo,shell.json} >firmware.sha256
