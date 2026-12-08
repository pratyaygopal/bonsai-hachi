#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
board=${1:?Usage: small/deploy.sh ubuntu@BOARD}
[[ $board != -* ]]
ssh_opts=()
if [[ -n ${BONSAI_SSH_CONFIG:-} ]]; then ssh_opts=(-F "$BONSAI_SSH_CONFIG"); fi
printf -v transport '%q ' ssh "${ssh_opts[@]}"
./small/board-build.sh
out=build/small
hw=${BONSAI_HW_DIR:-$PWD/build/small/hardware-rtl}
# Older checkouts may only have the original HLS build.
if [[ -z ${BONSAI_HW_DIR:-} && ! -d $hw ]]; then hw=$PWD/build/small/hardware; fi
if [[ -f "$hw/rtl-simulated.sha256" ]]; then
    ./small/rtl/sources.sh | cmp - "$hw/rtl-simulated.sha256"
    cmp "$hw/rtl-simulated.sha256" "$hw/synthesized.sha256"
else
    cmp "$out/simulated.sha256" "$hw/synthesized.sha256"
    for target in projection attention; do
        grep -Eq 'Verilog[[:space:]]*\|[[:space:]]*Pass' "$out/rtl-test-$target/kernel/sim/report/test_${target}_cosim.rpt"
    done
fi
sha256sum -c "$hw/synthesized.sha256"
(cd "$hw" && sha256sum -c firmware.sha256)
grep -Fq 'All user specified timing constraints are met.' "$hw/timing.rpt"
grep -Fq 'checking unconstrained_internal_endpoints (0)' "$hw/timing.rpt"
cp small/{activate.sh,demo.py} "$out/"
# Stage a complete installation before switching the FPGA. Hard links retain
# the board's optional CPU checkpoint and any user files without copying them.
stage=$(ssh "${ssh_opts[@]}" "$board" 'mkdir -p ~/bonsai-kv260/small && cd ~/bonsai-kv260 && stage=$(mktemp -d .small-release.XXXXXXXXXX) && cp -al small/. "$stage/" && echo "$stage"')
[[ $stage =~ ^\.small-release\.[a-zA-Z0-9]+$ ]]
dest="bonsai-kv260/$stage"
(
    cd "$out"
    files=(weights.bin board-runner activate.sh demo.py tokens-arm vocab.gguf)
    rsync -aR -e "$transport" "${files[@]}" "$board:$dest/"
    sha256sum "${files[@]}" | ssh "${ssh_opts[@]}" "$board" "cd ~/$dest && sha256sum -c"
)
(
    cd "$hw"
    files=(firmware/bonsai-32k/{bonsai-32k.bit.bin,bonsai-32k.dtbo,shell.json})
    rsync -aR -e "$transport" "${files[@]}" "$board:$dest/"
    sha256sum "${files[@]}" | ssh "${ssh_opts[@]}" "$board" "cd ~/$dest && sha256sum -c"
)
ssh -t "${ssh_opts[@]}" "$board" "cd ~/$dest && sudo ./activate.sh"
# Both directories are on the same filesystem. Existing chat processes retain
# their history and the previous installation stays accessible at $stage.
ssh "${ssh_opts[@]}" "$board" "cd ~/bonsai-kv260 && python3 - $stage" <<'PYTHON'
import ctypes
import os
import sys
libc = ctypes.CDLL(None, use_errno=True)
if libc.renameat2(-100, b"small", -100, os.fsencode(sys.argv[1]), 2):
    raise OSError(ctypes.get_errno(), "could not exchange installation directories")
print("Installed small. Previous installation is in", sys.argv[1])
PYTHON
