#!/bin/bash
# port/linux/build.sh OUT [VERSION]: the game's Linux AppImage out of this repository, in the folder OUT: OUT/dev is what it brings along, OUT/dl the downloads (kept). Nothing of Tango's or the game's is in it: start.py gets that on the player's computer.
# Any x86_64 Linux with python3, glslc, cmake, ninja, make, binutils. About five minutes the first time, then seconds. What it makes runs from glibc 2.27 on.
set -euo pipefail
port=$(cd "$(dirname "$0")/.." && pwd)
if [ "${1:-}" = --net-recipe ]; then
    # Hash the whole script so evolving compile commands cannot leave incomplete cache keys.
    sha256sum "$port/linux/build.sh" | cut -d' ' -f1
    exit
fi
mkdir -p "$1"; O=$(cd "$1" && pwd); version=${2:-0.0.0}; D=$O/dl d=$O/dev; mkdir -p "$D"
export ZIG_GLOBAL_CACHE_DIR=$O/zc ZIG_LOCAL_CACHE_DIR=$O/zc
get() { if ! echo "$2  $D/$1" | sha256sum -c --quiet > /dev/null 2>&1; then rm -f "$D/$1" "$D/$1.part"; curl -fsSL --retry 3 -o "$D/$1.part" "$3"; echo "$2  $D/$1.part" | sha256sum -c --quiet; mv "$D/$1.part" "$D/$1"; fi; }
pypi() { if ! echo "$2  $D/$1" | sha256sum -c --quiet > /dev/null 2>&1; then rm -f "$D/$1"; rm -rf "$D/$1.part"; mkdir "$D/$1.part"; python3 -m pip download -q --no-deps --only-binary :all: --python-version 3.13 --platform manylinux_2_28_x86_64 --platform manylinux2014_x86_64 --platform manylinux2010_x86_64 -d "$D/$1.part" "$3"; echo "$2  $D/$1.part/$1" | sha256sum -c --quiet; mv "$D/$1.part/$1" "$D/$1"; rmdir "$D/$1.part"; fi; }
zig=ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl; pypi $zig ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54 ziglang==0.17.1
cap=capstone-5.0.9-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl; pypi $cap 273fd8d747d2e35c88f91450be51a603ecfaafb00d96d9f315dcb8689c86193e capstone==5.0.9
sdl=pysdl2_dll-2.32.10-py2.py3-none-manylinux_2_28_x86_64.whl; pypi $sdl 1e6139e3ce832d95d8376b77f4c9288bef34d6b131f844f2a5fcc8873ce8e6da pysdl2-dll==2.32.10
get python.tar.gz ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7 https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.13.18%2B20261215-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz
get dotnet.tar.gz 44eba45968ab7c657bb4eed34de8833c0e682703ab86d0748bb837f0e349f123 https://builds.dotnet.microsoft.com/dotnet/Runtime/10.0.16/dotnet-runtime-10.0.16-linux-x64.tar.gz
get SDL2.tar.gz 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165 https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
get vulkan-headers.tar.gz 437925ada160d86ed763d29dcb9318c1bb0d024d7deaf77bc7c170b8eb6b6f10 https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.309.tar.gz
get openssl.tar.gz 809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03 https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz
get curl.tar.xz fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174 https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.xz
get ffmpeg.tar.xz 733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1 https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz
get runtime 2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64

rm -rf "$d"; mkdir -p "$d"/{bin,inc,lib,link,spv,launcher,python,dotnet,src/port/{x86/host,x86/launcher,android/native,linux/tools,third_party,wasm/host_linux}}
# ---- the compiler: Zig's, which is one file and brings the headers of every glibc; without what it needs for other systems
unzip -qo "$D/$zig" 'ziglang/*' -d "$d"; mv "$d/ziglang" "$d/zig"; chmod +x "$d/zig/zig"
(cd "$d/zig"; rm -rf ./*.py lib/docs lib/build-web lib/lldb lib/init lib/libtsan lib/fuzzer.zig; cd lib/libc; rm -rf mingw musl wasi freebsd netbsd openbsd dragonfly haiku
 cd include; ls | grep -vE '^(x86-linux-gnu|x86_64-linux-gnu|generic-glibc|x86-linux-any|any-linux-any|any-darwin-any)$' | xargs rm -rf)
mkdir -p "$O/tool"; for t in cc ar ranlib; do a=$t; [ $t != cc ] || a="cc -target x86_64-linux-gnu.2.27"; printf '#!/bin/sh\nexec "%s" %s "$@"\n' "$d/zig/zig" "$a" > "$O/tool/$t"; chmod +x "$O/tool/$t"; done
cc=$O/tool/cc
# ---- OpenSSL and curl for the game, ffmpeg for the videos of mods in the launcher, all static
n=$O/net/out; mkdir -p "$O/net"
recipe=$("$port/linux/build.sh" --net-recipe)
net_valid() {
    [ -f "$n/.recipe" ] || return 1
    [ "$(cat "$n/.recipe")" = "$recipe" ] || return 1
    for x in lib/lib{curl,ssl,crypto,avformat,avcodec,swresample,avutil}.a include/{curl/curl.h,openssl/ssl.h,libavformat/avformat.h,libavcodec/avcodec.h,libswresample/swresample.h,libavutil/avutil.h}; do
        [ -s "$n/$x" ] || return 1
    done
}
if ! net_valid; then rm -rf "$n"; fi; mkdir -p "$n"
unpack() { rm -rf "$O/net/$2"; mkdir "$O/net/$2"; tar xf "$D/$1" -C "$O/net/$2" --strip-components=1; }
if [ ! -e "$n/lib/libssl.a" ]; then unpack openssl.tar.gz o; (cd "$O/net/o"; ./Configure linux-x86_64 CC="$cc" AR="$O/tool/ar" RANLIB="$O/tool/ranlib" no-shared no-tests no-apps no-docs no-engine no-legacy no-ssl3 no-dtls no-comp --prefix="$n" --libdir=lib; nice make -j"${J:-6}" build_libs; make install_dev) > "$O/net/o.log" 2>&1; fi
if [ ! -e "$n/lib/libcurl.a" ]; then unpack curl.tar.xz c; rm -rf "$O/net/cb"; (cd "$O/net"; export PKG_CONFIG_LIBDIR="$n/lib/pkgconfig"       # nothing of this computer's own
    cmake -S c -B cb -G Ninja -DCMAKE_C_COMPILER="$cc" -DCMAKE_AR="$O/tool/ar" -DCMAKE_RANLIB="$O/tool/ranlib" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DHTTP_ONLY=ON \
    -DCURL_USE_OPENSSL=ON -DOPENSSL_INCLUDE_DIR="$n/include" -DOPENSSL_CRYPTO_LIBRARY="$n/lib/libcrypto.a" -DOPENSSL_SSL_LIBRARY="$n/lib/libssl.a" -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF \
    -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_DISABLE_LDAP=ON -DCMAKE_INSTALL_PREFIX="$n" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_FIND_ROOT_PATH="$n" -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY; nice ninja -C cb -j"${J:-6}" install) > "$O/net/c.log" 2>&1; fi
if [ ! -e "$n/lib/libavformat.a" ]; then unpack ffmpeg.tar.xz f; (cd "$O/net/f"; ./configure --prefix="$n" --cc="$cc" --ar="$O/tool/ar" --ranlib="$O/tool/ranlib" --nm=nm --strip=strip --enable-cross-compile --target-os=linux --arch=x86_64 --enable-pic --disable-x86asm --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter --disable-swscale --disable-debug \
    --enable-protocol=file --enable-demuxer=mov,matroska,avi,asf,mp3,wav,ogg --enable-decoder=h264,hevc,vp8,vp9,mpeg4,wmv3,vc1,aac,mp3,opus,vorbis,wmav2,pcm_s16le --enable-parser=h264,hevc,vp8,vp9,mpeg4video,vc1,aac,mpegaudio,opus,vorbis; sed -i 's|define HAVE_SYSCTL 1|define HAVE_SYSCTL 0|' config.h; nice make -j"${J:-6}"; make install) > "$O/net/f.log" 2>&1; fi
printf '%s\n' "$recipe" > "$n/.recipe"
cp "$n"/lib/lib{curl,ssl,crypto}.a "$d/lib/"; cp -r "$n/include/curl" "$n/include/openssl" "$d/inc/"
unzip -qojp "$D/$sdl" 'sdl2dll/dll/libSDL2-2.0.so' > "$d/lib/libSDL2-2.0.so.0"
mkdir "$d/inc/SDL2"; tar xzf "$D/SDL2.tar.gz" -C "$d/inc/SDL2" --strip-components=2 --wildcards 'SDL2-*/include/*.h'; tar xzf "$D/vulkan-headers.tar.gz" -C "$d/inc" --strip-components=2 --wildcards 'Vulkan-Headers-*/include/vulkan' 'Vulkan-Headers-*/include/vk_video'
cp "$d/inc/SDL2/SDL_config.h.generic" "$d/inc/SDL2/SDL_config.h" 2> /dev/null || true
# the player's own libvulkan.so.1 is what runs; to link with it, its names are enough: not in lib, or it would be taken for the real one
sed -n 's/.*X(\(vk[A-Za-z0-9]*\)).*/&/p' "$port/android/native/driver.h" | grep -o 'X(vk[A-Za-z0-9]*)' | grep -v Android | sed 's/X(\(.*\))/void \1(void) {}/' | sort -u > "$O/vk.c"
"$cc" -shared -s -fPIC -Wl,-soname,libvulkan.so.1 -o "$d/link/libvulkan.so.1" "$O/vk.c"
# ---- what runs it
tar xzf "$D/python.tar.gz" -C "$d/python" --strip-components=1; (cd "$d/python"; rm -rf include share lib/pkgconfig lib/python3.13/{test,idlelib,ensurepip,lib2to3,turtledemo,pydoc_data,site-packages/pip*} bin/{pip*,idle*,pydoc*,2to3*}; ls lib | grep -E '^(itcl|thread|tdbc)' | sed 's|^|lib/|' | xargs -r rm -rf)
unzip -qo "$D/$cap" 'capstone/*' -d "$d/python/lib/python3.13/site-packages"; tar xzf "$D/dotnet.tar.gz" -C "$d/dotnet"
cp "$port/x86/launcher/icon.svg" "$d/"; cp "$port"/x86/launcher/hook.{dll,runtimeconfig.json} "$d/launcher/"
"$cc" -shared -s -fPIC -O2 "$port/x86/launcher/winlibs.c" -I"$d/inc/SDL2" "$d/lib/libSDL2-2.0.so.0" -o "$d/launcher/crypt32.dll"; for x in winmm kernel32 xinput1_4; do cp "$d/launcher/crypt32.dll" "$d/launcher/$x.dll"; done
"$cc" -shared -s -fPIC -O2 "$port/x86/launcher/video.c" -I"$n/include" "$n"/lib/lib{avformat,avcodec,swresample,avutil}.a -Wl,-Bsymbolic -lm -lpthread -o "$d/launcher/mfplat.dll"; for x in mfreadwrite ole32; do cp "$d/launcher/mfplat.dll" "$d/launcher/$x.dll"; done
printf '#!/bin/sh\nexec "$SM64DS_DEV/python/bin/python3" "$SM64DS_DEV/src/port/linux/tools/mod.py" "$@"\n' > "$d/bin/mod"; for x in shortcuts saves; do printf '#!/bin/sh\nexec "$SM64DS_DEV/python/bin/python3" "$SM64DS_DEV/src/port/linux/start.py" %s\n' $x > "$d/bin/$x"; done; chmod +x "$d"/bin/*
# ---- ours
cp "$port"/x86/*.{c,h,py,txt} "$d/src/port/x86/"; rm -f "$d/src/port/x86/testlib.c"; cp -r "$port/x86/host/." "$d/src/port/x86/host/"; cp "$port"/x86/launcher/unpack.py "$d/src/port/x86/launcher/"; cp "$port"/android/native/*.{c,h} "$d/src/port/android/native/"; (cd "$d/src/port/android/native"; rm -f app.c play.c dn.c link.h video.c sound.c)
cp -r "$port/third_party/stb" "$d/src/port/third_party/"; cp "$port/wasm/host_linux/vk.h" "$d/src/port/wasm/host_linux/"; cp "$port"/linux/*.{c,h,py} "$d/src/port/linux/"; cp "$port"/linux/tools/cc.py "$port"/android/tools/{fetch,translate,mod}.py "$d/src/port/linux/tools/"
for x in gx.vert gx.frag full.vert compose.frag; do glslc --target-env=vulkan1.1 -O -mfmt=c -o "$d/spv/$x.inc" "$port/android/native/$x"; done; glslc --target-env=vulkan1.1 -O -DZ -mfmt=c -o "$d/spv/gx_z.frag.inc" "$port/android/native/gx.frag"
# ---- for an iPhone (start.py, iphone): our app, which only a Mac can build (.github/workflows/ios-app.yml), when it is in dl/, and what makes the game for it
if [ -e "$D/SM64DS-iphone.ipa" ]; then
    mkdir -p "$d/ios" "$d/src/port/ios/tools"; cp "$D/SM64DS-iphone.ipa" "$d/ios/"; cp "$port"/ios/tools/{cc,ipa}.py "$port/android/tools/translate.py" "$d/src/port/ios/tools/"; cp -r "$port/android/native/sdl" "$d/src/port/ios/"
    ln -s ../spv "$d/ios/spv"; "$d/python/bin/python3" -B "$d/src/port/ios/tools/cc.py"                          # ios/ is translate.py's DEV; this makes ios/cpu.h
fi
"$d/python/bin/python3" -m compileall -q "$d/python/lib/python3.13" "$d/src/port" > /dev/null || true
"$port/x86/build-ids.sh" linux "$d"
id() { LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-16; }
(cd "$d"; { find launcher -type f; echo src/port/x86/launcher/unpack.py; } | id > id)
[ ! -d "$d/ios" ] || (cd "$d"; { echo zig/zig; find python/lib/python3.13/site-packages/capstone -type f ! -name '*.pyc' ! -path '*/__pycache__/*'; printf 'src/port/%s\n' x86/{x86c.py,hooks.txt,cpu.h} ios/tools/cc.py; } | id > ios/base.id; cp game.id ios/)
# ---- the licences of all that is not ours
part() { printf '\n\n================================================================\n%s\n================================================================\n\n' "$1"; shift; [ $# = 0 ] || cat "$@"; }
of() { tar xOf "$D/$1" --wildcards "$2"; }
{ echo "What this AppImage brings along, unchanged. ffmpeg is under the LGPL 2.1 or later: it is a library file of its own (dev/launcher/mfplat.dll, with port/x86/launcher/video.c) that may be replaced; port/linux/build.sh in our source names its source and builds it."
  part "Zig 0.17.1, with clang and lld of LLVM" "$d/zig/LICENSE"; part "Python 3.13" "$d"/python/lib/python3.13/LICENSE.txt; part ".NET 10" "$d/dotnet/LICENSE.txt" "$d/dotnet/ThirdPartyNotices.txt"
  part "SDL 2.32.10"; of SDL2.tar.gz 'SDL2-*/LICENSE.txt'; part "OpenSSL 3.5.10"; of openssl.tar.gz '*/LICENSE.txt'; part "curl 8.24.0"; of curl.tar.xz '*/COPYING'; part "ffmpeg 7.1.1"; of ffmpeg.tar.xz '*/COPYING.LGPLv2.1'
  part "Vulkan headers"; of vulkan-headers.tar.gz '*/LICENSE.md'; part "capstone 5.0.9"; unzip -p "$D/$cap" '*LICENSE*'; part "stb_image" ; tail -n 40 "$port"/third_party/stb/stb_image.h 2> /dev/null || true
  part "The AppImage runtime: https://github.com/AppImage/type2-runtime (MIT, with libfuse under the LGPL 2.1, squashfuse, zstd and zlib)"; } > "$O/LICENSES.txt"
echo "$version" > "$d/version"; du -sh "$d"/* | sort -h | tail -8
[ -n "${NOPACK:-}" ] || "$port/linux/pack.sh" "$O" "$version"
