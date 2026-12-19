#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export LC_ALL=C
sha256sum small/rtl/{math/*.sv,schedule/*.v,test/*.cpp,test/*.sv,test/*.py,verify.sh,sources.sh} \
    small/decoder.h build/small/layout.h
