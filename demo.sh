#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
# The Bonsai image always uses its four HBM weight banks.
if [[ ${1:-} == banked ]]; then shift; fi
case ${1:-demo} in
    probe)   args=(--probe) ;;
    demo)    args=(--smoke) ;;
    bench)   args=(--bench) ;;
    chatbot) args=(--tokens "${2:-32}") ;;
    *) echo 'Usage: bash demo.sh [banked] [probe|demo|bench|chatbot [tokens]]' >&2; exit 2 ;;
esac
if (( $# > 2 )) || [[ $# == 2 && $1 != chatbot ]]; then
    echo 'Only chatbot accepts an output-token limit.' >&2
    exit 2
fi
exec ./deploy-hft.sh "${args[@]}"
