#!/bin/bash
# port/android/build/native.sh: our own programs for Android: libmain.so and what is run beside the app (libx_play.so, libx_dn.so) into $A/lib, with the package's other programs; the launcher's stand-ins for Windows' libraries into $A/dev/launcher
set -e; . "$(dirname "$0")/env.sh"; n=$PORT/android/native; cc="$CC -std=gnu11 -O2 -Wall -Wextra"; so="-shared -fPIC -Wl,-z,max-page-size=16384 -Wl,-z,defs"; l=$A/lib; w=$A/dev/launcher; rm -rf "$l"; mkdir -p "$l" "$w"; pids=()
$cc $so -fvisibility=hidden $n/app.c -o $l/libmain.so -landroid -ljnigraphics -llog &
pids+=("$!")
$cc $n/play.c -o $l/libx_play.so &
pids+=("$!")
$cc $n/dn.c -o $l/libx_dn.so &
pids+=("$!")
$cc $so -I$n/sdl $PORT/x86/launcher/winlibs.c $n/sound.c -o $w/crypt32.dll -laaudio &
pids+=("$!")
$cc $so $n/video.c -o $w/mfplat.dll -lmediandk &
pids+=("$!")
if [ $A = aarch64 ]; then          # only what loads a driver the player chose: native/driver.c
  a=$PORT/third_party/adrenotools; b=$a/lib/linkernsbypass; cx="$T/bin/$A-linux-android29-clang++ -std=c++20 -O2 -Wall -Wextra -static-libstdc++ $so -Wl,-s,--exclude-libs,ALL -I$a -I$a/include -I$b"
  $cx -Wl,-Bsymbolic $a/src/driver.cpp $b/*.cpp -o $l/libadrenotools.so -Wl,-soname,libadrenotools.so -landroid -llog -ldl &
  pids+=("$!")
  { $cx -fvisibility=hidden $a/src/hook/hook_impl.cpp $b/*.cpp -o $l/libhook_impl.so -Wl,-soname,libhook_impl.so -landroid -llog -ldl && $cc $so -Wl,-s,-z,global $a/src/hook/main_hook.c -o $l/libmain_hook.so -Wl,-soname,libmain_hook.so -L$l -lhook_impl; } &
  pids+=("$!")
fi
status=0
for j in "${pids[@]}"; do wait "$j" || status=$?; done
[ "$status" = 0 ] || exit "$status"
for i in winmm kernel32 xinput1_4; do cp $w/crypt32.dll $w/$i.dll; done; for i in mfreadwrite ole32; do cp $w/mfplat.dll $w/$i.dll; done
cp $A/tools/usr/bin/clang $l/libx_clang.so; cp $A/tools/usr/bin/ld.lld $l/libx_lld.so; cp $A/tools/usr/bin/python3 $l/libx_python.so; ls -la $l
