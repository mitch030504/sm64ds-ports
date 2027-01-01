"""Interrupted Linux restores and Undo retain both save generations."""
import os, shutil, sys, tempfile, subprocess
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'linux'))
import saves, start


class Crash(BaseException): pass


with tempfile.TemporaryDirectory() as d:
    root = Path(d); kit = root/'kit'; kit.mkdir()
    real_rename = os.rename

    def reset(current='current', previous='previous', staged='incoming'):
        for name in ('save', 'save.new', 'save.before', 'save.put', 'save.undo'):
            shutil.rmtree(kit/name, ignore_errors=True)
        (kit/'save.read').unlink(missing_ok=True)
        for name, value in (('save', current), ('save.before', previous), ('save.new', staged)):
            if value is not None:
                (kit/name).mkdir(); (kit/name/'state').write_text(value)

    def state(name):
        p = kit/name/'state'
        return p.read_text() if p.exists() else None

    def fail_at(number, error):
        calls = 0
        def rename(a, b):
            nonlocal calls
            calls += 1
            if calls == number: raise error('injected rename failure')
            return real_rename(a, b)
        return rename

    def crashed(call, *args):
        with patch.object(os, 'rename', new=fail_at(call[0], Crash)):
            try: call[1](*args)
            except Crash: return
            raise AssertionError('injected crash did not happen')

    for number in (1, 2, 3, 4):                      # new -> put, before -> new, save -> before, put -> save
        reset(); crashed((number, saves.put), str(kit)); saves.recover(str(kit))
        if number == 1: assert (state('save'), state('save.before'), state('save.new')) == ('current', 'previous', 'incoming')
        else: assert (state('save'), state('save.before')) == ('incoming', 'current')
        assert not (kit/'save.put').exists() and not (kit/'save.undo').exists()

    for number in (1, 2, 3, 4):                      # an ordinary failure restores all three original directories
        reset()
        with patch.object(os, 'rename', new=fail_at(number, OSError)):
            try: saves.put(str(kit))
            except OSError: pass
            else: raise AssertionError('injected failure did not happen')
        assert (state('save'), state('save.before'), state('save.new')) == ('current', 'previous', 'incoming')
        assert not (kit/'save.put').exists()

    for number in (1, 2, 3):                         # save -> undo, before -> save, undo -> before
        reset(staged=None); crashed((number, saves.swap), str(kit)); saves.recover(str(kit))
        expected = ('current', 'previous') if number == 1 else ('previous', 'current')
        assert (state('save'), state('save.before')) == expected
        assert not (kit/'save.put').exists() and not (kit/'save.undo').exists()

    for number in (1, 2, 3):
        reset(staged=None)
        with patch.object(os, 'rename', new=fail_at(number, OSError)):
            try: saves.swap(str(kit))
            except OSError: pass
            else: raise AssertionError('injected failure did not happen')
        assert (state('save'), state('save.before')) == ('current', 'previous')
        assert not (kit/'save.undo').exists()

    reset(current=None, previous='previous', staged='current')       # old, ambiguous interrupted state: delete nothing
    try: saves.read(str(kit), str(root/'missing.zip'))
    except saves.Bad as e: assert 'ambiguous' in str(e)
    else: raise AssertionError('ambiguous recovery was guessed')
    assert not (kit/'save').exists() and state('save.before') == 'previous' and state('save.new') == 'current'
    reset(current='previous', previous=None, staged='current')       # the old Undo's final rename failed
    try: saves.read(str(kit), str(root/'missing.zip'))
    except saves.Bad as e: assert 'ambiguous' in str(e)
    else: raise AssertionError('stranded current save was treated as staging')
    assert state('save') == 'previous' and state('save.new') == 'current'

    reset(current='current', previous=None, staged='incoming'); (kit/'save.read').touch()
    saves.put(str(kit)); assert (state('save'), state('save.before')) == ('incoming', 'current')
    assert not (kit/'save.read').exists()

    reset(); saves.put(str(kit)); assert (state('save'), state('save.before')) == ('incoming', 'current')
    saves.swap(str(kit)); assert (state('save'), state('save.before')) == ('current', 'incoming')

    start.root = str(root)                              # Play/setup and the saves window use one root lock
    with start.lock():
        try:
            with saves.locked(str(kit)): pass
        except saves.Bad: pass
        else: raise AssertionError('concurrent saves operation')
    with saves.locked(str(kit)):
        try: start.lock()
        except start.Failed: pass
        else: raise AssertionError('concurrent setup or Play')

    # Use the real Play path with a stand-in that execs a second world.
    start.kit = str(kit)
    start.settings()
    ino = (kit/'sm64ds').stat().st_ino
    start.settings()
    assert ino == (kit/'sm64ds').stat().st_ino
    (root/'game').mkdir()
    runner = root/'game/walk_window'
    runner.write_text('#!/bin/sh\nexec cat\n')
    runner.chmod(0o755)
    cmd = [sys.executable, start.__file__, 'play']
    env = dict(os.environ, SM64DS_ROOT=d, SM64DS_LEVEL='1')
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env) as game:
        try:
            game.stdin.write(b'playing\n'); game.stdin.flush()
            assert game.stdout.readline() == b'playing\n'
            other = subprocess.run(cmd, input=b'', capture_output=True, timeout=3, env=env)
            assert other.returncode and b'already running' in other.stderr
            try:
                with saves.locked(str(kit)): pass
            except saves.Bad: pass
            else: raise AssertionError('backup during play')
        finally: game.communicate(timeout=3)
    with start.lock(): pass

print('Linux save recovery passed')
