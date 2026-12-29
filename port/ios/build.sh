#!/bin/bash
# port/ios/build.sh PART OUT: the trial app for iPhone. Nothing of Tango's or the game's is in it.
#   shaders OUT, reference OUT.ppm, lib OUT   on Linux (glslc, clang and Vulkan, `python3 -m pip install ziglang`, ld64.lld)
#   app OUT SHADERS LIBS MOLTENVK             on a Mac: OUT/simulator/Trial.app, and OUT/SM64DS-iphone-TEST.ipa for a device, not signed
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); port=${here%/*}; n=$port/android/native; min=16.0
case $1 in
shaders) mkdir -p "$2"; for x in gx.vert gx.frag full.vert compose.frag; do glslc --target-env=vulkan1.1 -O -mfmt=c -o "$2/$x.inc" "$n/$x"; done;;
reference)
    t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; "$here/build.sh" shaders "$t"
    clang -std=gnu11 -O2 -Wall -D_GNU_SOURCE -DSCENE_MAIN -I"$t" -I"$port/x86" -I"$port/x86/host" -I"$n" "$here/scene.c" "$n"/{gx_vk,picture,moves,driver}.c -o "$t/scene" -lvulkan -lm -lpthread
    "$t/scene" "$2";;
lib)
    mkdir -p "$2/none"; grep -v '^#define X86_AT ' "$port/x86/cpu.h" > "$2/none/cpu.h"       # ios.h says where the memory is. Not in cpu.h: a change of it makes every player's game anew
    for k in device:arm64:aarch64-ios.$min:ios simulator-arm64:arm64:aarch64-ios.$min-simulator:ios-simulator simulator-x86_64:x86_64:x86_64-ios.$min-simulator:ios-simulator; do IFS=: read -r name arch target platform <<< "$k"
        # as the game: linux/tools/cc.py. Zig brings the C headers, for macOS; those of libc are the same
        z=$(python3 -c 'import os, ziglang; print(os.path.dirname(ziglang.__file__))')
        "$z/zig" cc -target $target -isystem "$z/lib/libc/include/any-darwin-any" -I"$2/none" -std=gnu11 -fPIC -O2 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -fomit-frame-pointer -fno-stack-protector -Wall -c "$here/lib.c" -o "$2/$name.o"
        "${LLD:-ld64.lld}" -arch $arch -platform_version $platform $min 18.0 -syslibroot "$2/none" -dylib -adhoc_codesign -undefined dynamic_lookup -install_name @rpath/game.dylib -o "$2/$name.dylib" "$2/$name.o" "$here/libSystem.tbd"
    done; rm -rf "$2/none" "$2"/*.o;;
app)
    out=$2 spv=$3 libs=$4 mvk=$5; mkdir -p "$out"
    make() {                                                    # SDK TARGET LIB SLICE APP
        rm -rf "$5"; mkdir -p "$5/Frameworks"
        xcrun -sdk "$1" clang -target "$2" -std=gnu11 -O2 -Wall -fobjc-arc -I"$spv" -I"$here" -I"$port/x86/host" -I"$n" -I"$mvk/MoltenVK/include" "$here"/{main.m,scene.c} "$n"/{gx_vk,picture,moves,driver}.c "$mvk/MoltenVK/static/MoltenVK.xcframework/$4/libMoltenVK.a" \
            -framework UIKit -framework Foundation -framework QuartzCore -framework Metal -framework IOSurface -framework CoreGraphics -framework UniformTypeIdentifiers -lc++ -Wl,-export_dynamic -Wl,-rpath,@executable_path/Frameworks -o "$5/Trial"
        cp "$3" "$5/Frameworks/game.dylib"; cp "$mvk/LICENSE" "$5/MoltenVK-LICENSE.txt"; cp "$port/../LICENSE" "$5/"
        plutil -convert binary1 -o "$5/Info.plist" "$here/Info.plist"; plutil -replace CFBundleShortVersionString -string "$(cat "$port/x86/launcher/version")" "$5/Info.plist"
    }
    a=$(uname -m); make iphonesimulator $a-apple-ios$min-simulator "$libs/simulator-$a.dylib" ios-arm64_x86_64-simulator "$out/simulator/Trial.app"; codesign -s - -f "$out/simulator/Trial.app/Frameworks/game.dylib" "$out/simulator/Trial.app"
    make iphoneos arm64-apple-ios$min "$libs/device.dylib" ios-arm64 "$out/Payload/Trial.app"; (cd "$out"; rm -f SM64DS-iphone-TEST.ipa; zip -qr SM64DS-iphone-TEST.ipa Payload; rm -rf Payload);;
*) echo "$1?"; exit 2;;
esac
