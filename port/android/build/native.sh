#!/bin/bash
# port/android/build/native.sh: our own programs for Android: libmain.so and what is run beside the app (libx_play.so, libx_dn.so) into $A/lib, with the package's other programs; the launcher's stand-ins for Windows' libraries into $A/dev/launcher
set -e; . "$(dirname "$0")/env.sh"; n=$PORT/android/native; cc="$CC -std=gnu11 -O2 -Wall -Wextra"; so="-shared -fPIC -Wl,-z,max-page-size=16384 -Wl,-z,defs"; l=$A/lib; w=$A/dev/launcher; rm -rf "$l"; mkdir -p "$l" "$w"
$cc $so -fvisibility=hidden $n/app.c -o $l/libmain.so -landroid -ljnigraphics -llog &
$cc $n/play.c -o $l/libx_play.so & $cc $n/dn.c -o $l/libx_dn.so &
$cc $so -I$n/sdl $PORT/x86/launcher/winlibs.c $n/sound.c -o $w/crypt32.dll -laaudio & $cc $so $n/video.c -o $w/mfplat.dll -lmediandk &
for j in $(jobs -p); do wait "$j"; done; for i in winmm kernel32 xinput1_4; do cp $w/crypt32.dll $w/$i.dll; done; for i in mfreadwrite ole32; do cp $w/mfplat.dll $w/$i.dll; done
cp $A/tools/usr/bin/clang $l/libx_clang.so; cp $A/tools/usr/bin/ld.lld $l/libx_lld.so; cp $A/tools/usr/bin/python3 $l/libx_python.so; ls -la $l
