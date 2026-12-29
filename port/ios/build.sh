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
    for k in device:aarch64-ios.$min:ios simulator:aarch64-ios.$min-simulator:ios-simulator; do IFS=: read -r name target platform <<< "$k"
        # as the game: linux/tools/cc.py. Zig brings the C headers, for macOS; those of libc are the same
        z=$(python3 -c 'import os, ziglang; print(os.path.dirname(ziglang.__file__))')
        "$z/zig" cc -target $target -isystem "$z/lib/libc/include/any-darwin-any" -I"$2/none" -std=gnu11 -fPIC -O2 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -fomit-frame-pointer -fno-stack-protector -Wall -c "$here/lib.c" -o "$2/$name.o"
        "${LLD:-ld64.lld}" -arch arm64 -platform_version $platform $min 18.0 -syslibroot "$2/none" -dylib -adhoc_codesign -undefined dynamic_lookup -install_name @rpath/game.dylib -o "$2/$name.dylib" "$2/$name.o" "$here/libSystem.tbd"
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
    make iphonesimulator arm64-apple-ios$min-simulator "$libs/simulator.dylib" ios-arm64_x86_64-simulator "$out/simulator/Trial.app"; codesign -s - -f "$out/simulator/Trial.app/Frameworks/game.dylib" "$out/simulator/Trial.app"
    make iphoneos arm64-apple-ios$min "$libs/device.dylib" ios-arm64 "$out/Payload/Trial.app"; (cd "$out"; rm -f SM64DS-iphone-TEST.ipa; zip -qr SM64DS-iphone-TEST.ipa Payload; rm -rf Payload);;
# ---- the app for the game (app.m): it has nothing of the game either
net)                                                            # net OUT: curl and OpenSSL for both, in OUT/iphoneos and OUT/iphonesimulator; sources and versions as port/linux/build.sh
    mkdir -p "$2"; cd "$2"; O=$PWD; j=$(sysctl -n hw.ncpu)
    get() { [ -e "$1" ] || { read -r _ _ sum url _ <<< "$(grep "^get $1 " "$port/linux/build.sh")"; curl -sSfL --retry 3 -o "$1.part" "$url"; echo "$sum  $1.part" | shasum -a 256 -c -; mv "$1.part" "$1"; }; }
    for k in iphoneos:ios64-xcrun iphonesimulator:iossimulator-arm64-xcrun; do IFS=: read -r sdk target <<< "$k"; n=$O/$sdk; v=-mios-version-min=$min; [ $sdk = iphoneos ] || v=-mios-simulator-version-min=$min; [ ! -e "$n/lib/libcurl.a" ] || continue; get openssl.tar.gz; get curl.tar.xz
        (mkdir -p "$O/src/$sdk/o" "$O/src/$sdk/c"; tar -xf openssl.tar.gz -C "$O/src/$sdk/o" --strip-components 1; tar -xf curl.tar.xz -C "$O/src/$sdk/c" --strip-components 1
        cd "$O/src/$sdk/o"; ./Configure "$target" $v no-shared no-tests no-apps no-docs no-engine no-legacy no-ssl3 no-dtls no-comp no-module no-async --prefix="$n" --libdir=lib; make -j"$j" build_libs; make install_dev
        cd "$O/src/$sdk"; cmake -S c -B cb -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$min -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON \
          -DCURL_USE_OPENSSL=ON -DUSE_APPLE_SECTRUST=ON -DOPENSSL_INCLUDE_DIR="$n/include" -DOPENSSL_CRYPTO_LIBRARY="$n/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$n/lib/libssl.a" -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF \
          -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_DISABLE_LDAP=ON -DCMAKE_INSTALL_PREFIX="$n"; cmake --build cb -j "$j" --target install; cp "$O/src/$sdk/c/COPYING" "$n/curl-LICENSE.txt"; cp "$O/src/$sdk/o/LICENSE.txt" "$n/OpenSSL-LICENSE.txt") > "$O/$sdk.log" 2>&1 || { tail -40 "$O/$sdk.log"; exit 1; }
    done;;
shell)                                                          # shell OUT NEEDS NET MOLTENVK: OUT/simulator/SM64DS.app and OUT/SM64DS-iphone.ipa. NEEDS: what game.dylib looks for in the app (tools/needs.sh)
    out=$2 needs=$3 net=$4 mvk=$5; mkdir -p "$out"; u=(); while read -r x; do u+=("-Wl,-u,$x"); done < "$needs"
    make() {                                                    # SDK TARGET SLICE APP
        rm -rf "$4"; mkdir -p "$4/Frameworks"
        xcrun -sdk "$1" clang -target "$2" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fobjc-arc -I"$n" -I"$n/sdl" "$here"/{app,controls,keys}.m "$n/sound.c" "$mvk/MoltenVK/static/MoltenVK.xcframework/$3/libMoltenVK.a" "$net/$1"/lib/lib{curl,ssl,crypto}.a "${u[@]}" \
            -framework UIKit -framework Foundation -framework QuartzCore -framework Metal -framework IOSurface -framework CoreGraphics -framework GameController -framework AVFAudio -framework AudioToolbox -framework Security -framework CoreFoundation -framework SystemConfiguration \
            -lc++ -Wl,-export_dynamic -Wl,-rpath,@executable_path/Frameworks -o "$4/SM64DS"
        cp "$mvk/LICENSE" "$4/MoltenVK-LICENSE.txt"; cp "$net/$1"/*-LICENSE.txt "$4/"; cp "$port/../LICENSE" "$here"/icon/*.png "$4/"
        plutil -convert binary1 -o "$4/Info.plist" "$here/app.plist"; plutil -replace CFBundleShortVersionString -string "$(cat "$port/x86/launcher/version")" "$4/Info.plist"
    }
    make iphonesimulator arm64-apple-ios$min-simulator ios-arm64_x86_64-simulator "$out/simulator/SM64DS.app"
    make iphoneos arm64-apple-ios$min ios-arm64 "$out/Payload/SM64DS.app"; (cd "$out"; rm -f SM64DS-iphone.ipa; zip -qr SM64DS-iphone.ipa Payload; rm -rf Payload);;
*) echo "$1?"; exit 2;;
esac
