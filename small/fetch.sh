#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
url=https://huggingface.co/prism-ml/Ternary-Bonsai-1.7B-gguf/resolve/40e40ecfe50bdfab51628042b1f8f4e97f08acd0/Ternary-Bonsai-1.7B-Q2_0_g64.gguf
sha=6d0ecb3d9055969b5cde332b6fdb60e67ed3599e9f73e56b977731e1467e5c91
mkdir -p assets
file=assets/bonsai-1.7b.gguf
if [[ -f $file ]] && printf '%s  %s\n' "$sha" "$file" | sha256sum --status -c; then exit 0; fi
tmp=$(mktemp assets/.small.XXXXXXXX)
trap 'rm -f -- "$tmp"' EXIT
curl --fail --location --retry 3 "$url" -o "$tmp"
printf '%s  %s\n' "$sha" "$tmp" | sha256sum -c
mv "$tmp" "$file"
