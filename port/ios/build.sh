#!/bin/bash
# port/ios/build.sh PART OUT: the trial app for iPhone. Nothing of Tango's or the game's is in it.
#   shaders OUT, reference OUT.ppm, lib OUT   on Linux (glslc, clang and Vulkan, `python3 -m pip install ziglang`, ld64.lld)
#   app OUT SHADERS LIBS MOLTENVK             on a Mac: OUT/simulator/Trial.app, and OUT/SM64DS-iphone-TEST.ipa for a device, not signed
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); port=${here%/*}; n=$port/android/native; min=15.0
id() { LC_ALL=C sort | tr '\n' '\0' | xargs -0 shasum -a 256 | shasum -a 256 | cut -c1-16; }
case $1 in
shaders) mkdir -p "$2"; for x in gx.vert gx.frag full.vert compose.frag; do glslc --target-env=vulkan1.1 -O -mfmt=c -o "$2/$x.inc" "$n/$x"; done; glslc --target-env=vulkan1.1 -O -DZ -mfmt=c -o "$2/gx_z.frag.inc" "$n/gx.frag";;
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
net)                                                            # net OUT: curl and OpenSSL for both, in OUT/iphoneos and OUT/iphonesimulator; sources and versions as port/linux/build.sh. With OpenSSL's old algorithms: AltStore's certificate file is in RC2 (phone/sign.cpp)
    mkdir -p "$2"; cd "$2"; O=$PWD; j=$(sysctl -n hw.ncpu)
    get() { read -r _ _ sum url _ <<< "$(grep "^get $1 " "$port/linux/build.sh")"; if ! echo "$sum  $1" | shasum -a 256 -c - > /dev/null 2>&1; then rm -f "$1" "$1.part"; curl -sSfL --retry 3 -o "$1.part" "$url"; echo "$sum  $1.part" | shasum -a 256 -c -; mv "$1.part" "$1"; fi; }
    for k in iphoneos:ios64-xcrun iphonesimulator:iossimulator-arm64-xcrun; do IFS=: read -r sdk target <<< "$k"; n=$O/$sdk; v=-mios-version-min=$min; [ $sdk = iphoneos ] || v=-mios-simulator-version-min=$min; [ ! -e "$n/lib/libcurl.a" ] || continue; get openssl.tar.gz; get curl.tar.xz
        (mkdir -p "$O/src/$sdk/o" "$O/src/$sdk/c"; tar -xf openssl.tar.gz -C "$O/src/$sdk/o" --strip-components 1; tar -xf curl.tar.xz -C "$O/src/$sdk/c" --strip-components 1
        cd "$O/src/$sdk/o"; ./Configure "$target" $v no-shared no-tests no-apps no-docs no-engine no-ssl3 no-dtls no-comp no-module no-async --prefix="$n" --libdir=lib; make -j"$j" build_libs; make install_dev
        cd "$O/src/$sdk"; cmake -S c -B cb -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$min -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON \
          -DCURL_USE_OPENSSL=ON -DUSE_APPLE_SECTRUST=ON -DOPENSSL_INCLUDE_DIR="$n/include" -DOPENSSL_CRYPTO_LIBRARY="$n/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$n/lib/libssl.a" -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF \
          -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_DISABLE_LDAP=ON -DCMAKE_INSTALL_PREFIX="$n"; cmake --build cb -j "$j" --target install; cp "$O/src/$sdk/c/COPYING" "$n/curl-LICENSE.txt"; cp "$O/src/$sdk/o/LICENSE.txt" "$n/OpenSSL-LICENSE.txt") > "$O/$sdk.log" 2>&1 || { tail -40 "$O/$sdk.log"; exit 1; }
    done;;
tools)                                                          # tools OUT SDK [MINUTES]: Clang and its linker for an iPhone (iphoneos) or the simulator: OUT/SDK/libmaker.dylib (make/tools.cpp), clang's own headers and its licence. An hour or two; stops after MINUTES and goes on the next time
    mkdir -p "$2"; cd "$2"; O=$PWD sdk=$3 v=23.1.8; t=arm64-apple-ios$min; [ "$sdk" = iphoneos ] || t=$t-simulator
    sum=3c29e3e3f31b01df916fabbbf3590bb1901e6e88f96daa1891f9722a33916433
    if [ ! -f src/.llvm-id ] || [ "$(cat src/.llvm-id)" != "$v $sum" ]; then
        if ! echo "$sum  l.tar.xz" | shasum -a 256 -c - > /dev/null 2>&1; then
            rm -f l.tar.xz l.tar.xz.part; curl -sSfL --retry 3 -o l.tar.xz.part "https://github.com/llvm/llvm-project/releases/download/llvmorg-$v/llvm-project-$v.src.tar.xz"
            echo "$sum  l.tar.xz.part" | shasum -a 256 -c -; mv l.tar.xz.part l.tar.xz
        fi
        rm -rf src src.part; mkdir -p src.part
        tar xJf l.tar.xz -C src.part --strip-components 1 "llvm-project-$v.src"/{llvm,clang,lld,cmake,third-party,libunwind,libc}
        echo "$v $sum" > src.part/.llvm-id; mv src.part src; rm l.tar.xz
    fi
    set -- "$2" "$3" "${4:-600}"; end=$((SECONDS + $3 * 60))
    c="-DCMAKE_BUILD_TYPE=MinSizeRel -DLLVM_TARGETS_TO_BUILD=AArch64 -DLLVM_ENABLE_PROJECTS=clang;lld -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_DOCS=OFF -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_LIBPFM=OFF -DCLANG_ENABLE_STATIC_ANALYZER=OFF -DCLANG_ENABLE_OBJC_REWRITER=OFF -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON"          # ccache keeps nothing that was made with those headers
    cc=(); ! command -v ccache > /dev/null || cc=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
    cmake -G Ninja -S src/llvm -B host $c "${cc[@]}"; ninja -C host llvm-tblgen llvm-min-tblgen clang-tblgen          # what writes a part of the source, for this Mac
    cmake -G Ninja -S src/llvm -B "$sdk-build" $c "${cc[@]}" -DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$min -DLLVM_HOST_TRIPLE="$t" -DLLVM_NATIVE_TOOL_DIR="$O/host/bin" \
        -DCMAKE_MACOSX_BUNDLE=OFF -DLLVM_ENABLE_BACKTRACES=OFF -DLLVM_ENABLE_CRASH_OVERRIDES=OFF -DLLVM_BUILD_TOOLS=OFF -DCLANG_BUILD_TOOLS=OFF -DLLD_BUILD_TOOLS=OFF -DLLVM_EXTERNAL_PROJECTS=maker -DLLVM_EXTERNAL_MAKER_SOURCE_DIR="$here/make"
    # Darwin, not iOS, as LLVM's own platforms/iOS.cmake has it: it takes iOS for a Linux when it links
    ninja -C "$sdk-build" -t commands maker | grep dynamiclib | tr " " "\n" | grep -E "^-(l|m|Wl|arch|z)" | sort -u | tr "\n" " "; echo
    ninja -C "$sdk-build" maker clang-resource-headers & w=$!; while kill -0 $w 2> /dev/null; do [ $SECONDS -lt $end ] || { kill -INT $w; wait $w || true; echo "not done yet: once more"; exit 75; }; sleep 5; done; wait $w
    rm -rf "${sdk:?}"; mkdir -p "$sdk/clang"; cp -L "$sdk-build/lib/libmaker.dylib" "$sdk/"; xcrun strip -x "$sdk/libmaker.dylib"; codesign -s - -f "$sdk/libmaker.dylib"; cp -r "$sdk-build"/lib/clang/*/include "$sdk/clang/"; cp src/llvm/LICENSE.TXT "$sdk/LLVM-LICENSE.txt"
    ls -la "$sdk"; xcrun otool -L "$sdk/libmaker.dylib"; xcrun nm -gU "$sdk/libmaker.dylib" | grep _tool_;;
maker)                                                          # maker OUT: what else the app needs to make and sign the game: Python (OUT/Python.xcframework), capstone (OUT/SDK/libcapstone.dylib), zsign's source
    mkdir -p "$2"; cd "$2"; O=$PWD
    get() { if ! echo "$2  $1" | shasum -a 256 -c - > /dev/null 2>&1; then rm -f "$1" "$1.part"; curl -sSfL --retry 3 -o "$1.part" "$3"; echo "$2  $1.part" | shasum -a 256 -c -; mv "$1.part" "$1"; fi; }
    get python.tar.gz 6325ff19b7ec06d0d90b882903d24000ff6935f1e8936674a100c6115cca26f2 https://github.com/beeware/Python-Apple-support/releases/download/3.14-b16/Python-3.14-iOS-support.b16.tar.gz
    get capstone.tar.gz 0429af292ddc604d3c9344696807e281d5e728db029f00e6a4ea9e3bff1aac9e "$(curl -sSf https://pypi.org/pypi/capstone/5.0.9/json | python3 -c 'import json, sys; print(next(u["url"] for u in json.load(sys.stdin)["urls"] if u["packagetype"] == "sdist"))')"
    [ -d zsign ] || { git init -q zsign; git -C zsign fetch -q --depth 1 https://github.com/zhlynn/zsign 9299685bab7ef99827e06e5dfda93af747386590; git -C zsign checkout -q FETCH_HEAD; }          # v1.1.3
    [ -d Python.xcframework ] || tar xzf python.tar.gz
    [ -d capstone ] || { mkdir capstone; tar xzf capstone.tar.gz -C capstone --strip-components 1; }
    for sdk in iphoneos iphonesimulator; do [ -e "$sdk/libcapstone.dylib" ] || { cmake -S capstone/src -B "c-$sdk" -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_SYSTEM_PROCESSOR=arm64 -DCAPSTONE_BUILD_MACOS_THIN=ON -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$min -DCMAKE_BUILD_TYPE=Release -DCMAKE_MACOSX_BUNDLE=OFF \
        -DBUILD_SHARED_LIBS=ON -DCAPSTONE_BUILD_SHARED_LIBS=ON -DCAPSTONE_ARCHITECTURE_DEFAULT=OFF -DCAPSTONE_X86_SUPPORT=ON -DCAPSTONE_BUILD_CSTOOL=OFF -DCAPSTONE_BUILD_TESTS=OFF -DCMAKE_INSTALL_NAME_DIR=@rpath > /dev/null
        cmake --build "c-$sdk" -j "$(sysctl -n hw.ncpu)" > /dev/null; mkdir -p "$sdk"; cp -L "$(find "c-$sdk" -name 'libcapstone*.dylib' | head -1)" "$sdk/libcapstone.dylib"; }; done; ls -la iphone*;;
shell)                                                          # shell OUT NEEDS NET MOLTENVK MAKER DEV TOOLS LAUNCHER: OUT/simulator/SM64DS.app and OUT/SM64DS-iphone.ipa. MAKER: the part above; DEV: phone/pack.sh's folder; TOOLS: the part tools (TOOLS/SDK/libmaker.dylib); LAUNCHER: launcher/net.sh's folder, for a device only. NEEDS: what game.dylib looks for in the app (tools/needs.sh)
    out=$2 needs=$3 net=$4 mvk=$5 k=$6 dev=$7 tools=$8 launcher=$9; mkdir -p "$out"; u=(); while read -r x; do u+=("-Wl,-u,$x"); done < "$needs"
    make() {                                                    # SDK TARGET SLICE APP
        rm -rf "$4"; mkdir -p "$4/Frameworks"; t=$(mktemp -d); py=$k/Python.xcframework/ios-arm64; [ "$1" = iphoneos ] || py=$k/Python.xcframework/ios-arm64_x86_64-simulator
        for x in "$here/phone/sign.cpp" "$k"/zsign/src/{openssl,macho,archo,signing}.cpp "$k"/zsign/src/common/{fs,util,log,sha,json}.cpp; do xcrun -sdk "$1" clang++ -target "$2" -std=c++17 -O2 -w -I"$k/zsign/src" -I"$k/zsign/src/common" -I"$net/$1/include" -c "$x" -o "$t/$(basename "$x" .cpp).o"; done
        xcrun -sdk "$1" clang -target "$2" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fobjc-arc -I"$n" -I"$n/sdl" "$here"/{app,controls,keys,launch,signin,setup}.m "$here"/{again,launcher/compile}.c "$n/sound.c" "$t"/*.o -F"$py" -framework Python "$mvk/MoltenVK/static/MoltenVK.xcframework/$3/libMoltenVK.a" "$net/$1"/lib/lib{curl,ssl,crypto}.a "${u[@]}" \
            -framework UIKit -framework UniformTypeIdentifiers -framework Foundation -framework QuartzCore -framework Metal -framework IOSurface -framework CoreGraphics -framework GameController -framework AVFAudio -framework AudioToolbox -framework Security -framework SafariServices -framework CoreImage -framework CoreFoundation -framework SystemConfiguration \
            -lc++ -Wl,-export_dynamic -Wl,-rpath,@executable_path/Frameworks -o "$4/SM64DS"
        # ---- what makes the game: our C and the translator, Python with its binary modules as libraries (an .fwork file says where each is), the compiler
        cp -r "$dev" "$4/dev"; cp -r "$tools/$1/clang" "$4/dev/clang"; cp "$tools/$1/libmaker.dylib" "$k/$1/libcapstone.dylib" "$4/Frameworks/"; cp -r "$py/Python.framework" "$4/Frameworks/"; rm -rf "$4/Frameworks/Python.framework/Headers"
        base=$(cd "$4/dev"; { echo base.id; find clang -type f; echo ../Frameworks/libmaker.dylib; echo ../Frameworks/libcapstone.dylib; } | id); echo "$base" > "$4/dev/base.id"
        l=$py/lib-arm64/python3.14; (cd "$l"; find . -type f ! -name '*.so' ! -name '*.pyc' ! -path '*/config-*') | while read -r x; do mkdir -p "$4/dev/python/$(dirname "$x")"; cp "$l/$x" "$4/dev/python/$x"; done; mkdir -p "$4/dev/python/lib-dynload"
        for x in "$l"/lib-dynload/*.so; do m=$(basename "$x" .so); b=${m%%.*}; case $b in _test* | xx* | _xx* | _codecs_* | _sqlite3 | _dbm | _ctypes_test) continue;; esac; cp "$x" "$4/Frameworks/py$b.dylib"; echo "Frameworks/py$b.dylib" > "$4/dev/python/lib-dynload/$m.fwork"; done
        if [ "$1" = iphoneos ]; then                            # what Tango's launcher needs (launch.m), and Windows' functions it calls, under their names there
            cp -r "$launcher/net" "$4/dev/net"; mv "$4"/dev/net/*.txt "$4/"; cp "$launcher"/lib/*.dylib "$4/Frameworks/"
            stamp=$(l=$(cd "$launcher" && pwd); cd "$4/dev"; { find net -type f ! -name id; printf '%s\n' src/port/x86/launcher/unpack.py src/port/android/tools/launcher.py src/port/android/tools/cc.py src/port/x86/cpu.h ../Frameworks/libmaker.dylib; find clang -type f; for x in "$l"/lib/*.dylib; do echo "../Frameworks/${x##*/}"; done; } | id)
            recipe=$(cd "$here"; { shasum -a 256 launcher/compile.c; sed -n '/^shell)/,/^    make iphonesimulator/p' build.sh; } | shasum -a 256 | cut -d' ' -f1)
            stamp=$(printf '%s\n%s\n' "$recipe" "$stamp" | shasum -a 256 | cut -c1-16); echo "$stamp" > "$4/dev/net/id"
            for x in crypt32 kernel32 winmm xinput1_4; do xcrun -sdk "$1" clang -target "$2" -std=gnu11 -O2 -Wall -Wextra -dynamiclib -Wl,-undefined,dynamic_lookup -install_name "@rpath/$x.dll.dylib" -I"$n/sdl" "$port/x86/launcher/winlibs.c" -o "$4/Frameworks/$x.dll.dylib"; done
        fi
        cp "$tools/$1/LLVM-LICENSE.txt" "$4/"; cp "$k/zsign/LICENSE" "$4/zsign-LICENSE.txt"; cp "$k/capstone/LICENSE.TXT" "$4/capstone-LICENSE.txt"; cp "$dev/python/LICENSE.txt" "$4/Python-LICENSE.txt"
        cp "$mvk/LICENSE" "$4/MoltenVK-LICENSE.txt"; cp "$net/$1"/*-LICENSE.txt "$4/"; cp "$port/../LICENSE" "$here"/icon/*.png "$4/"
        plutil -convert binary1 -o "$4/Info.plist" "$here/app.plist"; plutil -replace CFBundleShortVersionString -string "$(cat "$port/x86/launcher/version")" "$4/Info.plist"
    }
    make iphonesimulator arm64-apple-ios$min-simulator ios-arm64_x86_64-simulator "$out/simulator/SM64DS.app"
    make iphoneos arm64-apple-ios$min ios-arm64 "$out/Payload/SM64DS.app"; (cd "$out"; rm -f SM64DS-iphone.ipa; zip -qr SM64DS-iphone.ipa Payload; rm -rf Payload);;
*) echo "$1?"; exit 2;;
esac
