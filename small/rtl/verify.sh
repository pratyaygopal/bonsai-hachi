#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
out=${BONSAI_HW_DIR:-$root/build/small/hardware-rtl}
mkdir -p "$out/simulation"
sim=$(realpath "$out/simulation")
rm -f "$out/rtl-simulated.sha256"
./small/rtl/sources.sh > "$sim/test-inputs.sha256"
# The schedule contains the address constants of the verified 32K layout.
sha256sum -c <<'HASHES'
bb49c36acd88fd1ce380a70a2211cbfdf95b49d36f0fc422970b17927316d428  build/small/layout.h
bc2682f0287863809549a18e1e85921da595bf1ad4e396120a15192edac0e671  build/small/weights.bin
HASHES
python3 small/rtl/test/math.py "$sim"
verilator -Wno-fatal --cc --exe --build -j 4 --top-module bonsai_decode \
    --Mdir "$sim/obj" -CFLAGS "-I$root/small -I$root/build/small" \
    small/rtl/math/*.sv small/rtl/schedule/*.v "$root/small/rtl/test/decode.cpp" >"$sim/verilator.log" 2>&1
"$sim/obj/Vbonsai_decode" build/small/weights.bin
./small/rtl/sources.sh | cmp - "$sim/test-inputs.sha256"
cp "$sim/test-inputs.sha256" "$out/rtl-simulated.sha256"
