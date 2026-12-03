#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source sources.env
board=${1:?Usage: runtime/deploy-packed.sh ubuntu@BOARD}
[[ $board != -* ]]
if [[ ! -f assets/$TRIT_FILE ]]; then ./runtime/pack-weights.py; fi
ssh_options=()
if [[ -n ${BONSAI_SSH_CONFIG:-} ]]; then ssh_options=(-F "$BONSAI_SSH_CONFIG"); fi
printf -v transport '%q ' ssh "${ssh_options[@]}"
# Publish only after verification. Each upload has its own staging name.
stage=$(ssh "${ssh_options[@]}" "$board" 'cd ~/bonsai-kv260/assets && mktemp .trits.XXXXXXXX')
[[ $stage =~ ^\.trits\.[A-Za-z0-9]+$ ]]
trap 'ssh "${ssh_options[@]}" "$board" "cd ~/bonsai-kv260/assets && rm -f -- $stage"' EXIT
rsync -aS -e "$transport" --rsync-path='ionice -c 3 rsync' "assets/$TRIT_FILE" "$board:bonsai-kv260/assets/$stage"
printf '%s  %s\n' "$TRIT_SHA" "$stage" | ssh "${ssh_options[@]}" "$board" \
    "cd ~/bonsai-kv260/assets && ionice -c 3 sha256sum -c && mv -f -- $stage $TRIT_FILE"
