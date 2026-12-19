#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
usage() { echo 'Usage: ./deploy-hft.sh [--tokens N|max | --probe | --smoke | --bench | --prepare]'; }
case ${1:-deploy} in
    deploy)    args=(chatbot 128) ;;
    --tokens)  (( $# == 2 )) || { usage >&2; exit 2; }; args=(chatbot "$2"); shift ;;
    --probe)   args=(probe) ;;
    --smoke)   args=(banked demo) ;;
    --bench)   args=(banked bench) ;;
    --prepare) (( $# == 1 )) || { usage >&2; exit 2; }; ./prepare-model.sh banked; exec ./small/u55c/chat-assets.sh ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac
(( $# <= 1 )) || { usage >&2; exit 2; }
exec ./demo.sh "${args[@]}"
