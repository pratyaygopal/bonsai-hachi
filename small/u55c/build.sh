#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
platform=$(realpath -e "${PLATFORM:?Set PLATFORM to the U55C development .xpfm}")
if [[ $(basename "$platform") != xilinx_u55c_gen3x16_xdma_3_202210_1.xpfm ]]; then
    echo "Expected xilinx_u55c_gen3x16_xdma_3_202210_1.xpfm, got $platform" >&2
    exit 1
fi
(cd "$root" && sha256sum -c <<< 'bb49c36acd88fd1ce380a70a2211cbfdf95b49d36f0fc422970b17927316d428  build/small/layout.h')
out=${U55C_BUILD_DIR:-$root/build/u55c}
mkdir -p "$out"
cd "$out"
v++ -c -t hw --platform "$platform" -k bonsai_hbm -D BONSAI_U55C \
    -I "$root/build/small" --hls.clock 200000000:bonsai_hbm \
    --hls.pre_tcl "$root/small/u55c/hls.tcl" "$root/small/decoder.cpp" -o bonsai_hbm.xo
unzip -oq "$(dirname "$platform")/hw/hw.xsa" 'iprepo/ipdefs/other_ipdefs/*'
v++ -l -t hw --platform "$platform" --config "$root/small/u55c/link.cfg" \
    --user_ip_repo_paths "$PWD/iprepo/ipdefs/other_ipdefs" \
    --vivado.prop "run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$root/small/u55c/kernel_clock.tcl" \
    bonsai_hbm.xo -o bonsai_hbm.xclbin
xclbinutil --info --input bonsai_hbm.xclbin > xclbin-info.txt
python3 "$root/small/u55c/check_image.py" xclbin-info.txt \
    _x/reports/link/imp/impl_1_hw_bb_locked_timing_summary_routed.rpt
sha256sum bonsai_hbm.xclbin > bonsai_hbm.xclbin.sha256
