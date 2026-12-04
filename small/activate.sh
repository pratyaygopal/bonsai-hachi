#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
active=$(xmutil listapps | awk '$NF ~ /^0,?$/ {print $1}')
for n in /sys/class/uio/uio*/name; do
    [[ -f $n && $(cat "$n") == "$active" ]] || continue
    device=/dev/$(basename "$(dirname "$n")")
    if fuser "$device" >/dev/null 2>&1; then echo "FPGA in use through $device" >&2; exit 1; fi
done
fw=bonsai-small
install -d "/lib/firmware/xilinx/$fw"
install -m644 firmware/$fw/{bonsai-small.bit.bin,bonsai-small.dtbo,shell.json} "/lib/firmware/xilinx/$fw/"
if [[ -n $active ]]; then xmutil unloadapp; fi
if ! xmutil loadapp "$fw"; then
    if [[ -n $active && $active != "$fw" ]]; then xmutil loadapp "$active"; fi
    exit 1
fi
grep -lx "$fw" /sys/class/uio/uio*/name
