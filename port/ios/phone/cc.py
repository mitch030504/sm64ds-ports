"""port/ios/phone/cc.py: the compiler on the iPhone itself, for android/tools/translate.py, which stands beside this file in the app. No program may start another one there: Clang and its linker are functions in the app
(ios/make/tools.cpp), and the translator (x86c.py) runs in interpreters side by side in this process: this folder and x86 must be in PYTHONPATH for them. MAKER: where that library is; MAKER_CLANG: the folder with clang's own headers. J: how many at a time."""
import ctypes, os, pickle, re, shutil, sys, threading
threading.stack_size(16 << 20)                                             # iOS gives a thread half a megabyte
dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
src, lib = dev + "/src/port", dev + "/lib/"
x86, native = src + "/x86", src + "/android/native"
maker = ctypes.CDLL(os.environ["MAKER"])
work = os.environ.get("MAKER_WORK") or dev                                 # the app itself cannot be written to
SIM = os.environ.get("IOS") == "simulator"
jobs = int(os.environ.get("J") or 3)                                       # three together take 1 GB at most; iOS ends an app that takes too much
moves = 'extern u8 *const x86_at_const __asm__("x86_at");\n#define X86_MOVES "x86_at"\n#define X86_AT ((u64)(uintptr_t)x86_at_const)'      # iOS chooses the memory's place
with open(x86 + "/cpu.h") as f: head, n = re.subn(r"(?m)^#define X86_AT .*$", lambda m: moves, f.read())
if n != 1: sys.exit("cpu.h: X86_AT is not there")
os.makedirs(work, exist_ok=True); own = work + "/cpu.h"
if not os.path.exists(own) or open(own).read() != head:
    with open(own, "w") as f: f.write(head)
clang = ["clang", "-target", "arm64-apple-ios15.0" + ("-simulator" if SIM else ""), "-mcpu=apple-a9", "-resource-dir", os.environ["MAKER_CLANG"], "-isystem", dev + "/libc",
         "-g0", "-fomit-frame-pointer", "-fno-stack-protector", "-include", own]
LD = ["base"]
room = lambda: 1 << 20                                                    # setup.m has looked at the memory, for J
BASE = "-fPIC -std=gnu11 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -O2 -w".split()                       # as tools/cc.py
FLAGS = ["-Wno-everything", "-I" + dev + "/inc", "-I" + src + "/ios/sdl"]
FILES = ["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods draw_game".split()] + ["%s/%s.c" % (native, n) for n in "host clip picture gx_vk driver moves second testaid".split()]


def call(f, args):
    a = [os.fsencode(x) for x in args]; said = ctypes.create_string_buffer(4000)
    if f(len(a), (ctypes.c_char_p * len(a))(*a), said, len(said)): sys.exit("%s: failed\n%s" % (" ".join(args[-3:]), said.value.decode(errors="replace")))


def begin(where, state):                                                    # in each interpreter: what x86c.main() has made ready
    sys.path[:0] = where; sys.dont_write_bytecode = True
    import capstone, x86c
    x86c.IMG, x86c.STARTS = pickle.loads(state)
    x86c.MD = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); x86c.MD.detail = True


def one(part):
    import x86c
    return x86c.work(part)


def spread(parts, n):                                                       # in place of x86c.spread(), which starts processes
    import x86c
    from concurrent.futures import InterpreterPoolExecutor
    with InterpreterPoolExecutor(n, initializer=begin, initargs=(sys.path, pickle.dumps((x86c.IMG, x86c.STARTS)))) as pool:
        for k, r in enumerate(pool.map(one, parts), 1): print("translated %d of %d" % (k, len(parts)), flush=True); yield r


def run(cmd):
    if cmd[0] == "clang": call(maker.tool_clang, cmd)
    elif cmd[0] == "base":                                                  # base -r -o base.o OBJECTS: a folder beside it, for when only our own files are new
        d = os.path.dirname(cmd[3]) + "/base"; shutil.rmtree(d, ignore_errors=True); os.mkdir(d)
        for o in cmd[4:]: os.replace(o, d + "/" + os.path.basename(o))
        open(cmd[3], "w").close()
    else:                                                                   # python x86c.py ...
        sys.path.insert(0, x86); import x86c
        x86c.spread, was, sys.argv = spread, sys.argv, cmd[1:]
        try: x86c.main()
        finally: sys.argv = was


def link(objs, out, more=()): sys.exit("no mods that are programs on an iPhone")


def open_probe(path):
    if hasattr(sys, "open_probe"): return ctypes.CDLL(path, handle=sys.open_probe(path))
    return ctypes.CDLL(path)


def finish(d, objs): library(d, "game.dylib", objs + sorted(d + "/base/" + o for o in os.listdir(d + "/base")))


def library(d, name, objs):
    new, system = d + "/" + name + ".new", d + "/libSystem.tbd"             # iOS loads no library that does not name this one; its functions are found when the game starts
    with open(system, "w") as f: f.write("--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-ios, arm64-ios-simulator ]\ninstall-name: /usr/lib/libSystem.B.dylib\n...\n")
    # -adhoc_codesign: signed by nobody, which a jailbroken device takes as it is; elsewhere setup.m signs it with the player's certificate
    call(maker.tool_link, ["ld64.lld", "-arch", "arm64", "-platform_version", "ios-simulator" if SIM else "ios", "15.0", "26.0", "-dylib", "-adhoc_codesign", "-undefined", "dynamic_lookup", "-install_name", "@rpath/" + name, "-o", new, system] + objs)
    os.replace(new, d + "/" + name)
