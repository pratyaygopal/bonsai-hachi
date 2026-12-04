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
hw=${BONSAI_HW_DIR:-$PWD/build/small/hardware}
cmp "$out/simulated.sha256" "$hw/synthesized.sha256"
sha256sum -c "$hw/synthesized.sha256"
(cd "$hw" && sha256sum -c firmware.sha256)
grep -Fq 'All user specified timing constraints are met.' "$hw/timing.rpt"
grep -Fq 'checking unconstrained_internal_endpoints (0)' "$hw/timing.rpt"
for target in projection attention; do
    grep -Eq 'Verilog[[:space:]]*\|[[:space:]]*Pass' "$out/rtl-test-$target/kernel/sim/report/test_${target}_cosim.rpt"
done
cp small/{activate.sh,demo.py} "$out/"
ssh "${ssh_opts[@]}" "$board" 'mkdir -p ~/bonsai-kv260/small'
(
    cd "$out"
    files=(weights.bin board-runner activate.sh demo.py tokens-arm vocab.gguf)
    rsync -aR -e "$transport" "${files[@]}" "$board:bonsai-kv260/small/"
    sha256sum "${files[@]}" | ssh "${ssh_opts[@]}" "$board" 'cd ~/bonsai-kv260/small && sha256sum -c'
)
(
    cd "$hw"
    files=(firmware/bonsai-small/{bonsai-small.bit.bin,bonsai-small.dtbo,shell.json})
    rsync -aR -e "$transport" "${files[@]}" "$board:bonsai-kv260/small/"
    sha256sum "${files[@]}" | ssh "${ssh_opts[@]}" "$board" 'cd ~/bonsai-kv260/small && sha256sum -c'
)
ssh -t "${ssh_opts[@]}" "$board" 'cd ~/bonsai-kv260/small && sudo ./activate.sh'
