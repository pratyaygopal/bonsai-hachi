#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
source sources.env
mkdir -p assets

fetch() {
    local url=$1 destination=$2 sha=$3 expected_bytes=${4:-}
    if [[ ! -e $destination ]]; then
        if [[ -z $expected_bytes || ! -f $destination.partial ||
              $(stat -c %s "$destination.partial") != "$expected_bytes" ]]; then
            curl --fail --location --retry 2 --continue-at - \
                --output "$destination.partial" "$url"
        fi
        printf '%s  %s\n' "$sha" "$destination.partial" | sha256sum --check
        mv -- "$destination.partial" "$destination"
    else
        printf '%s  %s\n' "$sha" "$destination" | sha256sum --check
    fi
}

case ${1:-all} in
    all|llama)
        fetch "https://codeload.github.com/ggml-org/llama.cpp/tar.gz/$LLAMA_REV" \
            assets/llama-cpp.tar.gz "$LLAMA_SHA"
        ;;
    model) ;;
    *) echo 'Usage: ./fetch.sh [all|llama|model]' >&2; exit 2 ;;
esac
if [[ ${1:-all} != llama ]]; then
    fetch "https://huggingface.co/$MODEL_REPO/resolve/$MODEL_REV/$MODEL_FILE" \
        "assets/$MODEL_LOCAL" "$MODEL_SHA" "$MODEL_BYTES"
fi
