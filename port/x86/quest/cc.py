"""port/x86/quest/cc.py: the compiler as it stands in the app's tools (quest/dev.sh), for translate.py and mod.py"""
import os, subprocess, sys
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, w = src + "/x86", src + "/wasm"
jobs = int(os.environ.get("J", 6))
clang = [dev + "/usr/bin/clang", "--target=aarch64-linux-android29", "-nostdinc", "-isystem", dev + "/usr/lib/clang/include", "-isystem", dev + "/inc/aarch64-linux-android", "-isystem", dev + "/inc"]
GAME = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                          # as build-lib.sh and mod.sh


def run(cmd, timeout=None):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
    if r.returncode: sys.exit("%s: failed (%d)\n%s" % (" ".join(cmd[-3:]), r.returncode, r.stdout[-3000:]))


def link(objs, out, more=(), timeout=None):
    run(clang + ["-shared", "-nostdlib", "-fuse-ld=lld", "-Wl,-z,max-page-size=16384", "-Wl,-Bsymbolic", lib + "crtbegin_so.o"] + list(objs) + list(more) +
        [lib + "libclang_rt.builtins-aarch64-android.a", "-L" + lib, "-lm", "-ldl", "-lc", lib + "crtend_so.o", "-o", out], timeout=timeout)


# The shared Android builder keeps the translated objects in base.o.
native = x86 + "/quest"
BASE = GAME + ["-fsemantic-interposition", "-fpatchable-function-entry=4"]
FLAGS = ["-DHOST_FRAME", "-include", native + "/sound.h"] + ["-I" + p for p in (
    w + "/host_common", w + "/host_linux", w + "/host_frame", dev + "/src/openxr")]
FILES = (["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods host vr_game quest/sound quest/clip".split()] +
         ["%s/host_frame/%s.c" % (w, n) for n in "vr vr_view moves gx_vk xr keys".split()] +
         [w + "/host_linux/port_sdl.c", w + "/host_common/testaid.c"])


def room():
    with open("/proc/meminfo") as f: return next(int(l.split()[1]) >> 10 for l in f if l.startswith("MemAvailable"))


def finish(d, objs):
    link([d + "/base.o"] + objs, d + "/game.so.new", ["-Wl,-z,defs", "-Wl,-soname,game.so"] +
         [lib + n for n in "libSDL2.a libcurl.a libssl.a libcrypto.a libc++_static.a libc++abi.a libunwind.a".split()] +
         "-L{} -lvulkan -landroid -llog -lOpenSLES -laaudio -lz -lGLESv1_CM -lGLESv2".format(lib).split())
    os.replace(d + "/game.so.new", d + "/game.so")
