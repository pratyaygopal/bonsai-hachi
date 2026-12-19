#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env

target=${1:-host}
mode=${2:-probe}
[[ $target == host ]] || { echo 'Usage: ./run.sh host [probe|bench|chat]' >&2; exit 2; }

case $mode in
    probe|bench)
        tool=llama-completion
        predictions=1
        if [[ $mode == bench ]]; then predictions=4; fi
        args=(--no-conversation --no-display-prompt --ctx-size 128 --n-predict "$predictions"
            --temp 0 --seed 1 --prompt 'The capital of France is')
        ;;
    chat)
        tool=llama-cli
        args=(--simple-io --reasoning off
            --ctx-size 256 --n-predict "${BONSAI_MAX_TOKENS:-8}")
        ;;
    *) echo 'Usage: ./run.sh host [probe|bench|chat]' >&2; exit 2 ;;
esac

binary="build/$target/bin/$tool"
model="assets/$MODEL_LOCAL"
[[ -x $binary ]] || { echo "Runtime is missing: $binary" >&2; exit 1; }
[[ -f $model && $(stat -c %s "$model") == "$MODEL_BYTES" ]] || {
    echo "Pinned model is missing or incomplete: $model" >&2
    exit 1
}

exec "$binary" --model "$model" --load-mode mmap \
    --fit off --gpu-layers 0 --no-repack --no-warmup --threads "${BONSAI_THREADS:-4}" \
    --batch-size 32 --ubatch-size 32 "${args[@]}"
