"""port/android/tools/cc.py: the compiler as it stands in the app's tools (build/dev.sh), for translate.py and mod.py"""
import os, subprocess, sys
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, native = src + "/x86", src + "/android/native"
arch = "x86_64" if os.uname().machine == "x86_64" else "aarch64"


def room():
    with open("/proc/meminfo") as f: return next(int(l.split()[1]) >> 10 for l in f if l.startswith("MemAvailable"))


jobs = int(os.environ.get("J") or max(1, min(len(os.sched_getaffinity(0)), 8, room() // 450)))        # a compiler takes up to 450 MB: Android ends what takes too much
clang = [dev + "/usr/bin/clang", "--target=%s-linux-android29" % arch, "-nostdinc", "-isystem", dev + "/usr/lib/clang/include", "-isystem", dev + "/inc/%s-linux-android" % arch, "-isystem", dev + "/inc"]
GAME = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                          # as build-lib.sh and mod.sh
BASE = GAME + ["-fsemantic-interposition", "-fpatchable-function-entry=4"]          # the game itself: mods replace its functions


def run(cmd, timeout=None):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
    if r.returncode: sys.exit("%s: failed (%d)\n%s" % (" ".join(cmd[-3:]), r.returncode, r.stdout[-3000:]))


def link(objs, out, more=(), timeout=None):
    run(clang + ["-shared", "-nostdlib", "--ld-path=" + dev + "/usr/bin/ld.lld", "-Wl,-z,max-page-size=16384", "-Wl,-Bsymbolic", lib + "crtbegin_so.o"] + list(objs) + list(more) +
        [lib + "libclang_rt.builtins-%s-android.a" % arch, "-L" + lib, "-lm", "-ldl", "-lc", lib + "crtend_so.o", "-o", out], timeout=timeout)
