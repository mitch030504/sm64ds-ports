"""port/ios/tools/cc.py: the compiler for an iPhone's game as it runs on a computer (Zig), for android/tools/translate.py, which stands beside this file there. Out comes game.dylib: the translated game and our plain C.
What only Apple's phone has (Vulkan as MoltenVK, sound, curl) is in the app, port/ios/main.m; the library finds it there when it is loaded."""
import os, re, subprocess, sys
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, native = src + "/x86", src + "/android/native"
MIN = "16.0"
SIM = os.environ.get("IOS") == "simulator"                                 # Apple's, for our tests
TARGET = "aarch64-ios." + MIN + ("-simulator" if SIM else "")


def room():
    try:
        with open("/proc/meminfo") as f: return next(int(l.split()[1]) >> 10 for l in f if l.startswith("MemAvailable"))
    except OSError: return 700 * 4                                         # shortcut: four at a time on a computer that is not Linux


jobs = int(os.environ.get("J") or max(1, min(os.cpu_count() or 1, room() // 700)))
zig = dev + "/zig/zig"
os.makedirs(dev + "/ios", exist_ok=True)
moves = 'extern u8 *const x86_at_const __asm__("x86_at");\n#define X86_MOVES "x86_at"\n#define X86_AT ((u64)(uintptr_t)x86_at_const)'      # iOS chooses the memory's place
with open(x86 + "/cpu.h") as f: head, n = re.subn(r"(?m)^#define X86_AT .*$", lambda m: moves, f.read())
if n != 1: sys.exit("cpu.h: X86_AT is not there")
with open(dev + "/ios/cpu.h", "w") as f: f.write(head)
clang = [zig, "cc", "-target", TARGET, "-isystem", dev + "/zig/lib/libc/include/any-darwin-any", "-g0", "-fomit-frame-pointer", "-fno-stack-protector", "-include", dev + "/ios/cpu.h"]      # Zig's C headers are macOS's: the same for this
LD = [zig, "ar", "--format=darwin", "rcS"]                                 # there is no `ld -r` for Apple's files: base.o is an archive
GAME = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                          # as build-lib.sh
BASE = GAME                                                                # no mod changes a function there
FLAGS = ["-Wno-everything", "-I" + dev + "/inc"]
FILES = ["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods draw_game".split()] + ["%s/%s.c" % (native, n) for n in "host clip picture gx_vk driver moves second testaid".split()]


def run(cmd):
    if cmd[:len(LD)] == LD: cmd = LD + cmd[len(LD) + 2:]                   # translate.py: -r -o base.o ...
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode: sys.exit("%s: failed (%d)\n%s" % (" ".join(cmd[-3:]), r.returncode, r.stdout[-3000:]))


def link(objs, out, more=()): sys.exit("no mods that are programs on an iPhone")


def finish(d, objs):                                                       # shortcut: LLVM's linker has to be on the computer. Zig 0.17.1's own crashes for iOS; look again before this goes to players
    os.makedirs(d + "/none", exist_ok=True)                                # without it the linker looks for Apple's files
    run([os.environ.get("LLD") or "ld64.lld", "-arch", "arm64", "-platform_version", "ios-simulator" if SIM else "ios", MIN, "18.0", "-syslibroot", d + "/none", "-dylib", "-adhoc_codesign", "-undefined", "dynamic_lookup",
         "-install_name", "@rpath/game.dylib", "-o", d + "/game.dylib.new"] + objs + ["-force_load", d + "/base.o", src + "/ios/libSystem.tbd"])
    os.rmdir(d + "/none"); os.replace(d + "/game.dylib.new", d + "/game.dylib")
