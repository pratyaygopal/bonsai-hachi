#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
stage_only=false
if [[ ${1:-} == --stage ]]; then stage_only=true; shift; fi
board=${1:?Usage: hardware/deploy.sh [--stage] ubuntu@BOARD}
ssh_options=()
if [[ -n ${BONSAI_SSH_CONFIG:-} ]]; then ssh_options=(-F "$BONSAI_SSH_CONFIG"); fi
printf -v transport '%q ' ssh "${ssh_options[@]}"
files=(build/fpga/bin/{llama-completion,llama-cli} build/pl/check
       build/pl/firmware/bonsai-trit/{shell.json,bonsai-trit.dtbo,bonsai-trit.bit.bin}
       run.sh sources.env hardware/activate.sh)
rsync -aR -e "$transport" "${files[@]}" "$board:bonsai-kv260/"
sha256sum "${files[@]}" | ssh "${ssh_options[@]}" "$board" 'cd ~/bonsai-kv260 && sha256sum -c'
if $stage_only; then
    echo "Bonsai build staged and verified. Run sudo ./hardware/activate.sh from ~/bonsai-kv260 to switch firmware."
    exit 0
fi
ssh -t "${ssh_options[@]}" "$board" 'cd ~/bonsai-kv260 && sudo ./hardware/activate.sh'
