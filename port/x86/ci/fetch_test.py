#!/usr/bin/env python3
"""Offline tests for Android/Quest release repair and recoverable launcher publication."""
import contextlib, hashlib, io, json, os, runpy, subprocess, sys, tempfile, urllib.request, zipfile
from pathlib import Path
from unittest import mock

PORT = Path(__file__).resolve().parents[2]
FETCH = (PORT / "android/tools/fetch.py", PORT / "x86/quest/fetch.py")
FIT = (PORT / "android/tools/fit.py", PORT / "x86/quest/fit.py")


class Crash(BaseException): pass
class Response:
    def __init__(self, data): self.data, self.headers = io.BytesIO(data), {"Content-Length": str(len(data))}
    def __enter__(self): return self
    def __exit__(self, *args): self.data.close()
    def read(self, n=-1): return self.data.read(n)


class Release:
    def __init__(self):
        files = {"walk_window.exe": b"release exe", "walk_window.symtab": b"release symbols",
                 "SM64DSLauncher.exe": b"release launcher", "version.json": b'{"version": 2}',
                 "settings.json": b"release settings", "release-only": b"release"}
        b = io.BytesIO()
        with zipfile.ZipFile(b, "w") as z:
            for name, data in files.items(): z.writestr(name, data)
        self.zip = b.getvalue()
        self.manifest = json.dumps({"zipUrl": "https://tangos.dev/port/release.zip",
                                    "sha256": hashlib.sha256(self.zip).hexdigest()}).encode()
        self.calls = []

    def open(self, url, timeout):
        self.calls.append(url)
        if url.endswith("/manifest.json"): return Response(self.manifest)
        if url.endswith("/release.zip"): return Response(self.zip)
        raise AssertionError(url)


def offline(*args): raise AssertionError("unexpected network access")


def invoke(path, args, release=None, replace=None):
    old = sys.argv
    sys.argv = [str(path), *map(str, args)]
    try:
        with contextlib.ExitStack() as stack:
            stack.enter_context(mock.patch.object(urllib.request, "urlopen", side_effect=release.open if release else offline))
            run = stack.enter_context(mock.patch.object(subprocess, "run", return_value=mock.Mock(returncode=0)))
            if replace: stack.enter_context(mock.patch.object(os, "replace", side_effect=replace))
            try: runpy.run_path(str(path), run_name="__main__"); code = 0
            except SystemExit as e:
                code = 0 if e.code is None else e.code
                if not isinstance(code, int): raise AssertionError(code)
            return code, run
    finally: sys.argv = old


def kit_fixture(root, absent=()):
    kit = root / "kit"
    files = {"save/slot.sav": b"save", "mods/mod.dll": b"mod", "settings.json": b"player settings",
             "account.json": b"account", "PLACE YOUR ROM HERE/game.nds": b"rom",
             "walk_window.exe": b"player exe", "walk_window.symtab": b"player symbols",
             "SM64DSLauncher.exe": b"player launcher", "version.json": b"{}"}
    for name, data in files.items():
        if name in absent: continue
        p = kit / name; p.parent.mkdir(parents=True, exist_ok=True); p.write_bytes(data)
    (root / "outside").mkdir()
    return kit


def assert_user_files(kit):
    expected = {"save/slot.sav": b"save", "mods/mod.dll": b"mod", "settings.json": b"player settings",
                "account.json": b"account", "PLACE YOUR ROM HERE/game.nds": b"rom"}
    for name, data in expected.items(): assert (kit / name).read_bytes() == data, name


def test_fetch(path):
    for absent in (("walk_window.exe",), ("walk_window.symtab",), ("SM64DSLauncher.exe",)):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d); kit = kit_fixture(root, absent); release = Release()
            assert invoke(path, (kit, root / "outside"), release)[0] == 0
            assert_user_files(kit)
            for name in absent: assert (kit / name).is_file(), name
            assert (kit / "walk_window.exe").read_bytes() == b"release exe"
            assert (kit / "walk_window.symtab").read_bytes() == b"release symbols"
            assert (kit / "SM64DSLauncher.exe").read_bytes() == b"release launcher"
            assert len(release.calls) == 2
            assert invoke(path, (kit, root / "outside"), release)[0] == 0
            assert len(release.calls) == 2                         # a warm repair does not fetch again

    with tempfile.TemporaryDirectory() as d:                       # a local error rolls back and the retry uses the verified ZIP
        root = Path(d); kit = kit_fixture(root, ("walk_window.symtab",)); release = Release(); real_replace = os.replace
        def fail(src, dst):
            if str(src) == str(kit) + ".new" and str(dst) == str(kit): raise OSError("injected publish failure")
            return real_replace(src, dst)
        try: invoke(path, (kit, root / "outside"), release, replace=fail)
        except OSError: pass
        else: raise AssertionError("fetch publication failure did not fire")
        assert_user_files(kit)
        assert not (kit / "walk_window.symtab").exists() and not (root / "kit.previous").exists()
        assert (root / "kit.zip").is_file()
        assert invoke(path, (kit, root / "outside"), release)[0] == 0
        assert (kit / "walk_window.symtab").read_bytes() == b"release symbols" and len(release.calls) == 2

    with tempfile.TemporaryDirectory() as d:                       # interruption after KIT -> KIT.previous
        root = Path(d); kit = kit_fixture(root, ("walk_window.exe", "SM64DSLauncher.exe")); release = Release()
        real_replace = os.replace
        def crash(src, dst):
            if str(src) == str(kit) + ".new" and str(dst) == str(kit): raise Crash()
            return real_replace(src, dst)
        try: invoke(path, (kit, root / "outside"), release, replace=crash)
        except Crash: pass
        else: raise AssertionError("publication interruption did not fire")
        assert not kit.exists() and (root / "kit.previous/save/slot.sav").read_bytes() == b"save"
        assert (root / "kit.new/walk_window.exe").read_bytes() == b"release exe"
        assert invoke(path, (kit, root / "outside"), release)[0] == 0
        assert_user_files(kit)
        assert (kit / "walk_window.exe").read_bytes() == b"release exe"
        assert (kit / "SM64DSLauncher.exe").read_bytes() == b"release launcher"
        assert not (root / "kit.previous").exists() and len(release.calls) == 2

    with tempfile.TemporaryDirectory() as d:                       # the packaged offline tools have no launcher, despite version.json
        root = Path(d); kit = kit_fixture(root, ("SM64DSLauncher.exe",))
        packaged = root / "dev/src/port" / path.relative_to(PORT)
        packaged.parent.mkdir(parents=True); packaged.write_bytes(path.read_bytes())
        assert invoke(packaged, (kit, root / "outside"))[0] == 0
        assert_user_files(kit)


def test_drive():                                                  # Android: the ZIP on an SD card or USB drive
    with tempfile.TemporaryDirectory() as d:
        root = Path(d); kit = kit_fixture(root, ("walk_window.exe",)); release = Release()
        drive = root / "drive"; drive.mkdir(); (root / "kit.zip").write_bytes(b"left on the phone"); real_replace = os.replace
        def fail(src, dst):
            if str(src) == str(kit) + ".new": raise OSError("injected publish failure")
            return real_replace(src, dst)
        with mock.patch.dict(os.environ, SM64DS_WORK=str(drive)):
            try: invoke(FETCH[0], (kit, root / "outside"), release, replace=fail)
            except OSError: pass
            else: raise AssertionError("fetch publication failure did not fire")
            assert (drive / "kit.zip").read_bytes() == release.zip
            assert invoke(FETCH[0], (kit, root / "outside"), release)[0] == 0
        assert len(release.calls) == 2 and not list(drive.iterdir()) and not (root / "kit.zip").exists()
        assert_user_files(kit)


def fit_fixture(root):
    dev, kit, out = root / "dev", root / "kit", root / "launcher"
    unpack = dev / "src/port/x86/launcher"; unpack.mkdir(parents=True)
    (dev / "launcher").mkdir(); (dev / "bin").mkdir(); kit.mkdir(); out.mkdir()
    (dev / "launcher.id").write_text("key")
    (dev / "launcher/hook.dll").write_bytes(b"hook")
    (unpack / "unpack.py").write_text("""import os
def main(exe, out):
    os.makedirs(out, exist_ok=True)
    with open(out + '/SM64DSLauncher.Ava.dll', 'wb') as f: f.write(b'fitted')
""")
    (kit / "SM64DSLauncher.exe").write_bytes(b"launcher")
    (kit / "version.json").write_text("{}")
    (out / "SM64DSLauncher.Ava.dll").write_bytes(b"old")
    (out / "made").write_text("old")
    return dev, kit, out


def test_fit(path):
    with tempfile.TemporaryDirectory() as d:                       # a failed publish rolls back; retry needs no download
        root = Path(d); dev, kit, out = fit_fixture(root); real_replace = os.replace
        def fail(src, dst):
            if str(src) == str(out) + ".new" and str(dst) == str(out): raise OSError("injected publish failure")
            return real_replace(src, dst)
        try: invoke(path, (dev, kit, out, "fallback"), replace=fail)
        except OSError: pass
        else: raise AssertionError("launcher publication failure did not fire")
        assert (out / "SM64DSLauncher.Ava.dll").read_bytes() == b"old" and not (root / "launcher.previous").exists()
        assert invoke(path, (dev, kit, out, "fallback"))[0] == 0
        assert (out / "SM64DSLauncher.Ava.dll").read_bytes() == b"fitted"
        assert not (root / "launcher.previous").exists()
        assert invoke(path, (dev, kit, out, "fallback"))[1].call_count == 0       # warm fast path

    with tempfile.TemporaryDirectory() as d:                       # interruption before the new launcher is published
        root = Path(d); dev, kit, out = fit_fixture(root); real_replace = os.replace
        def crash(src, dst):
            if str(src) == str(out) + ".new" and str(dst) == str(out): raise Crash()
            return real_replace(src, dst)
        try: invoke(path, (dev, kit, out, "fallback"), replace=crash)
        except Crash: pass
        else: raise AssertionError("launcher interruption did not fire")
        assert not out.exists() and (root / "launcher.previous/SM64DSLauncher.Ava.dll").read_bytes() == b"old"
        assert invoke(path, (dev, kit, out, "fallback"))[0] == 0
        assert (out / "SM64DSLauncher.Ava.dll").read_bytes() == b"fitted" and not (root / "launcher.previous").exists()

    with tempfile.TemporaryDirectory() as d:
        root = Path(d); dev, kit, out = fit_fixture(root)
        (kit / "SM64DSLauncher.exe").unlink(); (dev / "launcher").rename(dev / "launcher-off")
        assert invoke(path, (dev, kit, out, "fallback"))[0] == 0   # launcherless offline tools, despite version.json


for script in FETCH: test_fetch(script)
test_drive()
for script in FIT: test_fit(script)
print("fetch/fit recovery: ok")
