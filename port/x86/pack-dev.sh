#!/bin/bash
# port/x86/pack-dev.sh: shared deterministic dev.tgz packaging for Android and Quest.
set -e; set -o pipefail; kind=$1; d=$2; a=$3
case $kind in
    android) fit=src/port/android/tools/fit.py;;
    quest) fit=src/port/x86/quest/fit.py;;
    *) echo "usage: $0 android|quest DEV ASSETS" >&2; exit 2;;
esac
(
    cd "$d"
    {
        find launcher ! -type d
        printf '%s\n' src/port/x86/launcher/unpack.py "$fit"
    } | LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-16 > launcher.id
)
mkdir -p "$a"
archive=$a/dev.tgz; tmp=$archive.tmp
trap 'rm -f "$tmp"' EXIT
files=(.); exclude=()
if [ "$kind" = android ]; then
    # "end" comes last: with it on the phone everything before it is there too (app.c)
    echo all > "$d/end"
    files+=(end); exclude=(--exclude=./end)
fi
tar -C "$d" --sort=name --format=gnu --owner=0 --group=0 --numeric-owner \
    --mtime=@0 "${exclude[@]}" -cf - "${files[@]}" |
    gzip -6 -n > "$tmp"
mv "$tmp" "$archive"
trap - EXIT
sha256sum "$archive" | cut -c1-16 > "$a/dev.id"
if [ "$kind" = android ]; then du -sh "$d"/* | sort -h; else du -sh "$d" "$d"/* | sort -h; fi
ls -la "$a"
