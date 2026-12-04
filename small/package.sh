#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
tools=${XILINX_ROOT:-/tools/Xilinx/2026.1}/Vivado/bin
cd "${BONSAI_HW_DIR:-build/small}"
mkdir -p firmware/bonsai-32k
cd firmware/bonsai-32k
printf 'all: { ../../small.bit }\n' >overlay.bif
"$tools/bootgen" -arch zynqmp -image overlay.bif -process_bitstream bin -w
mv ../../small.bit.bin bonsai-32k.bit.bin
"$tools/dtc" -@ -I dts -O dtb -o bonsai-32k.dtbo "$root/small/bonsai-small.dts"
cp "$root/hardware/shell.json" .
rm overlay.bif
cd ../..
sha256sum firmware/bonsai-32k/{bonsai-32k.bit.bin,bonsai-32k.dtbo,shell.json} >firmware.sha256
