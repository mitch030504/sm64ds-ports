"""port/ios/tools/cc.py: the compiler for an iPhone's game as it runs on a computer (Zig), for android/tools/translate.py, which stands beside this file there. Out comes game.dylib: the translated game and our plain C.
What only Apple's phone has (Vulkan as MoltenVK, sound, curl) is in the app, port/ios/app.m; the library finds it there when it is loaded."""
import os, re, struct, subprocess, sys
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, native = src + "/x86", src + "/android/native"
MIN = "16.0"
SIM = os.environ.get("IOS") == "simulator"                                 # Apple's, for our tests
TARGET = ["-target", "aarch64-macos.13.0", "-mcpu=apple_a11"]                # Zig 0.17.1's linker crashes for iOS. A Mac's library of that year differs only in the number that platform() changes; the oldest chip iOS 16 runs on


def room():
    try:
        with open("/proc/meminfo") as f: return next(int(l.split()[1]) >> 10 for l in f if l.startswith("MemAvailable"))
    except OSError: return 700 * 4                                         # shortcut: four at a time on a computer that is not Linux


jobs = int(os.environ.get("J") or max(1, min(os.cpu_count() or 1, room() // 700)))
zig = dev + "/zig/zig"
moves = 'extern u8 *const x86_at_const __asm__("x86_at");\n#define X86_MOVES "x86_at"\n#define X86_AT ((u64)(uintptr_t)x86_at_const)'      # iOS chooses the memory's place
with open(x86 + "/cpu.h") as f: head, n = re.subn(r"(?m)^#define X86_AT .*$", lambda m: moves, f.read())
if n != 1: sys.exit("cpu.h: X86_AT is not there")
own = dev + "/ios/cpu.h"
if not os.path.exists(own) or open(own).read() != head:                    # in an AppImage it is there and nothing can be written
    os.makedirs(dev + "/ios", exist_ok=True)
    with open(own, "w") as f: f.write(head)
clang = [zig, "cc"] + TARGET + ["-g0", "-fomit-frame-pointer", "-fno-stack-protector", "-include", own]
LD = [zig, "ar", "--format=darwin", "rcs"]                                 # there is no `ld -r` for Apple's files: base.o is an archive
GAME = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                          # as build-lib.sh
BASE = GAME                                                                # no mod changes a function there
FLAGS = ["-Wno-everything", "-I" + dev + "/inc", "-I" + src + "/ios/sdl"]                      # ios/sdl: in the AppImage, android/native/sdl, which the Linux game must not find
FILES = ["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods draw_game".split()] + ["%s/%s.c" % (native, n) for n in "host clip picture gx_vk driver moves second testaid".split()]


def run(cmd):
    if cmd[:len(LD)] == LD: cmd = LD + cmd[len(LD) + 2:]                   # translate.py: -r -o base.o ...
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode: sys.exit("%s: failed (%d)\n%s" % (" ".join(cmd[-3:]), r.returncode, r.stdout[-3000:]))


def link(objs, out, more=()): sys.exit("no mods that are programs on an iPhone")


def platform(path):
    """a Mac's library becomes an iPhone's. That spoils its signature: the whole app is signed anew anyway"""
    with open(path, "rb") as f: b = bytearray(f.read())
    at, done = 32, 0
    for _ in range(struct.unpack_from("<I", b, 16)[0]):
        cmd, size = struct.unpack_from("<II", b, at)
        if cmd == 0x32: struct.pack_into("<II", b, at + 8, 7 if SIM else 2, int(MIN.split(".")[0]) << 16); done += 1          # LC_BUILD_VERSION
        at += size
    if done != 1: sys.exit("%s does not say what it is for" % path)
    with open(path, "wb") as f: f.write(b)


def finish(d, objs):
    new = d + "/game.dylib.new"
    run([zig, "cc"] + TARGET + ["-shared", "-nostdlib", "-Wl,-undefined,dynamic_lookup", "-Wl,-install_name,@rpath/game.dylib", "-o", new] + objs + ["-Wl,-force_load," + d + "/base.o"])
    platform(new); os.replace(new, d + "/game.dylib")
