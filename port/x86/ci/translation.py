"""Resumption and first-error behavior with a synthetic compiler. No game or SDK."""
import contextlib, io, runpy, sys, tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

port = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(port / 'x86'))
import tune


def check(platform):
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        kit, out = d/'kit', d/'game'
        kit.mkdir()
        (kit/'walk_window.exe').touch()
        (d/'base.id').write_text('base')
        (d/'game.id').write_text('v1')
        (d/'native.c').write_text('#include "native.h"')
        (d/'native.h').write_text('old')
        if platform == 'x86/quest':
            for folder in ('quest', 'host_frame', 'host_linux', 'host_common'): (d/folder).mkdir()
            for name in ('cpu win win_file win_net win_ui mods host vr_game quest/sound quest/clip '
                         'host_frame/vr host_frame/vr_view host_frame/moves host_frame/gx_vk host_frame/xr '
                         'host_frame/keys host_linux/port_sdl host_common/testaid').split():
                (d/(name + '.c')).touch()
        seen = []

        def run(args):
            if args[0] == sys.executable:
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
        script = str(port / platform / 'translate.py')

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
        if platform == 'x86/quest': return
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


check('android/tools')
check('x86/quest')
print('Translation checks passed')
