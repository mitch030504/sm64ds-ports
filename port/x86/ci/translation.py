"""Resumption and first-error behavior with a synthetic compiler. No game or SDK."""
import contextlib, io, json, os, runpy, subprocess, sys, tempfile, time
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
                for name in ('image.bin', 'hooks.h', 'funcs.h'): (Path(args[-3])/name).touch()
                for i in range(8): (Path(args[-3])/f'x{i}.c').write_text('unit')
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
            if fail == 'final-link': raise SystemExit('final link failed')
            Path(target).write_text(Path(objs[-1]).read_text())

        cc = SimpleNamespace(BASE=[], GAME=[], clang=['cc'], dev=tmp, jobs=1, lib=tmp, link=link,
                             native=tmp, room=lambda: 9999, run=run, src=tmp, x86=tmp, w=tmp,
                             FILES=[str(d/'native.c')])
        script = str(port / 'android/tools/translate.py')

        workers = []
        compile_all, real_tune, real_limit = tune.compile_all, tune.tune, tune.limit

        def recording_compile_all(todo, builder, jobs):
            workers.append(jobs)
            return compile_all(todo, builder, jobs)

        def profile_tune(cc, part, key, flags, trial=True):
            if trial: assert Path(getattr(cc, 'tmp', part)) == (d/'game.new' if 'SM64DS_WORK' in os.environ else Path(part))
            if Path(part) != out: return '-O2', 1
            return real_tune(cc, part, key, flags, trial)

        def build(error=None, cap=None):
            seen.clear(); workers.clear()
            with patch.dict(sys.modules, cc=cc), patch.object(tune, 'tune', side_effect=profile_tune), \
                 patch.object(tune, 'compile_all', recording_compile_all), \
                 patch.object(tune, 'measure', side_effect=AssertionError('unexpected compiler trial')), \
                 patch.object(tune, 'limit', side_effect=lambda n: cap or real_limit(n)), \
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
        # A builder update retires only the DLL cache, even on a warm launch.
        (d/'mod.id').write_text('builder1')
        build()
        cache = out/'mods'
        cache.mkdir()
        (cache/'mod.so').touch()
        build()
        assert not seen and (cache/'mod.so').is_file()
        (d/'mod.id').write_text('builder2')
        build()
        assert not seen and not cache.exists()
        (d/'game.id').write_text('v3')
        fail = 'final-link'
        build('final link failed')
        assert seen == ['native.c'] and (out/'game.so').read_text() == 'new'
        build('final link failed')
        assert not seen
        (d/'native.h').write_text('newer')
        (d/'game.id').write_text('v4')
        build('final link failed')
        assert seen == ['native.c'] and (out/'game.so').read_text() == 'new'
        assert (out/'made').read_text().splitlines()[1] == 'v2'
        fail = None
        build()
        assert not seen and (out/'game.so').read_text() == 'newer'
        out.rename(d/'game.previous')
        build()
        assert not seen and (out/'game.so').read_text() == 'newer'

        # Relink uses only a compatible saved profile and the current worker cap.
        cc.jobs = 6
        base = (out/'made').read_text().splitlines()[0]
        profile = dict(version=1, build=base, opt='-O2', jobs=1)
        (out/'compiler.json').write_text(json.dumps(profile))
        (d/'game.id').write_text('v5')
        build(cap=3)
        assert workers == [1], workers
        profile['jobs'] = 6
        (out/'compiler.json').write_text(json.dumps(profile))
        (d/'game.id').write_text('v6')
        build(cap=2)
        assert workers == [2], workers
        profile.update(build='incompatible', jobs=1)
        (out/'compiler.json').write_text(json.dumps(profile))
        (d/'game.id').write_text('v7')
        build(cap=2)
        assert workers == [2], workers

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
        # Restore the timestamp after a same-size modification.
        sym = kit/'walk_window.symtab'
        stamp = sym.stat().st_mtime_ns
        sym.write_text('mutated')
        os.utime(sym, ns=(stamp, stamp))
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

        # On an SD card or USB drive: only the finished game comes to the phone.
        drive = d/'drive'
        drive.mkdir()
        (d/'game.part').mkdir()
        (d/'base.id').write_text('drive')
        was = (out/'made').read_text()
        with patch.dict(os.environ, SM64DS_WORK=str(drive)):
            fail = 'link'
            build('link failed')
            assert 'x0.c' in seen and (drive/'game.part/obj').is_dir() and not (d/'game.part').exists()
            assert (out/'made').read_text() == was and (out/'game.so').is_file()
            fail = None
            with patch('shutil.copyfile', side_effect=OSError('unplugged')):
                try: build()
                except OSError as e: assert str(e) == 'unplugged'
                else: raise AssertionError('the copy did not fail')
            assert not seen and (out/'made').read_text() == was
            build()                                                # only the copy is done again
            assert not seen and (out/'made').read_text().startswith('drive ')
            assert all((out/n).is_file() for n in ('game.so', 'base.o', 'image.bin', 'inputs'))
            assert not list(drive.iterdir()) and not (d/'game.new').exists()
            (d/'game.id').write_text('v5')
            build()                                                # a relink stays on the phone
            assert seen == ['native.c'] and not list(drive.iterdir())


def unplugged():
    """The translator fails while a helper still has much to hand over: it must end, not wait."""
    script = (port/'android/tools/translate.py').read_text()
    ends = next(l for l in script.splitlines() if l.startswith('ENDS = '))[7:]
    with tempfile.TemporaryDirectory() as tmp:
        f = Path(tmp)/'fake.py'
        f.write_text("""import multiprocessing as mp, sys
if __name__ == '__main__':
    assert sys.argv[1:] == ['kit', 'out']
    r, w = mp.Pipe(False)
    mp.get_context('fork').Process(target=lambda: w.send('x' * (1 << 22))).start()
    raise OSError('unplugged')
""")
        r = subprocess.run([sys.executable, '-c', json.loads(ends), str(f), 'kit', 'out'], capture_output=True, text=True, timeout=20)
        assert r.returncode == 1 and 'unplugged' in r.stderr, r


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


def mod(script):
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        calls = []
        def run(args):
            if args[0] == sys.executable:
                with (Path(args[3])/'image.bin').open('wb') as f: f.truncate(0x400001)
                for i in range(24): (Path(args[3])/f'x{i:02}.c').touch()
            else:
                name = Path(args[-3]).name
                calls.append(name)
                if name == 'x00.c': time.sleep(.15)
                if name == 'x01.c': raise SystemExit('compile failed')
        def link(*args): raise AssertionError('unexpected link')
        cc = SimpleNamespace(GAME=[], clang=['cc'], jobs=2, x86=str(port/'x86'), run=run, link=link)
        dll = d/'test.dll'
        dll.touch()
        for mode, error in [('dll', 'the mod is too large'), ('live', 'compile failed')]:
            args = [str(script), mode, 'kit', str(d/'game'), str(dll), str(d/'out.so')]
            with patch.dict(sys.modules, cc=cc), patch.object(sys, 'argv', args):
                try: runpy.run_path(str(script))
                except SystemExit as e: assert e.code == error
                else: raise AssertionError('unexpected success')
            assert sorted(calls) == ([] if mode == 'dll' else ['x00.c', 'x01.c'])


check()
unplugged()
for script in ('android/tools/mod.py', 'x86/quest/mod.py'): mod(port/script)
for platform, cc in [('android', 'android/tools'), ('ios', 'android/tools'), ('quest', 'x86/quest'), ('linux', 'linux/tools')]:
    ids(platform, cc)
print('Translation checks passed')
