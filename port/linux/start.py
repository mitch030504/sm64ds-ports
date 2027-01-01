"""port/linux/start.py: what the AppImage starts. The first time it gets Tango's release and the player's own cartridge dump and makes the game out of them; after that it is Tango's launcher, and behind its Play button the game.
start.py [LAUNCHER OPTIONS] | prepare [ROM.nds] (without a window) | play (what the launcher starts as "the game") | shortcuts (its "make shortcuts") | saves (its "back up or restore saves") | iphone [ROM.nds] (the app for an iPhone with this game in it, into Downloads).
All of it stands in ROOT, ~/.local/share/sm64ds-ports: kit/ is the game's folder as on Windows, with the saves; game/ the translated game; launcher/ Tango's launcher made ready for Linux. DEV is this AppImage's inside (build.sh)."""
import ctypes, os, queue, shutil, subprocess, sys, threading

dev = os.path.abspath(__file__).rsplit("/src/port/", 1)[0]
tools, hook = dev + "/src/port/linux/tools", dev + "/launcher/hook.dll"
root = os.environ.get("SM64DS_ROOT") or (os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")) + "/sm64ds-ports"
kit, game, launcher, cache = (root + "/" + n for n in ("kit", "game", "launcher", "cache"))
NAME = "Super Mario 64 DS"
certs = next((p for p in ("/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem") if os.path.exists(p)), None)
if certs: os.environ.setdefault("SSL_CERT_FILE", certs)


class Failed(Exception): pass


def stamp(*files): return " ".join("%d %d %d" % (s.st_size, s.st_mtime_ns, s.st_ctime_ns) for s in map(os.stat, files))
def read(p):
    try:
        with open(p) as f: return f.read()
    except OSError: return None


def lock():
    import fcntl
    f = open(root + "/.setup.lock", "a")
    try: fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        f.close(); raise Failed("Another game or setup is already running. Wait for it to finish.")
    return f


class Setup:
    def __init__(self, say):
        self.say, self.child = say, None
        self.lock = threading.Lock()
        self.closed = False

    def run(self, job, rom):
        with lock():
            try: return job(self, rom)
            finally:
                if self.child and (not self.child.stdout.closed or self.child.poll() is None):
                    self.cancel()
                    self.child.stdout.close()
                    self.child.wait()

    def start(self, command, env):
        with self.lock:
            if self.closed: raise Failed("Setup cancelled")
            self.child = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, env=env, start_new_session=True)
            return self.child

    def cancel(self):
        import signal, time
        with self.lock:
            self.closed = True
            p = self.child
            # Descendants may still hold the pipe after the leader exits.
            if p is None or (p.stdout.closed and p.poll() is not None): return
            try:
                os.killpg(p.pid, signal.SIGTERM)
                time.sleep(.2)
                os.killpg(p.pid, signal.SIGKILL)  # a compiler may outlive its parent
            except ProcessLookupError: pass

    def tool(self, what, name, *args):
        """one of the tools beside cc.py; its lines "at N of M" move the bar"""
        env = {**os.environ, "ZIG_GLOBAL_CACHE_DIR": cache + "/zig", "ZIG_LOCAL_CACHE_DIR": cache + "/zig", "PYTHONDONTWRITEBYTECODE": "1"}
        self.say(what, 0, 0)
        p = self.start(["nice", sys.executable, os.path.join(tools, name + ".py"), *args], env)
        last = []
        for l in p.stdout:
            w = l.replace(",", " ").split()                                    # translate.py may add ", N s left"
            if len(w) == 6 and w[0] == "profile": self.say("Testing compiler " + w[1], int(w[3]), int(w[5]))
            elif len(w) >= 4 and w[0] == "at" and w[2] == "of": self.say(what, int(w[1]), int(w[3]))
            else: last = (last + [l])[-40:]
        p.stdout.close()
        p.wait()
        with self.lock:
            if self.closed: raise Failed("Setup cancelled")
        if p.returncode and not (name == "fetch" and p.returncode == 3): raise Failed(what + " did not work.\n\n" + "".join(last)[-1500:])
        return p.returncode


def fit(setup):
    """Tango's launcher, made ready for Linux: as android/tools/fit.py, but with its own window, and the drawing libraries it was built with"""
    made = read(dev + "/id") + " " + stamp(kit + "/SM64DSLauncher.exe")
    previous = launcher + ".previous"
    if not os.path.exists(launcher) and os.path.isdir(previous): os.replace(previous, launcher)
    if read(launcher + "/made") == made and os.path.isfile(launcher + "/SM64DSLauncher.Ava.dll"): return
    new = launcher + ".new"; shutil.rmtree(new, ignore_errors=True)
    setup.tool("Preparing the launcher", dev + "/src/port/x86/launcher/unpack", kit + "/SM64DSLauncher.exe", new, cache)
    for f in os.listdir(dev + "/launcher"): shutil.copy(dev + "/launcher/" + f, new)
    r = setup.start([dev + "/dotnet/dotnet", hook, new + "/SM64DSLauncher.Ava.dll"], {**os.environ, "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT": "1"})
    output = r.communicate()[0]
    if r.returncode: raise Failed("This version of Tango's launcher is not known yet.\n\n" + output[-1500:])
    with open(new + "/made", "w") as f: f.write(made)
    if os.path.isdir(previous): shutil.rmtree(previous)
    if os.path.isdir(launcher): os.replace(launcher, previous)
    try: os.replace(new, launcher)
    except OSError:
        if os.path.isdir(previous): os.replace(previous, launcher)
        raise
    shutil.rmtree(previous, ignore_errors=True)


def settings():
    """the launcher starts our game. An update of Tango's brings its own file back"""
    import json
    p = kit + "/launcher_config.json"
    try: old = json.loads((read(p) or "{}").lstrip("\ufeff"))
    except ValueError: old = {}
    if old.get("GameExeRelativePath") != "sm64ds":
        with open(p + ".part", "w") as f: json.dump({**old, "GameExeRelativePath": "sm64ds"}, f, indent=2)
        os.replace(p + ".part", p)
    shim = '#!/bin/sh\nexec "$SM64DS_DEV/python/bin/python3" "$SM64DS_DEV/src/port/linux/start.py" play "$@"\n'
    if read(kit + "/sm64ds") != shim or not os.access(kit + "/sm64ds", os.X_OK):
        with open(kit + "/sm64ds.part", "w") as f: f.write(shim)
        os.chmod(kit + "/sm64ds.part", 0o755); os.replace(kit + "/sm64ds.part", kit + "/sm64ds")


def prepare(setup, rom=None):
    os.makedirs(cache, exist_ok=True); os.makedirs(cache + "/none", exist_ok=True)
    if setup.tool("Downloading Tango's release", "fetch", kit, rom or cache + "/none") == 3 and rom: raise Failed("That is not the European version of Super Mario 64 DS.")
    fit(setup); settings()
    setup.tool("Preparing the game for this computer. A rebuild can take a few minutes", "translate", dev, kit, game)
    shutil.rmtree(cache + "/zig", ignore_errors=True)                          # half a gigabyte nobody needs any more


def iphone(setup, rom=None):
    """our app for the iPhone (dev/ios; only a Mac can build it) with the game in it, made here out of the player's own files"""
    ios, new = dev + "/ios", downloads() + "/SM64DS-iphone-MINE.ipa"
    if not os.path.exists(ios + "/SM64DS-iphone.ipa"): raise Failed("This AppImage was built without the iPhone's app.")
    os.makedirs(cache + "/none", exist_ok=True); os.makedirs(root + "/iphone", exist_ok=True)
    if setup.tool("Downloading Tango's release", "fetch", kit, rom or cache + "/none") == 3: raise Failed("The European version of Super Mario 64 DS is needed, a .nds file.")
    if not os.path.isdir(kit + "/extracted/dsd"): setup.tool("Unpacking your cartridge dump", kit + "/extract_assets")
    setup.tool("Preparing the game for the iPhone. A rebuild can take a few minutes", dev + "/src/port/ios/tools/translate", ios, kit, root + "/iphone/game")
    shutil.rmtree(cache + "/zig", ignore_errors=True)
    setup.tool("Packing", dev + "/src/port/ios/tools/ipa", ios + "/SM64DS-iphone.ipa", root + "/iphone/game", kit, new)
    return "Your app is ready: %s\n\nInstall it on your iPhone or iPad with iloader (iloader.app) and your own Apple ID. The game is in it: keep the file to yourself." % new


def european(p):
    try:
        with open(p, "rb") as f: return f.read(16)[12:] == b"ASMP"
    except OSError: return False


def has_rom():
    place = kit + "/PLACE YOUR ROM HERE"
    return os.path.isdir(kit + "/extracted/dsd") or os.path.isdir(place) and any(n.lower().endswith(".nds") for n in os.listdir(place))


def ready():
    """nothing to do, as nearly always"""
    if not has_rom() or not os.path.isfile(launcher + "/SM64DSLauncher.Ava.dll"): return False
    if not all(os.path.isfile(game + "/" + f) for f in ("walk_window", "image.bin", "hooks.h", "funcs.h")): return False
    if os.path.exists(game + "/benchmark-both") or read(game + "/mod.id") != read(dev + "/mod.id"): return False
    try:
        fitted = read(dev + "/id") + " " + stamp(kit + "/SM64DSLauncher.exe")
        inputs = stamp(kit + "/walk_window.exe", kit + "/walk_window.symtab")
        translated = read(dev + "/base.id").strip() + " " + inputs + "\n" + read(dev + "/game.id").strip()
        return read(launcher + "/made") == fitted and read(game + "/made") == translated
    except OSError: return False


def window(job=prepare):
    """prepare() or iphone() with something to look at; False: the player closed it"""
    import tkinter as tk
    from tkinter import filedialog, ttk
    w = tk.Tk(className="sm64ds-ports"); w.title(NAME); w.resizable(False, False)
    f = ttk.Frame(w, padding=24); f.grid()
    text = ttk.Label(f, wraplength=460, justify="left"); text.grid(sticky="w", columnspan=2)
    bar = ttk.Progressbar(f, length=460); go = ttk.Button(f)
    news, done = queue.Queue(), []

    setup = Setup(lambda *a: news.put(a))
    worker = None

    def work(rom):
        nonlocal worker
        go.grid_remove(); bar.grid(row=1, pady=(16, 0), columnspan=2); bar.configure(mode="indeterminate"); bar.start()

        def run():
            try:
                said = setup.run(job, rom); news.put(said and (said,))
            except Failed as e: news.put(str(e))
            except Exception as e: news.put("Something went wrong: %s" % e)
        worker = threading.Thread(target=run)
        worker.start()

    def choose():
        p = filedialog.askopenfilename(parent=w, title="Your cartridge dump", initialdir=os.path.expanduser("~"), filetypes=[("Nintendo DS", "*.nds *.NDS"), ("All files", "*")])
        if not p: return
        if european(p): work(p)
        else: text.configure(text="That file is not the European version of Super Mario 64 DS. The port only works with that one.")

    def look():
        while not news.empty():
            n = news.get()
            if n is None: done.append(1); w.destroy(); return
            if isinstance(n, str):
                bar.stop(); bar.grid_remove(); text.configure(text=n); go.configure(text="Try again", command=lambda: work(None) if has_rom() else choose()); go.grid(row=2, pady=(16, 0), sticky="e", column=1); break
            if len(n) == 1: bar.stop(); bar.grid_remove(); text.configure(text=n[0]); go.configure(text="Close", command=w.destroy); go.grid(row=2, pady=(16, 0), sticky="e", column=1); break
            what, at, of = n
            if of: bar.stop(); bar.configure(mode="determinate", maximum=of, value=at)
            else: bar.configure(mode="indeterminate"); bar.start()
            text.configure(text=what + ".")
        w.after(100, look)
    if has_rom(): work(None)
    else:
        text.configure(text="This gets Tango's PC port of Super Mario 64 DS (100 MB) from tangos.dev and prepares it for this computer. That takes a few minutes, once per version.\n\n"
                            "You need your own cartridge dump: the European version, a .nds file.")
        go.configure(text="Choose your .nds file", command=choose); go.grid(row=2, pady=(16, 0), sticky="e", column=1)
    w.after(100, look)
    try: w.mainloop()
    finally:
        setup.cancel()
        if worker: worker.join()
    return bool(done)


def fastest():
    """of all monitors: the picture rates the launcher offers go up to it"""
    try:
        s = ctypes.CDLL(dev + "/lib/libSDL2-2.0.so.0")
        class Mode(ctypes.Structure): _fields_ = [("format", ctypes.c_uint32), ("w", ctypes.c_int), ("h", ctypes.c_int), ("hz", ctypes.c_int), ("data", ctypes.c_void_p)]
        if s.SDL_InitSubSystem(0x20): return 0
        m = Mode(); hz = max((m.hz for i in range(s.SDL_GetNumVideoDisplays()) if not s.SDL_GetDesktopDisplayMode(i, ctypes.byref(m))), default=0)
        s.SDL_QuitSubSystem(0x20)
        return hz
    except OSError: return 0


def downloads():
    try: p = subprocess.run(["xdg-user-dir", "DOWNLOAD"], capture_output=True, text=True).stdout.strip()
    except OSError: p = ""
    return p if os.path.isdir(p) else os.path.expanduser("~")


def shortcuts():
    """in the menu and on the desktop, and mods (.tang) open with it. They name the AppImage where it is now"""
    me = os.environ.get("APPIMAGE")
    if not me or any(c in me for c in '"`$\\%\n'): sys.exit("not started from an AppImage, or the menu cannot start one with this path: %s" % me)
    data = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    entry = "[Desktop Entry]\nType=Application\nName=%s\nComment=Launcher, mods and settings\nExec=\"%s\" %%f\nIcon=%s\nCategories=Game;\nMimeType=application/x-tang-mod;\nStartupWMClass=SM64DSLauncher.Ava\nTerminal=false\n" % (NAME, me, root + "/icon.svg")
    mime = '<?xml version="1.0" encoding="UTF-8"?>\n<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info"><mime-type type="application/x-tang-mod"><comment>SM64DS mod</comment><glob pattern="*.tang"/></mime-type></mime-info>\n'
    shutil.copyfile(dev + "/icon.svg", root + "/icon.svg")
    try: desk = subprocess.run(["xdg-user-dir", "DESKTOP"], capture_output=True, text=True).stdout.strip()
    except OSError: desk = ""
    for p, what, mode in (data + "/applications/sm64ds-ports.desktop", entry, 0o644), (data + "/mime/packages/sm64ds-ports.xml", mime, 0o644), (desk + "/sm64ds-ports.desktop", entry, 0o755):
        if p.startswith(desk + "/sm64") and not os.path.isdir(desk): continue
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f: f.write(what)
        os.chmod(p, mode)
    for c in ["update-mime-database", data + "/mime"], ["update-desktop-database", data + "/applications"]:
        if shutil.which(c[0]): subprocess.run(c, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def play():
    try: held = lock()
    except Failed as e: sys.exit(str(e))
    with held:
        sys.path.insert(0, dev + "/src/port/linux"); sys.dont_write_bytecode = True
        import saves
        try: saves.recover(kit)
        except (saves.Bad, OSError) as e: sys.exit(str(e))
        env = {k: v for k, v in os.environ.items() if not k.startswith("DOTNET_") and k != "SM64DS_KIT"}
        env.update(SM64DS_DEV=dev, LD_LIBRARY_PATH=dev + "/lib", X86_MOD_SH=dev + "/bin/mod", ZIG_GLOBAL_CACHE_DIR=cache + "/zig", ZIG_LOCAL_CACHE_DIR=cache + "/zig")
        if certs: env.setdefault("CURL_CA_BUNDLE", certs)
        log = os.open(root + "/last-game.log", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600); os.dup2(log, 2)
        if len(sys.argv) == 2 and not os.getenv("SM64DS_LEVEL"):
            sys.path.insert(0, dev + "/src/port/x86")
            try:
                import benchmark
                os.environ["LD_LIBRARY_PATH"] = env["LD_LIBRARY_PATH"]
                benchmark.launch("linux", kit, game, game + "/walk_window")
            except Exception as e: print("Benchmark unavailable:", e, file=sys.stderr)
        os.chdir(kit); os.set_inheritable(held.fileno(), True); env["SM64DS_LOCK_FD"] = str(held.fileno())
        os.execve(game + "/walk_window", [game + "/walk_window", game, kit], env)


def run_launcher(args, env):
    import signal
    p = subprocess.Popen([dev + "/dotnet/dotnet", launcher + "/SM64DSLauncher.Ava.dll", *args], env=env, start_new_session=True)
    caught = []
    def forward(sig, frame):
        caught.append(sig)
        try: os.killpg(p.pid, sig)
        except ProcessLookupError: pass
    old = {}
    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP): old[sig] = signal.signal(sig, forward)
    try: rc = p.wait()
    finally:
        for sig, handler in old.items(): signal.signal(sig, handler)
    if caught: os.kill(os.getpid(), caught[-1])                            # leave with the same status as a directly terminated launcher
    return rc


def main(args):
    os.umask(0o077)                                                        # the launcher's sign-in is for this user only
    os.makedirs(root, exist_ok=True)
    if args in (["benchmark"], ["benchmark-both"]):
        if os.path.isdir(game):
            if args[0] == "benchmark-both": open(game + "/benchmark-both", "w").close()
            try: os.unlink(game + "/benchmark.json")
            except FileNotFoundError: pass
        args = []
    if args[:1] == ["play"]: play()
    if args[:1] == ["shortcuts"]: shortcuts(); return 0
    if args[:1] == ["saves"]:
        sys.path.insert(0, dev + "/src/port/linux"); sys.dont_write_bytecode = True
        import saves
        saves.window(kit); return 0
    if args == ["iphone"]: window(iphone); return 0
    if args[:1] in (["prepare"], ["iphone"]):
        setup = Setup(lambda what, at, of: print(what, at, "of", of, flush=True))
        try: print(setup.run(iphone if args[0] == "iphone" else prepare, args[1] if args[1:] else None) or "")
        except Failed as e: sys.exit(str(e))
        return 0
    env = {**os.environ, "SM64DS_DEV": dev, "SM64DS_KIT": kit, "SM64DS_ASSET_ROOT": "Z:" + kit, "DOTNET_ROOT": dev + "/dotnet", "DOTNET_STARTUP_HOOKS": hook, "DOTNET_CLI_TELEMETRY_OPTOUT": "1", "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT": "1",
           "LD_LIBRARY_PATH": launcher + ":" + dev + "/lib", "SM64DS_REPORTS": downloads(), "SM64DS_SHORTCUTS": dev + "/bin/shortcuts", "SM64DS_SAVES": dev + "/bin/saves", "SM64DS_SCREEN_HZ": str(fastest())}
    me, again = os.environ.get("APPIMAGE"), cache + "/restart"
    if me: env["SM64DS_OURS"] = read(dev + "/version").strip() + " SM64DS-linux-x86_64.AppImage"       # the launcher looks for a newer one, and puts it in this one's place: x86/launcher/hook/NewRelease.cs
    if os.path.exists(again): os.remove(again)
    while True:
        if not ready() and not window(): return 1
        try:
            with lock(): settings()
        except Failed as e: sys.exit(str(e))
        was = stamp(kit + "/SM64DSLauncher.exe", kit + "/walk_window.exe")
        rc = run_launcher(args, env)
        if me and os.path.exists(again): os.execv(me, [me, *args])
        if was == stamp(kit + "/SM64DSLauncher.exe", kit + "/walk_window.exe"): return rc      # updated: the same again with the new version


if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
