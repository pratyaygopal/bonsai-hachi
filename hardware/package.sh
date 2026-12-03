#!/usr/bin/env bash
set -eu -o pipefail
cd "$(dirname "$0")/.."
root=$PWD
tools=${XILINX_ROOT:-/tools/Xilinx/2026.1}
cd build/pl
mkdir -p firmware/bonsai-projection
cd firmware/bonsai-projection
printf 'all: { ../../bonsai.bit }\n' > overlay.bif
"$tools/Vivado/bin/bootgen" -arch zynqmp -image overlay.bif -process_bitstream bin -w
mv ../../bonsai.bit.bin bonsai-projection.bit.bin
"$tools/Vivado/bin/dtc" -@ -I dts -O dtb -o bonsai-projection.dtbo "$root/hardware/bonsai-projection.dts"
cp "$root/hardware/shell.json" .
rm overlay.bif
