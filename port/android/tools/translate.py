"""port/android/tools/translate.py DEV KIT OUT: on Android: the game for the walk_window.exe in the folder KIT, translated and built in OUT.part; OUT appears when all of it worked.
DEV is what build/dev.sh packed: usr (clang, lld, Python, capstone), inc, lib, src, spv. DEV/base.id says what the translation is made with: another one, or another walk_window.exe, and the game is made anew.
DEV/game.id is for our own files: when only those are new, they are built and linked with OUT/base.o, the translated game, in seconds. Goes on where it was stopped. A line "at N of M" for each file done."""
import os, sys, threading, time

dev, kit, out = (os.path.abspath(p) for p in sys.argv[1:4])
part = out + ".part"


def made(d):
    try: return open(d + "/made").read()
    except OSError: return None


exe = os.stat(kit + "/walk_window.exe")
base = "%s %d %d" % (open(dev + "/base.id").read().strip(), exe.st_size, exe.st_mtime_ns)
stamp = base + "\n" + open(dev + "/game.id").read().strip()
repeat = os.path.isfile(out + "/benchmark-both")
if not repeat and made(out) == stamp: sys.exit()
import shutil                                                             # not above: this runs at every start, nearly always with nothing to do
from concurrent.futures import ThreadPoolExecutor, as_completed
import cc                                                                 # beside this file: the phone's, or linux/tools/cc.py, which has FLAGS, FILES, LD and finish()
from cc import BASE, clang, jobs, lib, link, native, room, run, src, x86

OURS = ["-std=gnu11", "-O2", "-g1", "-w", "-fPIC", "-D_GNU_SOURCE", "-DCURL_STATICLIB"] + ["-I" + d for d in (
    x86, x86 + "/host", dev + "/spv", native, native + "/sdl", src + "/third_party/stb")] + getattr(cc, "FLAGS", [])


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


def build_all(todo):
    with ThreadPoolExecutor(jobs) as pool:
        of = {pool.submit(build, t): os.path.getsize(t[0]) for t in todo}
        t0, left, whole = time.time(), sum(of.values()), sum(of.values())
        for n, o in enumerate(as_completed(of), 1):
            left -= of[o]; t = time.time() - t0
            print("at %d of %d" % (n, len(todo)) + (", %d s left" % (t * left / (whole - left)) if t > 15 else ""), flush=True)
    return [o.result() for o in of]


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
    with open(d + "/made.new", "w") as f: f.write(what)
    os.replace(d + "/made.new", d + "/made")


if not repeat and (made(out) or "").split("\n")[0] == base:                                   # an app update that leaves the translation as it is
    shutil.rmtree(out + "/obj", ignore_errors=True); os.mkdir(out + "/obj")
    finish(out, build_all(ours(out)))
    write(out, stamp)
else:
    if made(part) != base: shutil.rmtree(part, ignore_errors=True)
    os.makedirs(part + "/obj", exist_ok=True)
    write(part, base)
    if not os.path.exists(part + "/translated"):
        run([sys.executable, x86 + "/x86c.py", kit, part, "-j", str(jobs)])
        open(part + "/translated", "w").close()
    if not hasattr(cc, "TARGET"):  # the desktop's cross-build cannot execute iOS code
        sys.path.insert(0, x86)
        from tune import tune
        opt, jobs = tune(cc, part, base, BASE)
        BASE = [opt if f == "-O2" else f for f in BASE]
    game = [(part + "/" + f, BASE + ["-I" + x86, "-I" + part], part) for f in sorted(os.listdir(part)) if f.endswith(".c")]
    objs = build_all(game + ours(part))
    run(getattr(cc, "LD", [dev + "/usr/bin/ld.lld"]) + ["-r", "-o", part + "/base.o"] + objs[:len(game)])
    finish(part, objs[len(game):])
    os.remove(part + "/translated")
    for j in game: os.remove(j[0])
    for f in os.listdir(part):
        if f[0] == "x" and f.endswith(".h"): os.remove(part + "/" + f)          # what the calls carry (x86c.py)
    write(part, stamp)
    shutil.rmtree(out, ignore_errors=True)
    os.replace(part, out)
shutil.rmtree(os.path.dirname(out) + "/mods", ignore_errors=True)          # mods that are programs: this translator makes them anew (mod.py)
print("done", flush=True)
