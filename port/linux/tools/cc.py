"""port/linux/tools/cc.py: the compiler as the AppImage brings it (build.sh), for android/tools/translate.py and mod.py, which stand beside this file there. The phone's is android/tools/cc.py."""
import os, subprocess, sys
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, native = src + "/x86", src + "/android/native"
GLIBC = "2.27"                                                             # what SDL's own build wants too


def room():
    with open("/proc/meminfo") as f: return next(int(l.split()[1]) >> 10 for l in f if l.startswith("MemAvailable"))


jobs = int(os.environ.get("J") or max(1, min(len(os.sched_getaffinity(0)), room() // 700)))
zig = dev + "/zig/zig"
clang = [zig, "cc", "-target", "x86_64-linux-gnu." + GLIBC, "-g0", "-fomit-frame-pointer", "-fno-stack-protector"]
LD = [zig, "ld.lld"]
GAME = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                          # as build-lib.sh and mod.sh
BASE = GAME + ["-fsemantic-interposition", "-fpatchable-function-entry=4"]          # the game itself: mods replace its functions
FLAGS = ["-DHOST_WINDOW", "-I" + dev + "/inc", "-I" + dev + "/inc/SDL2"]
FILES = ["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods draw_game".split()] + ["%s/%s.c" % (native, n) for n in "host picture gx_vk driver moves second testaid".split()] + [src + "/linux/window.c"]


def run(cmd, timeout=None):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
    if r.returncode: sys.exit("%s: failed (%d)\n%s" % (" ".join(cmd[-3:]), r.returncode, r.stdout[-3000:]))


def link(objs, out, more=(), timeout=None):                                              # mod.py: the game's functions are found in the running program, not in a library
    run(clang + ["-shared", "-Wl,-Bsymbolic", "-Wl,-z,undefs"] + list(objs) + [m for m in more if not m.endswith("/game.so")] + ["-lm", "-o", out], timeout=timeout)


def finish(d, objs):
    run(clang + ["-rdynamic", "-o", d + "/walk_window.new", d + "/base.o"] + objs + [lib + n for n in "libcurl.a libssl.a libcrypto.a libSDL2-2.0.so.0".split()] + [dev + "/link/libvulkan.so.1"] + ["-lm", "-lpthread", "-ldl"])
    os.replace(d + "/walk_window.new", d + "/walk_window")
