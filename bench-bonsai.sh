#!/usr/bin/env bash
exec "$(dirname -- "${BASH_SOURCE[0]}")/compare-hft.py" "$@" --model bonsai
