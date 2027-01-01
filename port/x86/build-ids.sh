#!/bin/bash
# build-ids.sh PLATFORM DEV. Only changes to the translator, compiler or its ABI
# invalidate the expensive objects. Our own code and libraries just need a relink.
set -euo pipefail
cd "$2"
id() { LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-16; }
inputs=(inc lib spv src); exclude=( ! -path src/port/x86/vr_game.c ! -path src/port/x86/testlib.c )
capstone() { [ ! -d "$1" ] || find "$1" -type f ! -name '*.pyc' ! -path '*/__pycache__/*'; }
case $1 in
    android) cc=android/tools; tools() { find usr -type f; echo ../tools/usr/bin/clang; echo ../tools/usr/bin/ld.lld; };;
    quest) cc=x86/quest; tools() { find usr -type f; }; exclude=();;
    ios) cc=android/tools; inputs=(inc libc spv src); tools() { capstone python/site-packages/capstone; };; # build.sh adds libmaker and Clang's headers for the selected SDK
    linux) cc=linux/tools; inputs+=(link); tools() { echo zig/zig; capstone python/lib/python3.13/site-packages/capstone; };;
    *) exit 2;;
esac
{ tools; printf 'src/port/%s\n' x86/{x86c.py,hooks.txt,cpu.h} "$cc/cc.py"; } | id > base.id
# A builder change invalidates DLLs without recompiling the game.
if [ -f "src/port/$cc/mod.py" ]; then
    printf '%s\n' base.id "src/port/$cc/mod.py" src/port/x86/run.h | id > mod.id
fi
# Benchmark, mod, launcher and downloader scripts run separately from the game.
find "${inputs[@]}" ! -type d ! -name '*.pyc' ! -path src/port/x86/probe.c "${exclude[@]}" \
    \( ! -name '*.py' -o -name cc.py -o -name translate.py \) | id > game.id
