#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env

target=${1:-host}
mode=${2:-probe}
runner=()
gpu_layers=(--gpu-layers 0)
threads=${BONSAI_THREADS:-4}
case $target in
    host) ;;
    kv260|fpga)
        [[ $(uname -m) == aarch64 ]] || { echo 'Run the kv260 target on the board.' >&2; exit 2; }
        # File-backed weights are evictable. Cap the whole process, including
        # cached model pages, to leave memory for the existing board services.
        if [[ $target == fpga ]]; then
            # Extra ggml workers spin at the projection barrier during weight I/O.
            threads=${BONSAI_THREADS:-1}
            gpu_layers=()
            runner=(sudo systemd-run --quiet --scope -p MemoryMax=1050M -p MemorySwapMax=0)
            if [[ -n ${BONSAI_WEIGHT_SOURCE:-} ]]; then
                runner+=(env "BONSAI_WEIGHT_SOURCE=$BONSAI_WEIGHT_SOURCE" "BONSAI_LOCAL_GGUF=$PWD/assets/$MODEL_LOCAL")
            elif [[ -n ${TRIT_FILE:-} && -f assets/$TRIT_FILE && ${BONSAI_NATIVE_WEIGHTS:-0} != 1 ]]; then
                [[ $(stat -c %s "assets/$TRIT_FILE") == "$TRIT_BYTES" ]] || { echo "Incomplete packed file" >&2; exit 1; }
                runner+=(env "BONSAI_PACKED_FILE=$PWD/assets/$TRIT_FILE" "BONSAI_LOCAL_GGUF=$PWD/assets/$MODEL_LOCAL")
            fi
        else
            runner=(systemd-run --user --scope -p MemoryMax=1050M -p MemorySwapMax=0)
        fi
        ;;
    *) echo 'Usage: ./run.sh [host|kv260|fpga] [probe|bench|chat]' >&2; exit 2 ;;
esac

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
        if [[ $target == fpga ]]; then
            # Taking a recurrent-state checkpoint splits even a short prompt
            # into multiple model evaluations, each streaming gigabytes.
            args+=(--ctx-checkpoints 0)
        fi
        ;;
    *) echo 'Usage: ./run.sh [host|kv260|fpga] [probe|bench|chat]' >&2; exit 2 ;;
esac

binary="build/$target/bin/$tool"
model="assets/$MODEL_LOCAL"
[[ -x $binary ]] || { echo "Runtime is missing: $binary" >&2; exit 1; }
[[ -f $model && $(stat -c %s "$model") == "$MODEL_BYTES" ]] || {
    echo "Pinned model is missing or incomplete: $model" >&2
    exit 1
}

exec "${runner[@]}" "$binary" --model "$model" --load-mode mmap \
    --fit off "${gpu_layers[@]}" --no-repack --no-warmup --threads "$threads" \
    --batch-size 32 --ubatch-size 32 "${args[@]}"
