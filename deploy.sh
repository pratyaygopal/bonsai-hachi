#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env

if [[ $# != 1 || $1 == -* ]]; then
    echo 'Usage: ./deploy.sh ubuntu@BOARD' >&2
    exit 2
fi
board=$1
binaries=(build/kv260/bin/llama-completion build/kv260/bin/llama-cli)
model="assets/$MODEL_LOCAL"
[[ -x ${binaries[0]} && -x ${binaries[1]} && -f $model &&
   $(stat -c %s "$model") == "$MODEL_BYTES" ]] || {
    echo 'Run ./fetch.sh model and ./build.sh kv260 before deploying.' >&2
    exit 1
}

ssh_options=()
if [[ -n ${BONSAI_SSH_CONFIG:-} ]]; then
    ssh_options=(-F "$BONSAI_SSH_CONFIG")
fi
ssh "${ssh_options[@]}" "$board" 'mkdir -p "$HOME/bonsai-kv260"'
printf -v remote_shell '%q ' ssh "${ssh_options[@]}"
rsync -a --append-verify --info=progress2 -e "$remote_shell" --relative \
    run.sh sources.env "${binaries[@]}" "$model" "$board:bonsai-kv260/"

sha256sum "${binaries[@]}" > build/kv260/runtime.sha256
ssh "${ssh_options[@]}" "$board" 'cd "$HOME/bonsai-kv260" && sha256sum --check' \
    < <(cat build/kv260/runtime.sha256; printf '%s  %s\n' "$MODEL_SHA" "$model")
