#!/bin/bash
# port/x86/ci/check.sh DIR [android DEV | quest DEV | linux DEV]: does all our C still compile, and link, without anything of the game? A stand-in takes the translated game's place: every function of hooks.txt, empty, at a made-up address.
# Without more: the headset's, phone's and desktop's PC builds (needs what ../build-lib.sh names). android, quest: the files that are built on the device, with the NDK's compiler ($NDK) and the headers in DEV, the dev folder of build/all.sh. linux: with the compiler in the AppImage, DEV is its dev folder.
set -euo pipefail
x86=$(cd "$(dirname "$0")/.." && pwd); port=${x86%/*}; mkdir -p "$1"; cd "$1"; g=$PWD/game; mkdir -p "$g"
python3 -I - "$x86/hooks.txt" "$g" <<'P'
import sys
rows = [l.split() for l in open(sys.argv[1]) if l.strip() and l[0] != "#"]; g = sys.argv[2]
hooks = [(0x10001000 + 16 * k, r[1]) for k, r in enumerate(r for r in rows if r[0] == "hook")]
data = [(0x10800000 + 64 * k, r[1]) for k, r in enumerate(r for r in rows if r[0] == "data")]
assert len(hooks) > 50 and len(data) > 30, "hooks.txt reads differently now"
funcs = "".join("void f_%x(Cpu *c); void o_%x(Cpu *c);\n" % (a, a) for a, _ in hooks)
open(g + "/funcs.h", "w").write(funcs)
open(g + "/hooks.h", "w").write("".join("#define HOOK_%s f_%x\n#define ORIG_%s o_%x\n" % (n, a, n, a) for a, n in hooks) + funcs + "".join("#define AT_%s 0x%xu\n" % (n, a) for a, n in data))
open(g + "/x000.c", "w").write('#include "cpu.h"\n#include "funcs.h"\n' + "".join("void o_%x(Cpu *c) { (void)c; }\n__attribute__((weak)) void f_%x(Cpu *c) { o_%x(c); }\n" % (a, a, a) for a, _ in hooks))
open(g + "/table.c", "w").write('#include "cpu.h"\n#include "funcs.h"\nconst Entry x86_table[] = {\n' + "".join("{0x%xu, f_%x},\n" % (a, a) for a, _ in hooks) + "};\nconst u32 x86_count = sizeof x86_table / sizeof *x86_table;\n"
    "const u32 x86_entry = 0x10001000u, x86_base = 0x10000000u, x86_size = 0x1000000u;\nconst u32 x86_text[2] = {0x10001000u, 0x10800000u};\nconst u32 x86_patched[] = {0};\n")
P
if [ -z "${2:-}" ]; then
    if python3 -c "import capstone" 2> /dev/null; then python3 "$x86/ci/carry_test.py"; fi
    for p in headset phone linux; do
        rm -rf $p; cp -r game $p; P=$p OPENXR_INCLUDE="$x86/third_party/openxr" "$x86/build-lib.sh" $p -O1 | tee $p.log
        [ -x $p/walk_window ] || { echo "$p: does not build"; exit 1; }
        [ $p != headset ] || [ -x $p/screen ] || { echo "the launcher's screen in the headset does not build"; exit 1; }
    done
    # A port-only update links the existing game objects even with newer headers.
    touch headset/funcs.h
    OPENXR_INCLUDE="$x86/third_party/openxr" REUSE_GAME=1 "$x86/build-lib.sh" headset -O1 walk_window > reuse.log
    ! grep -q '^build obj/x000.o:' headset/build.ninja || exit 1
    test -x headset/walk_window
    echo "headset, phone and desktop: compiled and linked"; exit
fi
d=$(cd "$3" && pwd); cc="${NDK:-}/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang -std=gnu11 -O2 -Wall -Wno-unused-parameter -Wno-format-truncation -Werror=implicit-function-declaration -fPIC -D_GNU_SOURCE -DCURL_STATICLIB -I$g -I$x86 -I$x86/host -I$d/spv -I$port/third_party/stb"
case $2 in                                                   # as android/tools/translate.py and the platform cc.py
android) n=$port/android/native; f=$(printf "$x86/%s.c " cpu win win_file win_net win_ui mods draw_game; printf "$n/%s.c " host picture gx_vk driver moves second sound clip testaid); cc="$cc -I$n -I$n/sdl";;
quest) w=$port/wasm; f=$(printf "$x86/%s.c " cpu win win_file win_net win_ui mods host vr_game quest/sound quest/clip; printf "$w/host_frame/%s.c " vr vr_view moves gx_vk xr keys; echo "$w/host_linux/port_sdl.c $w/host_common/testaid.c"); cc="$cc -DHOST_FRAME -include $x86/quest/sound.h -I$w/host_common -I$w/host_linux -I$w/host_frame -I$d/src/openxr";;
linux) n=$port/android/native; export ZIG_GLOBAL_CACHE_DIR=$PWD/zc ZIG_LOCAL_CACHE_DIR=$PWD/zc; cc="$cc -I$n"        # its own list of files and flags
    { read -r c; read -r f; } < <("$d/python/bin/python3" -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import cc; print(*cc.clang, *cc.FLAGS); print(*cc.FILES)' "$d/src/port/linux/tools"); cc="$c ${cc#* }";;
*) echo "$2?"; exit 2;; esac
for i in $f; do $cc -I"$d/inc" -I"$d/inc/SDL2" -c "$i" -o "$PWD/check.o" || { echo "${i#"$port"/}: does not compile"; exit 1; }; done; echo "$2: $(wc -w <<< "$f") files compile"
