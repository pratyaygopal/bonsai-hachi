#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
fw=bonsai-projection
active=$(xmutil listapps | awk '$NF ~ /^0,?$/ {print $1}')
for name in /sys/class/uio/uio*/name; do
    [[ -f $name && $(cat "$name") == "$active" ]] || continue
    device=$(basename "$(dirname "$name")")
    if fuser "/dev/$device" >/dev/null 2>&1; then
        echo "The running $active process is using /dev/$device." >&2
        exit 1
    fi
done
install -d "/lib/firmware/xilinx/$fw"
install -m 644 build/pl/firmware/"$fw"/{bonsai-projection.bit.bin,bonsai-projection.dtbo,shell.json} "/lib/firmware/xilinx/$fw/"
if [[ -n $active ]]; then xmutil unloadapp; fi
if ! xmutil loadapp "$fw"; then
    if [[ -n $active && $active != "$fw" ]]; then xmutil loadapp "$active"; fi
    exit 1
fi
name=$(grep -lx "$fw" /sys/class/uio/uio*/name)
size=$(cat "$(dirname "$name")/maps/map0/size")
(( size == 0x40000 ))
echo "Loaded four Bonsai projection engines through $name."
