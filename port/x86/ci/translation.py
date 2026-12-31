"""Resumption and first-error behavior with a synthetic compiler. No game or SDK."""
import contextlib, io, os, runpy, subprocess, sys, tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

port = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(port / 'x86'))
import tune


def check():
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        kit, out = d/'kit', d/'game'
        kit.mkdir()
        exe = kit/'walk_window.exe'
        exe.touch()
        (kit/'walk_window.symtab').touch()
        (d/'base.id').write_text('base')
        (d/'game.id').write_text('v1')
        (d/'native.c').write_text('#include "native.h"')
        (d/'native.h').write_text('old')
        seen = []

        def run(args):
            if args[0] == sys.executable:
                for name in ('image.bin', 'hooks.h', 'funcs.h'): (Path(args[3])/name).touch()
                for i in range(8): (Path(args[3])/f'x{i}.c').write_text('unit')
            elif '-c' in args:
                name = Path(args[-3]).name
                seen.append(name)
                if name == fail: raise SystemExit('compile failed')
                Path(args[-1]).write_text((d/'native.h').read_text() if name == 'native.c' else name)
            else:
                if fail == 'link': raise SystemExit('link failed')
                assert [Path(o).stem for o in args[4:]] == [f'x{i}' for i in range(8)]
                Path(args[3]).touch()

        def link(objs, target, more):
            Path(target).write_text(Path(objs[-1]).read_text())

        cc = SimpleNamespace(BASE=[], GAME=[], clang=['cc'], dev=tmp, jobs=1, lib=tmp, link=link,
                             native=tmp, room=lambda: 9999, run=run, src=tmp, x86=tmp, w=tmp,
                             FILES=[str(d/'native.c')])
        script = str(port / 'android/tools/translate.py')

        def build(error=None):
            seen.clear()
            with patch.dict(sys.modules, cc=cc), patch.object(tune, 'tune', return_value=('-O2', 1)), \
                 patch.object(sys, 'argv', [script, tmp, str(kit), str(out)]), contextlib.redirect_stdout(io.StringIO()):
                try: runpy.run_path(script, run_name='__main__')
                except SystemExit as e: assert e.code == error, e.code
                else: assert error is None

        fail = 'x0.c'
        build('compile failed')
        assert seen == [fail], seen
        fail = 'link'
        build('link failed')
        assert seen[-1] == 'native.c'
        build('link failed')
        assert not seen
        (d/'native.h').write_text('new')
        (d/'game.id').write_text('v2')
        fail = None
        build()
        assert (out/'game.so').read_text() == 'new'
        build()
        assert not seen
        (d/'game.id').write_text('v3')
        build()
        assert seen == ['native.c']
        out.rename(d/'game.previous')
        build()
        assert not seen and (out/'game.so').read_text() == 'new'

        # Official 0.7.0 bases are reusable only with their matching new keys.
        for key, old in [('ed4ea9002403e619', 'f9d66a74c5d7041d'), ('e722b5118f69f2f5', '661223b1386c9540'),
                         ('cdbb0fdf2c608e77', '0a031b449cb9d57e')]:
            (out/'inputs').unlink()
            (out/'made').write_text(f'{old} 0 {exe.stat().st_mtime_ns}\nv0')
            (d/'base.id').write_text(key)
            build()
            assert seen == ['native.c']
        os.utime(exe, ns=(1, 1))
        build()
        assert not seen
        (kit/'walk_window.symtab').write_text('changed')
        build()
        assert 'x0.c' in seen
        (d/'base.id').write_text('incompatible')
        build()
        assert 'x0.c' in seen
        (out/'base.o').unlink()
        (d/'game.id').write_text('v4')
        build()
        assert 'x0.c' in seen
        (out/'benchmark-both').touch()
        build()
        assert 'x0.c' in seen and not (out/'benchmark-both').exists()


def ids(platform, cc):
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)/'dev'
        for folder in ('inc', 'lib', 'libc', 'link', 'spv', 'usr', 'zig', 'src/port/x86', 'src/port/' + cc, '../tools/usr/bin'):
            (d/folder).mkdir(parents=True, exist_ok=True)
        for f in ('zig/zig', '../tools/usr/bin/clang', '../tools/usr/bin/ld.lld', 'src/port/' + cc + '/cc.py'):
            (d/f).touch()
        x = d/'src/port/x86'
        for f in ('x86c.py', 'hooks.txt', 'cpu.h', 'benchmark.py', 'tune.py', 'probe.c', 'win.c'):
            (x/f).touch()

        def keys():
            subprocess.run([port/'x86/build-ids.sh', platform, d], check=True)
            return (d/'base.id').read_text(), (d/'game.id').read_text()

        base, game = keys()
        for f in ('benchmark.py', 'tune.py', 'probe.c'): (x/f).write_text('new')
        assert keys() == (base, game)
        (x/'win.c').write_text('new')
        new_base, new_game = keys()
        assert new_base == base and new_game != game
        (x/'cpu.h').write_text('new')
        assert keys()[0] != base


check()
for platform, cc in [('android', 'android/tools'), ('ios', 'android/tools'), ('quest', 'x86/quest'), ('linux', 'linux/tools')]:
    ids(platform, cc)
print('Translation checks passed')
