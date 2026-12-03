#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
board=${1:?Usage: hardware/deploy.sh ubuntu@BOARD}
ssh_options=()
if [[ -n ${BONSAI_SSH_CONFIG:-} ]]; then ssh_options=(-F "$BONSAI_SSH_CONFIG"); fi
printf -v transport '%q ' ssh "${ssh_options[@]}"
files=(build/fpga/bin/{llama-completion,llama-cli} build/pl/check
       build/pl/firmware/bonsai-projection/{shell.json,bonsai-projection.dtbo,bonsai-projection.bit.bin}
       run.sh sources.env hardware/activate.sh)
rsync -aR -e "$transport" "${files[@]}" "$board:bonsai-kv260/"
sha256sum "${files[@]}" | ssh "${ssh_options[@]}" "$board" 'cd ~/bonsai-kv260 && sha256sum -c'
ssh -t "${ssh_options[@]}" "$board" 'cd ~/bonsai-kv260 && sudo ./hardware/activate.sh'
