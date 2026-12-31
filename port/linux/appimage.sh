#!/bin/bash
# Join the pinned type 2 runtime and SquashFS for Linux or Steam Frame.
set -euo pipefail
runtime=$1 fs=$2 out=$3 asset=$4
# Gear Lever needs latest-all because our releases are marked as prereleases.
info="gh-releases-zsync|mitch030504|sm64ds-ports|latest-all|$asset.zsync"
read -r offset size < <(objdump -h "$runtime" | awk '$2 == ".upd_info" {print $6, $3}')
(( ${#info} < 16#$size ))
cat "$runtime" "$fs" > "$out"
printf '%s\0' "$info" | dd of="$out" bs=1 seek=$((16#$offset)) conv=notrunc status=none
readelf -p .upd_info -W "$out" | grep -Fq "$info"
chmod +x "$out"; ls -l "$out"
