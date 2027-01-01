"""Dependency ID invalidation with synthetic tiny dev trees. No game or SDK."""
import subprocess, tempfile
from pathlib import Path

port = Path(__file__).resolve().parents[2]


def tree(root, platform):
    d = root/'dev'; cc = 'linux/tools' if platform == 'linux' else 'android/tools'
    for folder in ('inc', 'lib', 'libc', 'link', 'spv', 'src/port/x86', 'src/port/'+cc):
        (d/folder).mkdir(parents=True, exist_ok=True)
    x = d/'src/port/x86'
    for name in ('x86c.py', 'hooks.txt', 'cpu.h', 'win.c'):
        (x/name).write_text(name)
    (d/'src/port'/cc/'cc.py').write_text('cc')
    if platform == 'linux':
        (d/'zig').mkdir(); (d/'zig/zig').write_text('zig')
        cap = d/'python/lib/python3.13/site-packages/capstone'
    else:
        cap = d/'python/site-packages/capstone'
    cap.mkdir(parents=True); (cap/'__init__.py').write_text('capstone')
    (cap/'__pycache__').mkdir()
    return d, x, cap


def keys(platform, d):
    subprocess.run([port/'x86/build-ids.sh', platform, d], check=True)
    return (d/'base.id').read_text(), (d/'game.id').read_text()


def check(platform):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp); d, x, cap = tree(root/'a', platform)
        other, _, _ = tree(root/'b', platform)
        base, game = keys(platform, d)
        assert keys(platform, d) == (base, game)
        assert keys(platform, other) == (base, game), 'machine paths changed an ID'

        def mutation(path, content):
            old = path.read_bytes() if path.exists() else None
            path.write_text(content); changed = keys(platform, d)
            if old is None: path.unlink()
            else: path.write_bytes(old)
            assert keys(platform, d) == (base, game)
            return changed

        for name in ('benchmark.py', 'tune.py', 'probe.c', 'vr_game.c', 'testlib.c'):
            assert mutation(x/name, 'new') == (base, game), name
        changed = mutation(x/'win.c', 'new')
        assert changed[0] == base and changed[1] != game
        changed = mutation(cap/'__init__.py', 'new')
        assert changed[0] != base and changed[1] == game
        assert mutation(cap/'__pycache__/ignored.pyc', 'new') == (base, game)
        assert mutation(x/'cpu.h', 'new')[0] != base


for platform in ('linux', 'ios'):
    check(platform)
print('Build ID checks passed')
