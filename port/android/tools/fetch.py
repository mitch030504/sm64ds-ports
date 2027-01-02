"""port/android/tools/fetch.py KIT OUTSIDE: Tango's newest release from tangos.dev, checked, as the folder KIT, if there is none yet; and the player's own cartridge dump (.nds, European) out of
the folder OUTSIDE, where the app put it, into KIT. 3: there is no dump."""
import os, sys                                                            # the others where they are used: this runs at every start, nearly always with nothing to do

kit, outside = sys.argv[1:3]
work = os.environ.get("SM64DS_WORK")                                    # a folder on an SD card or USB drive, for the download
new, got = kit + ".new", (work + "/kit" if work else kit) + ".zip"
previous, checked = kit + ".previous", got + ".sha256"
dev = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../../.."))


def get(url, f=None):
    import urllib.request
    try: response = urllib.request.urlopen(url, timeout=60)
    except OSError as e:
        print(e, file=sys.stderr)
        sys.exit(2)  # only transient network failures are retried by mobile setup
    with response as r:
        if not f: return r.read()
        size, have = int(r.headers.get("Content-Length") or 0), 0
        while part := r.read(1 << 20):
            f.write(part); have += len(part)
            print("at %d of %d" % (have >> 20, size >> 20), flush=True)
        if size and have != size: sys.exit(2)


def launcher_wanted(d):
    if os.path.isdir(dev + "/src/port"): return os.path.isdir(dev + "/launcher") or os.path.isdir(dev + "/net")
    return os.path.isfile(d + "/version.json")                           # direct use from a source tree


def missing(d):
    names = ["walk_window.exe", "walk_window.symtab"] + (["SM64DSLauncher.exe"] if launcher_wanted(d) else [])
    return [n for n in names if not os.path.isfile(d + "/" + n)]


def release():
    import hashlib, json, shutil, zipfile
    try:
        want = open(checked).read().strip().lower()
        with open(got, "rb") as f: cached = hashlib.file_digest(f, "sha256").hexdigest() == want
    except OSError: cached = False
    if not cached:
        m = json.loads(get("https://tangos.dev/port/manifest.json"))
        if not m["zipUrl"].startswith("https://tangos.dev/"): sys.exit("the release is not on tangos.dev?")
        want = m["sha256"].strip().lower()
        with open(got + ".part", "w+b") as f:
            get(m["zipUrl"], f)
            f.seek(0)
            if hashlib.file_digest(f, "sha256").hexdigest() != want: sys.exit("the release is not what it should be")
        os.replace(got + ".part", got)
        with open(checked + ".part", "w") as f: f.write(want)
        os.replace(checked + ".part", checked)
    shutil.rmtree(new, ignore_errors=True)
    if os.path.isdir(kit): shutil.copytree(kit, new, symlinks=True)       # the player's files win; the release only fills gaps
    elif os.path.exists(kit): sys.exit("the kit is not a folder")
    else: os.makedirs(new)
    # The executable and symbols must be from the same release.
    owned = {"walk_window.exe", "walk_window.symtab", "SM64DSLauncher.exe", "version.json", "extract_assets.py"}
    with zipfile.ZipFile(got) as z:
        if not {"walk_window.exe", "walk_window.symtab"}.issubset(z.namelist()):
            sys.exit("the release lacks its executable or symbols")
        for i in z.infolist():
            name = i.filename.replace("\\", "/")
            if name.startswith("/") or ".." in name.split("/"): sys.exit("a strange name in the release: " + name)
            p = os.path.join(new, name)
            if os.path.commonpath((os.path.realpath(new), os.path.realpath(p))) != os.path.realpath(new):
                sys.exit("the release conflicts with a link: " + name)
            if name.endswith("/"):
                if os.path.lexists(p) and not os.path.isdir(p): sys.exit("the release conflicts with a file: " + name)
                os.makedirs(p, exist_ok=True)
            elif name in owned or not os.path.lexists(p):
                if os.path.lexists(p): os.unlink(p)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with z.open(i) as a, open(p, "xb") as b: shutil.copyfileobj(a, b)
    if missing(new): sys.exit("the release is incomplete: " + ", ".join(missing(new)))
    if os.path.lexists(previous): sys.exit("the previous kit is still waiting for recovery")
    if os.path.exists(kit): os.replace(kit, previous)
    try: os.replace(new, kit)
    except OSError:
        if os.path.isdir(previous) and not os.path.exists(kit): os.replace(previous, kit)
        raise
    shutil.rmtree(previous, ignore_errors=True)
    for p in (got, checked, kit + ".zip", kit + ".zip.part", kit + ".zip.sha256"):
        try: os.remove(p)
        except FileNotFoundError: pass


def recover():
    if not os.path.isdir(previous): return
    import shutil
    if not os.path.exists(kit): os.replace(previous, kit)
    elif not missing(kit): shutil.rmtree(previous)                       # the replacement was published; its rollback is no longer pending
    elif not os.path.exists(new): os.replace(kit, new); os.replace(previous, kit)
    else: sys.exit("keep the kit's .new and .previous folders: an interrupted replacement is ambiguous")


def european(p):
    with open(p, "rb") as f: return f.read(16)[12:] == b"ASMP"


recover()
if missing(kit): release()
place = kit + "/PLACE YOUR ROM HERE"
if os.path.isdir(kit + "/extracted/dsd") or os.path.isdir(place) and any(n.lower().endswith(".nds") for n in os.listdir(place)): sys.exit()
if os.path.isfile(outside): names = [os.path.basename(outside)]; outside = os.path.dirname(outside)            # a desktop: the player chose the file itself
else: names = sorted(os.listdir(outside))
for n in names:
    if n.lower().endswith(".nds") and european(os.path.join(outside, n)):
        import shutil, tempfile
        os.makedirs(place, exist_ok=True)
        fd, part = tempfile.mkstemp(prefix=".fetch-", dir=place)
        try:
            with os.fdopen(fd, "wb") as b, open(os.path.join(outside, n), "rb") as a: shutil.copyfileobj(a, b)
            if os.path.lexists(place + "/" + n): sys.exit("the ROM is already there: " + n)
            os.replace(part, place + "/" + n)
        finally:
            if os.path.exists(part): os.remove(part)
        sys.exit()
sys.exit(3)
