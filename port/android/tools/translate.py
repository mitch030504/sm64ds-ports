"""port/android/tools/translate.py DEV KIT OUT: on Android: the game for the walk_window.exe in the folder KIT, translated and built in OUT.part; OUT appears when all of it worked.
DEV is what build/dev.sh packed: usr (clang, lld, Python, capstone), inc, lib, src, spv. DEV/base.id says what the translation is made with: another one, or another walk_window.exe, and the game is made anew.
SM64DS_WORK: a folder on an SD card or USB drive for OUT.part; what is finished is copied from there, because Android runs nothing from such a drive.
DEV/game.id is for our own files: when only those are new, they are built and linked with OUT/base.o, the translated game, in seconds. Goes on where it was stopped. A line "at N of M" for each file done."""
import os, sys, threading, time

dev, kit, out = (os.path.abspath(p) for p in sys.argv[1:4])
work = os.environ.get("SM64DS_WORK")
part, fresh, previous = (work + "/game" if work else out) + ".part", out + ".new", out + ".previous"
if not os.path.exists(out) and os.path.isdir(previous): os.replace(previous, out)


def made(d):
    try: return open(d + "/made").read()
    except OSError: return None


def metadata(path):
    s = os.stat(kit + "/" + path)
    return "%d %d %d" % (s.st_size, s.st_mtime_ns, s.st_ctime_ns)


def digest():
    import hashlib
    result = []
    for name in ("walk_window.exe", "walk_window.symtab"):
        with open(kit + "/" + name, "rb") as f: result.append(hashlib.file_digest(f, "sha256").hexdigest())
    return " ".join(result)


key = open(dev + "/base.id").read().strip()
exe = metadata("walk_window.exe")
base = " ".join((key, exe, metadata("walk_window.symtab")))
native_id = open(dev + "/game.id").read().strip()
stamp = base + "\n" + native_id
repeat = os.path.isfile(out + "/benchmark-both")
old, _, old_native = (made(out) or "").partition("\n")
complete = all(os.path.isfile(out + "/" + name) for name in ("image.bin", "hooks.h", "funcs.h"))
installed = complete and any(os.path.isfile(out + "/" + name) for name in ("game.so", "game.dylib", "walk_window"))
# A full translation publishes its own empty cache. On a compatible relink,
# retire incompatible DLLs before publishing the new builder or game stamp.
try:
    with open(dev + "/mod.id") as f: mod_id = f.read()
except FileNotFoundError: mod_id = None  # iOS has no executable mods


def mods(d):
    if mod_id is None: return
    try:
        with open(d + "/mod.id") as f:
            if f.read() == mod_id: return
    except FileNotFoundError: pass
    import shutil
    for cache in (d + "/mods", d + "/live"):
        if os.path.isdir(cache): shutil.rmtree(cache)
    with open(d + "/mod.new", "w") as f: f.write(mod_id)
    os.replace(d + "/mod.new", d + "/mod.id")


if not repeat and installed and old == base and old_native == native_id:
    mods(out)
    sys.exit()
import shutil                                                             # not above: this runs at every start, nearly always with nothing to do
import cc                                                                 # beside this file: the phone's, or linux/tools/cc.py, which has FLAGS, FILES, LD and finish()
from cc import BASE, clang, jobs, lib, link, native, room, run, src, x86

sys.path.insert(0, x86)
from tune import compile_all, tune

OURS = ["-std=gnu11", "-O2", "-g1", "-w", "-fPIC", "-D_GNU_SOURCE", "-DCURL_STATICLIB"] + ["-I" + d for d in (
    x86, x86 + "/host", dev + "/spv", native, native + "/sdl", src + "/third_party/stb")] + getattr(cc, "FLAGS", [])


# x86c.py when its drive is pulled out: its helpers must end with it, or it waits for them forever. Not in x86c.py: a change there has every player's game made anew.
ENDS = "import runpy, sys; from multiprocessing.context import ForkProcess; ForkProcess.daemon = True; del sys.argv[0]; runpy.run_path(sys.argv[0], run_name='__main__')"
at_work, door = set(), threading.Lock()


def build(job):
    path, flags, into = job
    o = into + "/obj/" + os.path.basename(path)[:-2] + ".o"
    if not os.path.exists(o) or os.path.getmtime(o) < os.path.getmtime(path):
        with door:                                                         # other apps want memory too: a compiler less rather than all of them ended by Android
            while at_work and room() < 600: time.sleep(0.5)
            at_work.add(o)
        try: run(clang + flags + ["-c", path, "-o", o + ".new"])
        finally: at_work.discard(o)
        os.replace(o + ".new", o)
    return o


def ours(d):
    flags = OURS + ["-I" + d]
    return [(p, flags, d) for p in getattr(cc, "FILES", None) or ["%s/%s.c" % (x86, n) for n in "cpu win win_file win_net win_ui mods draw_game".split()] + ["%s/%s.c" % (native, n) for n in "host picture gx_vk driver moves second sound clip testaid".split()]]


def finish(d, objs):
    if hasattr(cc, "finish"): cc.finish(d, objs); shutil.rmtree(d + "/obj"); return
    link([d + "/base.o"] + objs, d + "/game.so.new", ["-Wl,-z,defs", "-Wl,-soname,game.so"] + [lib + n for n in "libcurl.a libssl.a libcrypto.a libc++_static.a libc++abi.a libunwind.a".split()] +
         "-L{} -lvulkan -landroid -llog -laaudio -lz".format(lib).split())
    os.replace(d + "/game.so.new", d + "/game.so")
    shutil.rmtree(d + "/obj")


def write(d, what):
    if d == out or d == part: mods(d)
    with open(d + "/made.new", "w") as f: f.write(what)
    os.replace(d + "/made.new", d + "/made")


# Exact published 0.7.0 pairs (Android ARM64, Linux, iPhone). Same compiler,
# translator, flags and headers. The old key also counted the benchmark code.
legacy = {"ed4ea9002403e619": "f9d66a74c5d7041d", "e722b5118f69f2f5": "661223b1386c9540",
          "cdbb0fdf2c608e77": "0a031b449cb9d57e"}
content = digest()
try:
    with open(out + "/inputs") as f: same = old.startswith(key + " ") and f.read() == content
except FileNotFoundError:
    same = key in legacy and old == legacy[key] + " " + exe.rsplit(" ", 1)[0]
if not repeat and same and installed and old_native == native_id:
    write(out, stamp)  # same files copied back with new timestamps
    sys.exit()
reusable = complete and os.path.isfile(out + "/base.o")
if hasattr(cc, "maker"): reusable = reusable and os.path.isfile(out + "/base/table.o")
if not repeat and reusable and same:
    if made(out + "/obj") != stamp + "\n" + content:
        shutil.rmtree(out + "/obj", ignore_errors=True); os.mkdir(out + "/obj")
        write(out + "/obj", stamp + "\n" + content)
    _, jobs = tune(cc, out, base, BASE, trial=False)
    finish(out, compile_all(ours(out), build, jobs))
    with open(out + "/inputs", "w") as f: f.write(content)
    write(out, stamp)
else:
    shutil.rmtree(fresh, ignore_errors=True)
    if work:
        shutil.rmtree(out + ".part", ignore_errors=True)
        os.mkdir(fresh); cc.tmp = fresh                                     # tune.py loads what it makes
    try:
        with open(part + "/inputs") as f: ready = made(part) == stamp and f.read() == content
    except OSError: ready = False
    if not ready:                                                          # else only the copy to the phone failed
        if os.path.isdir(part) and made(part) != stamp + "\n" + content: shutil.rmtree(part)
        os.makedirs(part + "/obj", exist_ok=True)
        write(part, stamp + "\n" + content)
        if not os.path.exists(part + "/translated"):
            run([sys.executable] + (["-c", ENDS] if work else []) + [x86 + "/x86c.py", kit, part, "-j", str(jobs)])
            open(part + "/translated", "w").close()
        if not hasattr(cc, "TARGET"):  # the desktop's cross-build cannot execute iOS code
            opt, jobs = tune(cc, part, base, BASE)
            BASE = [opt if f == "-O2" else f for f in BASE]
        game = [(part + "/" + f, BASE + ["-I" + x86, "-I" + part], part) for f in sorted(os.listdir(part)) if f.endswith(".c")]
        objs = compile_all(game + ours(part), build, jobs)
        run(getattr(cc, "LD", [dev + "/usr/bin/ld.lld"]) + ["-r", "-o", part + "/base.o"] + objs[:len(game)])
        finish(part, objs[len(game):])
        os.remove(part + "/translated")
        for j in game: os.remove(j[0])
        for f in os.listdir(part):
            if f[0] == "x" and f.endswith(".h"): os.remove(part + "/" + f)          # what the calls carry (x86c.py)
        with open(part + "/inputs", "w") as f: f.write(content)
        write(part, stamp)
    if work:
        for f in os.listdir(part): shutil.copyfile(part + "/" + f, fresh + "/" + f)
    if os.path.isdir(previous): shutil.rmtree(previous)
    if os.path.isdir(out): os.replace(out, previous)
    try: os.replace(fresh if work else part, out)
    except OSError:
        if os.path.isdir(previous): os.replace(previous, out)
        raise
    shutil.rmtree(previous, ignore_errors=True)
    if work: shutil.rmtree(part, ignore_errors=True)
print("done", flush=True)
