"""Closing the Linux setup window must stop its helpers and release the build directory."""
import os, sys, tempfile, threading, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'linux'))
import start

with tempfile.TemporaryDirectory() as d:
    start.root = start.tools = d
    child = Path(d)/'child'
    (Path(d)/'helper.py').write_text("""
import subprocess, sys
p = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(8)'])
open(sys.argv[1], 'w').write(str(p.pid))
p.wait()
""")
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
        other = start.Setup(lambda *args: None)
        try: other.run(lambda *_: None, None)
        except start.Failed: pass
        else: raise AssertionError('concurrent writer')
    finally:
        setup.cancel()
        t.join(3)
    assert not t.is_alive() and setup.child.returncode
    stat = Path(f'/proc/{pid}/stat')
    for i in range(100):
        if not stat.exists() or stat.read_text().split()[2] == 'Z': break
        time.sleep(.01)
    else: raise AssertionError('grandchild still running')
    assert other.run(lambda *_: 42, None) == 42
print('Setup cancellation passed')
