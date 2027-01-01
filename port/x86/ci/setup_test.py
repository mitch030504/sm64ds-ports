"""Closing the Linux setup window must stop its helpers and release the build directory."""
import os, sys, tempfile, threading, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'linux'))
import start

def check(d, orphan):
    start.root = start.tools = d
    child = Path(d)/'child'
    (Path(d)/'helper.py').write_text("""
import subprocess, sys
p = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(8)'])
open(sys.argv[1], 'w').write(str(p.pid))
""" + ("" if orphan else "p.wait()"))
    setup = start.Setup(lambda *args: None)
    def job(s, rom): s.tool('Test', 'helper', str(child))
    def run():
        try: setup.run(job, None)
        except start.Failed: return
        raise AssertionError('cancel ignored')
    t = threading.Thread(target=run)
    t.start()
    try:
        for i in range(200):
            if child.exists() and child.read_text(): break
            time.sleep(.01)
        pid = int(child.read_text())
        if orphan: assert setup.child.wait(timeout=2) == 0
        other = start.Setup(lambda *args: None)
        try: other.run(lambda *_: None, None)
        except start.Failed: pass
        else: raise AssertionError('concurrent writer')
    finally:
        setup.cancel()
        t.join(3)
    assert not t.is_alive() and setup.closed and setup.child.returncode is not None
    stat = Path(f'/proc/{pid}/stat')
    for i in range(100):
        if not stat.exists() or stat.read_text().split()[2] == 'Z': break
        time.sleep(.01)
    else: raise AssertionError('grandchild still running')
    assert other.run(lambda *_: 42, None) == 42
for orphan in (False, True):
    with tempfile.TemporaryDirectory() as d: check(d, orphan)
with tempfile.TemporaryDirectory() as d:
    root = Path(d)
    start.dev = d
    start.game, start.kit, start.launcher = (str(root/name) for name in ('game', 'kit', 'launcher'))
    (root/'kit/extracted/dsd').mkdir(parents=True)
    (root/'launcher').mkdir()
    (root/'game').mkdir()
    for name in ('id', 'game.id', 'base.id', 'mod.id', 'game/mod.id'): (root/name).write_text('v1')
    for name in ('walk_window.exe', 'walk_window.symtab', 'SM64DSLauncher.exe'): (root/'kit'/name).write_text('old')
    for name in ('walk_window', 'hooks.h', 'funcs.h', 'image.bin'): (root/'game'/name).touch()
    (root/'launcher/SM64DSLauncher.Ava.dll').touch()
    (root/'launcher/made').write_text('v1 ' + start.stamp(root/'kit/SM64DSLauncher.exe'))
    sym = root/'kit/walk_window.symtab'
    (root/'game/made').write_text('v1 ' + start.stamp(root/'kit/walk_window.exe', sym) + '\nv1')
    assert start.ready()
    (root/'game/image.bin').unlink()
    assert not start.ready()
    (root/'game/image.bin').touch()
    old = sym.stat().st_mtime_ns
    sym.write_text('new')
    os.utime(sym, ns=(old, old))
    assert not start.ready()
print('Setup cancellation and readiness passed')
