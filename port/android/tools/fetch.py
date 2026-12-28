"""port/android/tools/fetch.py KIT OUTSIDE: Tango's newest release from tangos.dev, checked, as the folder KIT, if there is none yet; and the player's own cartridge dump (.nds, European) out of
the folder OUTSIDE, where the app put it, into KIT. 3: there is no dump."""
import os, sys                                                            # the others where they are used: this runs at every start, nearly always with nothing to do

kit, outside = sys.argv[1:3]
new, got = kit + ".new", kit + ".zip"


def get(url, f=None):
    import urllib.request
    with urllib.request.urlopen(url, timeout=60) as r:
        if not f: return r.read()
        size, have = int(r.headers.get("Content-Length") or 0), 0
        while part := r.read(1 << 20):
            f.write(part); have += len(part)
            print("at %d of %d" % (have >> 20, size >> 20), flush=True)
        if size and have != size: sys.exit("the connection broke off")


def release():
    import hashlib, json, shutil, zipfile
    m = json.loads(get("https://tangos.dev/port/manifest.json"))
    if not m["zipUrl"].startswith("https://tangos.dev/"): sys.exit("the release is not on tangos.dev?")
    with open(got, "w+b") as f:
        get(m["zipUrl"], f)
        f.seek(0)
        if hashlib.file_digest(f, "sha256").hexdigest() != m["sha256"].strip().lower(): sys.exit("the release is not what it should be")
    shutil.rmtree(new, ignore_errors=True)
    with zipfile.ZipFile(got) as z:
        for i in z.infolist():
            name = i.filename.replace("\\", "/")
            if name.startswith("/") or ".." in name.split("/"): sys.exit("a strange name in the release: " + name)
            p = os.path.join(new, name)
            os.makedirs(p if name.endswith("/") else os.path.dirname(p), exist_ok=True)
            if not name.endswith("/"):
                with z.open(i) as a, open(p, "wb") as b: shutil.copyfileobj(a, b)
    os.remove(got)
    os.replace(new, kit)


def european(p):
    with open(p, "rb") as f: return f.read(16)[12:] == b"ASMP"


if not os.path.exists(kit + "/walk_window.exe"): release()
place = kit + "/PLACE YOUR ROM HERE"
if os.path.isdir(kit + "/extracted/dsd") or os.path.isdir(place) and any(n.lower().endswith(".nds") for n in os.listdir(place)): sys.exit()
if os.path.isfile(outside): names = [os.path.basename(outside)]; outside = os.path.dirname(outside)            # a desktop: the player chose the file itself
else: names = sorted(os.listdir(outside))
for n in names:
    if n.lower().endswith(".nds") and european(os.path.join(outside, n)):
        import shutil
        os.makedirs(place, exist_ok=True)
        shutil.copyfile(os.path.join(outside, n), place + "/part"); os.replace(place + "/part", place + "/" + n)
        sys.exit()
sys.exit(3)
