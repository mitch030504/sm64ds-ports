"""port/ios/phone/launcher.py: Tango's launcher made ready on the iPhone. What x86/launcher/hook.dll does to it elsewhere, for .NET can be started only once in an app; the compiling is in make().
launcher.py FILE: only that, on a computer; test/launcher.sh compares it with what hook.dll makes"""
import os, struct, sys

OPEN = {"TokenStore.get_CanStore", "PadReader.Get", "LauncherMusic.set_Playing", "MediaFoundation.Available", "ShellLink.Write"}                  # StartupHook.cs, Main: the same places, counted the same way


def fit(path):
    import dnfile
    places = OPEN - ({"MediaFoundation.Available"} if os.environ.get("SM64DS_NO_VIDEO") else set())
    with open(path, "rb") as f: b = bytearray(f.read())
    pe = dnfile.dnPE(data=bytes(b), clr_lazy_load=True); t = pe.net.mdtables; done = slashes = names = 0
    ask = {0x0A000000 | i for i, r in enumerate(t.MemberRef.rows, 1) if str(r.Name) == "IsWindows" and type(r.Class.row).__name__ == "TypeRefRow"}
    for c in t.TypeDef.rows:
        for m in (x.row for x in c.MethodList):
            zip = str(m.Name) == "ApplyZipTo"
            hold = str(m.Name) == "HoldLauncherDefaults"
            if not m.Rva or not hold and not zip and "%s.%s" % (c.TypeName, m.Name) not in places: continue
            at = pe.get_offset_from_rva(m.Rva); head = 1 if b[at] & 3 == 2 else 12
            i = at + head; end = i + (b[at] >> 2 if head == 1 else struct.unpack_from("<I", b, at + 4)[0])
            if hold:  # As in StartupHook.cs, leave SmoothMotion alone
                for h in c.MethodList:
                    prop = str(h.row.Name)
                    if prop not in ('get_SmoothMotion', 'set_SmoothMotion'): continue
                    get = prop.startswith('get')
                    pattern = (b'\x02\x28' if get else b'\x02\x17\x28') + struct.pack('<I', 0x06000000 | h.row_index)
                    pos = b.find(pattern, i, end)
                    if pos >= 0: b[pos:pos+len(pattern)] = (b'\x17' if get else b'').ljust(len(pattern), b'\0')
                continue
            while i + 4 <= end:
                if zip and b[i:i + 4] == b"\x1f/\x1f\\": b[i:i + 4] = b"\x1f\\\x1f/"; i += 3; slashes += 1                 # Replace('/', '\\') turned round
                elif zip and b[i:i + 2] == b"\x1f\\": b[i + 1] = 47; slashes += 1                                           # TrimStart('\\')
                elif not zip and i + 5 <= end and b[i] == 0x28 and struct.unpack_from("<I", b, i + 1)[0] in ask: b[i:i + 5] = b"\x17\0\0\0\0"; done += 1; i += 4     # OperatingSystem.IsWindows() -> true
                i += 1
    for way in ("build\\assets\\", "extracted\\dsd\\files\\data\\"):
        a, z = way.encode("utf-16-le"), way.replace("\\", "/").encode("utf-16-le"); names += b.count(a); b = b.replace(a, z)
    print("%d of %d places opened, %d of 4 slashes turned, %d of 9 names" % (done, len(places), slashes, names))
    if (done, slashes, names) != (len(places), 4, 9): sys.exit("This version of Tango's launcher needs a newer version of this app.")
    with open(path, "wb") as f: f.write(b)


def make(dev, kit, out):
    """OUT/SM64DSLauncher.Ava.dll and the few others that DEV/net does not have, and that one compiled: OUT/launcher.dylib. As fit.py on Android"""
    exe, net, new = kit + "/SM64DSLauncher.exe", dev + "/net", out + ".new"; previous = out + ".previous"; s = os.stat(exe)
    with open(net + "/id") as f: stamp = "%s %d %d %d" % (f.read().strip(), s.st_size, s.st_mtime_ns, s.st_ctime_ns)               # setup.m asks for the same
    if os.path.isdir(previous):                                             # an interrupted swap: keep the last complete launcher
        import shutil
        if os.path.isdir(out): shutil.rmtree(previous, ignore_errors=True)
        else: os.replace(previous, out)
    def complete(d):
        return all(os.path.isfile(d + "/" + name) for name in ("launcher.dylib", "SM64DSLauncher.Ava.dll"))
    def publish():
        import shutil
        if os.path.isdir(out):
            shutil.rmtree(previous, ignore_errors=True); os.replace(out, previous)
        try: os.replace(new, out)
        except Exception:
            if not os.path.isdir(out) and os.path.isdir(previous): os.replace(previous, out)
            raise
        shutil.rmtree(previous, ignore_errors=True)
    try:
        with open(out + "/made") as f:
            if f.read() == stamp and complete(out):
                if os.path.isdir(new):
                    import shutil
                    shutil.rmtree(new, ignore_errors=True)
                return
    except OSError: pass
    staged = False
    try:
        with open(new + "/made") as f: staged = f.read() == stamp and complete(new)
    except OSError: pass
    if staged: publish(); return                                             # AOT has already run: finish its interrupted publication
    import ctypes, runpy, shutil, cc
    shutil.rmtree(new, ignore_errors=True); runpy.run_path(dev + "/src/port/x86/launcher/unpack.py")["main"](exe, new)
    # shortcut: Avalonia and Skia as this app has them, which are Tango's to the byte in 1.3.9; a launcher with others needs a newer app
    ours = set(os.listdir(net + "/l"))
    for f in os.listdir(new):
        if f in ours or f.startswith("Avalonia") or not f.endswith(".dll"): os.remove(new + "/" + f)
    dll = new + "/SM64DSLauncher.Ava.dll"; os.environ["SM64DS_NO_VIDEO"] = "1"; fit(dll)                    # shortcut: no moving pictures in the launcher, until x86/launcher/video.c has a decoder of Apple's
    os.environ["MONO_PATH"] = ":".join((net + "/bcl", net + "/l", net + "/w", new)); os.environ["MONO_ENV_OPTIONS"] = ""
    with open(net + "/aot.main") as f: at = int(f.read())
    args = [os.fsencode(a) for a in ("mono", "--aot=asmonly,full,interp,static,nodebug,outfile=" + new + "/l.s", dll)]
    if r := ctypes.CDLL(None).launcher_compile(os.fsencode(os.path.dirname(os.environ["MAKER"]) + "/libaot.dylib"), ctypes.c_ulong(at), len(args), (ctypes.c_char_p * (len(args) + 1))(*args, None)):
        sys.exit("The launcher could not be compiled (%d). Close the app and open it again." % r)
    with open(new + "/l.c", "w") as f: f.write('__asm__(".include \\"%s/l.s\\"");\n' % new)
    cc.run(["clang", "-target", "arm64-apple-ios15.0", "-c", new + "/l.c", "-o", new + "/l.o"]); cc.library(new, "launcher.dylib", [new + "/l.o"])
    for f in ("l.s", "l.c", "l.o", "libSystem.tbd"): os.remove(new + "/" + f)
    with open(new + "/made", "w") as f: f.write(stamp)
    publish()


if __name__ == "__main__": fit(sys.argv[1])
