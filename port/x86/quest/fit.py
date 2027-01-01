"""port/x86/quest/fit.py DEV KIT OUT ID: Tango's launcher out of KIT/SM64DSLauncher.exe made ready for Android in the folder OUT, as launcher/start.sh does it on the Frame: its own files
(unpack.py), the few places that ask for Windows (hook.dll), our screen and libraries for it (DEV/launcher)"""
import os, sys

dev, kit, out = (os.path.abspath(p) for p in sys.argv[1:4])
here, new = dev + "/src/port/x86/launcher", out + ".new"
previous = out + ".previous"
exe = kit + "/SM64DSLauncher.exe"


def launcher_wanted():
    if os.path.isdir(dev + "/src/port"): return os.path.isdir(dev + "/launcher") or os.path.isdir(dev + "/net")
    return os.path.isfile(kit + "/version.json")                       # direct use from a source tree


if not os.path.isfile(exe):
    if not os.path.exists(out) and os.path.isdir(previous): os.replace(previous, out)
    if not launcher_wanted(): sys.exit()                               # an offline tools package can deliberately have no launcher
    sys.exit("the launcher is missing")
try:
    key = open(dev + "/launcher.id").read().strip()
except OSError:
    key = sys.argv[4].strip()                                         # dev trees before launcher.id used the whole archive's ID
stamp = "%s %d %d %d" % (key, os.stat(exe).st_size, os.stat(exe).st_mtime_ns, os.stat(exe).st_ctime_ns)


def complete(d):
    try: return open(d + "/made").read() == stamp and os.path.isfile(d + "/SM64DSLauncher.Ava.dll")
    except OSError: return False


if os.path.isdir(previous):
    import shutil
    if not os.path.exists(out): os.replace(previous, out)
    elif complete(out): shutil.rmtree(previous)
    elif not os.path.exists(new): os.replace(out, new); os.replace(previous, out)
    else: sys.exit("keep the launcher's .new and .previous folders: an interrupted replacement is ambiguous")
if complete(out): sys.exit()
if os.path.exists(out) and not os.path.isdir(out): sys.exit("the fitted launcher is not a folder")
import runpy, shutil, subprocess                                          # not above: this runs at every start, nearly always with nothing to do
shutil.rmtree(new, ignore_errors=True)
unpack = runpy.run_path(here + "/unpack.py")
unpack["main"](exe, new)
# shortcut: Avalonia and Skia as this app brought them; a launcher with others needs a newer app (natives() in unpack.py fetches them on the Frame)
for f in os.listdir(dev + "/launcher"): shutil.copy(dev + "/launcher/" + f, new)
env = {**os.environ, "LD_LIBRARY_PATH": dev + "/ssl", "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT": "1", "SM64DS_NO_VIDEO": "1"}
subprocess.run([dev + "/bin/dn", dev + "/dotnet", dev + "/launcher/hook.dll", new + "/SM64DSLauncher.Ava.dll"], env=env, check=True)
open(new + "/made", "w").write(stamp)
if os.path.lexists(previous): sys.exit("the previous launcher is still waiting for recovery")
if os.path.exists(out): os.replace(out, previous)
try: os.replace(new, out)
except OSError:
    if os.path.isdir(previous) and not os.path.exists(out): os.replace(previous, out)
    raise
shutil.rmtree(previous, ignore_errors=True)
