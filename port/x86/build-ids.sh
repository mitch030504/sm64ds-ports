#!/bin/bash
# build-ids.sh PLATFORM DEV. Only changes to the translator, compiler or its ABI
# invalidate the expensive objects. Our own code and libraries just need a relink.
set -euo pipefail
cd "$2"
id() { LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-16; }
inputs=(inc lib spv src)
case $1 in
    android) cc=android/tools; tools() { find usr -type f; echo ../tools/usr/bin/clang; echo ../tools/usr/bin/ld.lld; };;
    quest) cc=x86/quest; tools() { find usr -type f; };;
    ios) cc=android/tools; inputs=(inc libc spv src); tools() { :; };; # build.sh adds libmaker for the selected SDK
    linux) cc=linux/tools; inputs+=(link); tools() { echo zig/zig; };;
    *) exit 2;;
esac
{ tools; printf 'src/port/%s\n' x86/{x86c.py,hooks.txt,cpu.h} "$cc/cc.py"; } | id > base.id
# Benchmark, mod, launcher and downloader scripts run separately from the game.
find "${inputs[@]}" ! -type d ! -name '*.pyc' ! -path src/port/x86/probe.c \
    \( ! -name '*.py' -o -name cc.py -o -name translate.py \) | id > game.id
