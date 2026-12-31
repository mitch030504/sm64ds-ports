#!/bin/bash
# port/ios/phone/pack.sh DEV: what the app needs to make the game on the iPhone, as the folder DEV: our C, the translator, the C headers, Python's own library. Not the compiler: that is libmaker.dylib (build.sh tools). Nothing of Tango's or the game's.
# On Linux: needs glslc, python3 with pip's ziglang (its headers for Apple), and the headers of Vulkan, curl and OpenSSL in the folder INC (default /usr/include and its x86_64-linux-gnu).
set -euo pipefail
port=$(cd "$(dirname "$0")/../.." && pwd); mkdir -p "$1"; cd "$1"; d=$PWD; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p src/port/{x86/host,x86/launcher,android/{native,tools},third_party,ios} inc spv python
cp "$port"/x86/*.{c,h,txt} "$port"/x86/{x86c,tune,benchmark}.py src/port/x86/; cp -r "$port/x86/host/." src/port/x86/host/; cp "$port"/android/native/*.{c,h} src/port/android/native/; (cd src/port/android/native; rm -f app.c play.c dn.c link.h video.c sound.c)
cp -r "$port/third_party/stb" src/port/third_party/; cp -r "$port/android/native/sdl" src/port/ios/; cp "$port"/android/tools/{fetch,translate}.py "$port"/ios/phone/{cc,start,launcher}.py src/port/android/tools/; cp "$port/x86/launcher/unpack.py" src/port/x86/launcher/
for x in gx.vert gx.frag full.vert compose.frag; do glslc --target-env=vulkan1.1 -O -mfmt=c -o "spv/$x.inc" "$port/android/native/$x"; done; glslc --target-env=vulkan1.1 -O -DZ -mfmt=c -o spv/gx_z.frag.inc "$port/android/native/gx.frag"
if [ -n "${INC:-}" ]; then cp -rL "$INC/." inc/; else for x in vulkan vk_video openssl; do cp -r /usr/include/$x inc/; done; cp -r /usr/include/x86_64-linux-gnu/{curl,openssl} inc/; fi
z=$(python3 -c 'import os, ziglang; print(os.path.dirname(ziglang.__file__))'); cp -r "$z/lib/libc/include/any-darwin-any" libc
get() { curl -sSfL --retry 3 -o "$t/$1" "$3"; echo "$2  $t/$1" | sha256sum -c - > /dev/null; }
get python.tar.gz 6325ff19b7ec06d0d90b882903d24000ff6935f1e8936674a100c6115cca26f2 https://github.com/beeware/Python-Apple-support/releases/download/3.14-b16/Python-3.14-iOS-support.b16.tar.gz          # the library alone; what is compiled comes in build.sh
get PYTHON b0e25a78cffb43f4d92de8b61ccfa1f1f98ecbc22330b54b5251e7b6ba010231 https://raw.githubusercontent.com/python/cpython/v3.14.11/LICENSE
get certifi.whl 7422df25243767b9877031a2248cb14d09ddac9beee846f4cef3d5c9191d488f https://files.pythonhosted.org/packages/6d/39/5eec3296860b94ac20bb8ed807725b88f6adfab3f343df592afd975f5f86/certifi-2026.11.20-py3-none-any.whl
get capstone.tar.gz 0429af292ddc604d3c9344696807e281d5e728db029f00e6a4ea9e3bff1aac9e "$(curl -sSf https://pypi.org/pypi/capstone/5.0.9/json | python3 -c 'import json, sys; print(next(u["url"] for u in json.load(sys.stdin)["urls"] if u["packagetype"] == "sdist"))')"
tar xzf "$t/python.tar.gz" -C "$t" Python.xcframework/lib; cp -r "$t/Python.xcframework/lib/python3.14/." python/; (cd python; rm -rf test idlelib ensurepip lib2to3 turtledemo tkinter pydoc_data unittest venv config-* site-packages/*)
mkdir -p python/site-packages; cp "$t/PYTHON" python/LICENSE.txt; tar xzf "$t/capstone.tar.gz" -C "$t"; cp -r "$t/capstone-5.0.9/capstone" python/site-packages/; rm -rf python/site-packages/capstone/{lib,include}; sed -i "s/if sys.platform == 'darwin':/if sys.platform in ('darwin', 'ios'):/" python/site-packages/capstone/__init__.py; unzip -qoj "$t/certifi.whl" 'certifi/cacert.pem' -d .
# reads .NET's files, for launcher.py. Both are MIT
python3 -m pip install -q --no-deps --only-binary :all: --require-hashes --target "$t/dn" -r "$port/ios/launcher/python.txt"; cp -r "$t"/dn/*.py "$t"/dn/dnfile "$t"/dn/ordlookup "$t"/dn/*.dist-info python/site-packages/
find . -name '__pycache__' -prune -exec rm -rf {} +
# base.id: what the translated game is made with; game.id: our own files in it (translate.py)
id() { LC_ALL=C sort | xargs -d '\n' sha256sum | sha256sum | cut -c1-16; }
{ printf 'src/port/%s\n' x86/{x86c.py,hooks.txt,cpu.h,tune.py,probe.c} android/tools/cc.py; } | id > base.id; find inc libc spv src -type f ! -name start.py ! -name launcher.py ! -name unpack.py | id > game.id
du -sh "$d"
