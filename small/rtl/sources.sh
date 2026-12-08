#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export LC_ALL=C
sha256sum small/rtl/{math/*.sv,schedule/*.v,component.xml,test/*,verify.sh,sources.sh,build.sh} \
    small/{system.tcl,package.sh,bonsai-small.dts,decoder.h} hardware/{pl_clock.xdc,shell.json} build/small/layout.h
