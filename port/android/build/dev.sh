#!/bin/bash
# port/android/build/dev.sh: everything the app needs to make the game on the phone into $A/dev and $A/assets/dev.tgz, which apk.sh packs: libraries, headers, our sources, the drawn-ahead shaders, .NET. Nothing of Tango's is in it, and no programs: they are in the package's lib folder (native.sh)
set -e; . "$(dirname "$0")/env.sh"; d=$A/dev
if [ "${1:-}" = --pack ]; then bash "$PORT/x86/pack-dev.sh" android "$d" "$A/assets"; exit; fi
rm -rf "$d"; mkdir -p $d/{inc,lib,spv,launcher,ssl,src/port/{x86/host,x86/launcher,android/native/sdl,android/tools,third_party}}
[ -f $A/tools/complete ] && [ -x $A/tools/usr/bin/clang ] && [ -x $A/tools/usr/bin/ld.lld ] && [ -x $A/tools/usr/bin/python3 ] || "$PORT/android/build/tools.sh"
[ -s $A/net/out/lib/libcurl.a ] && [ -s $A/net/out/lib/libssl.a ] && [ -s $A/net/out/lib/libcrypto.a ] || "$PORT/android/build/net.sh"
cp -r $A/tools/usr $d/; rm -r $d/usr/bin; s=$T/sysroot/usr; cp -r $s/include/. $d/inc/; rm -rf $d/inc/c++ $d/inc/{arm-linux-androideabi,i686-linux-android,riscv64-linux-android}; for x in aarch64 x86_64; do [ $x = $A ] || rm -rf $d/inc/$x-linux-android; done; cp -r $A/net/out/include/. $d/inc/
k=$s/lib/$A-linux-android; cp $k/29/{crtbegin_so.o,crtend_so.o,lib{vulkan,android,log,aaudio,z,m,dl,c}.so} $k/lib{c++_static,c++abi}.a $A/net/out/lib/*.a $d/lib/; r=$(find $T/lib/clang -name libclang_rt.builtins-$A-android.a | head -1); cp "$r" "$(dirname "$r")/$A/libunwind.a" $d/lib/
"$T/bin/llvm-strip" --strip-debug $d/lib/*.a $d/lib/*.o
cp $PORT/x86/*.{c,h,py,txt} $d/src/port/x86/; rm $d/src/port/x86/testlib.c; cp -r $PORT/x86/host/. $d/src/port/x86/host/; cp $PORT/android/native/*.{c,h} $d/src/port/android/native/; cp $PORT/android/native/sdl/SDL.h $d/src/port/android/native/sdl/; rm $d/src/port/android/native/{app,play,dn,link,video}.[ch]* 2> /dev/null || true
cp $PORT/android/tools/*.py $d/src/port/android/tools/; cp -r $PORT/third_party/stb $d/src/port/third_party/
g=$(ls $NDK/shader-tools/*/glslc); for x in gx.vert gx.frag full.vert compose.frag; do $g --target-env=vulkan1.1 -O -mfmt=c -o $d/spv/$x.inc $PORT/android/native/$x; done; $g --target-env=vulkan1.1 -O -DZ -mfmt=c -o $d/spv/gx_z.frag.inc $PORT/android/native/gx.frag
"$PORT/x86/build-ids.sh" android "$d"
cp $PORT/x86/launcher/unpack.py $d/src/port/x86/launcher/; cp $A/tools/all/data/data/com.termux/files/usr/lib/lib{crypto,ssl}.so.3 $d/ssl/
"$PORT/android/build/net10.sh" $d > /dev/null; "$PORT/android/build/native.sh" > /dev/null
bash "$PORT/x86/pack-dev.sh" android "$d" "$A/assets"
