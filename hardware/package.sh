#!/usr/bin/env bash
set -eu -o pipefail
cd "$(dirname "$0")/.."
root=$PWD
tools=${XILINX_ROOT:-/tools/Xilinx/2026.1}
cd build/pl
mkdir -p firmware/bonsai-trit
cd firmware/bonsai-trit
printf 'all: { ../../bonsai.bit }\n' > overlay.bif
"$tools/Vivado/bin/bootgen" -arch zynqmp -image overlay.bif -process_bitstream bin -w
mv ../../bonsai.bit.bin bonsai-trit.bit.bin
"$tools/Vivado/bin/dtc" -@ -I dts -O dtb -o bonsai-trit.dtbo "$root/hardware/bonsai-trit.dts"
cp "$root/hardware/shell.json" .
rm overlay.bif
