"""Standalone policy, safety and first-run checks. No game files or GPU required."""
import io, os, subprocess, sys, tempfile, threading, time
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import benchmark as b
import tune


def c_check(source, *args):
    with tempfile.TemporaryDirectory() as d:
        src, exe = Path(d)/'check.c', Path(d)/'check'
        src.write_text(source)
        built = subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-I', str(Path(__file__).resolve().parents[1]),
                                str(src), '-o', str(exe), '-lm', '-pthread'], capture_output=True, text=True)
        assert built.returncode == 0, built.stderr
        run = subprocess.run([str(exe), *args], cwd=d, capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        return run


def device(hz, *, vr=False, capacity=999, gpu=1, ticks=30, ceiling=200, hot=False, changed=False, resized=False, menu=False, geometry=False):
    runs = []
    def sample(n, cfg, sec):
        scale = cfg['EyeScale' if vr else 'Resolution3D']
        runs.append((n, scale, sec))
        target = hz if cfg['FrameRate'] == 'display' else cfg['FrameRate']
        fps = min(target, capacity * (100 / scale)**2)
        if geometry and n == 21 and cfg.get('SmoothModels'): fps = 20
        if menu and n == 374 and cfg['MinigameHiRes']: fps = 12
        return dict(scenario=n, settings=cfg, percent=min(scale, ceiling), ticks=ticks,
                    screen_w=1920 if resized and n == 1 else 1200, screen_h=600,
                    moves=60, steps=90, actors=110, skipped=0, elapsed=sec, last=fps,
                    hz=60 if changed and n == 1 else hz, gpu=gpu, height=1080, fps=fps,
                    thermal=3 if hot and scale > 100 and sec == 30 else 0)
    cfg, _ = b.optimize(sample, {}, vr, lambda: 155)
    if cfg: assert runs[-1][2] == 30
    return cfg, runs


for rate in (59.94, 60, 90, 119.88, 120, 144, 165, 240, 360, 480):
    cfg, runs = device(rate, capacity=5000)
    assert cfg['Resolution3D'] == 200 and cfg['FrameRate'] == 'display'
    assert all((6, scale, 2) in runs for scale in (125, 150, 200))
    assert {0, 374, 1, 6, 9, 21} <= {n for n, scale, sec in runs if scale == 200}
cfg, runs = device(120, capacity=80)
assert cfg['Resolution3D'] == 100 and cfg['FrameRate'] == 60 and min(s for n,s,t in runs) == 100
assert device(120, ticks=24)[0] is None
assert device(60, capacity=38)[0]['Resolution3D'] == 75
assert device(90, vr=True, capacity=30)[0]['EyeScale'] == 50
assert device(120, gpu=0)[0]['Resolution3D'] == 100
assert device(120, ceiling=125)[0]['Resolution3D'] == 125
assert device(120, hot=True)[0]['Resolution3D'] == 100
assert device(120, changed=True)[0] is None
assert device(120, resized=True)[0] is None
assert device(60, geometry=True)[0]['SmoothModels'] == 0
menu_cfg, menu_runs = device(60, menu=True)
assert menu_cfg['MinigameHiRes'] == 0
failed = next(i for i, r in enumerate(menu_runs) if r[0] == 374)
assert menu_runs[failed+1][0] == 374
assert sorted(r[0] for r in menu_runs[-6:]) == [0, 1, 6, 9, 21, 374]
assert cfg['Aspect'] == 2 and cfg['ChatScale'] == 125 and cfg['MinimapScale'] == 1.25
with patch('builtins.open', return_value=io.StringIO('MemAvailable: 480000 kB')):
    assert tune.limit(16) == 1
assert device(60, capacity=4)[0] is None
a = [dict(result=i, seconds=1, compile=1) for i in range(3)]
fast = [dict(x, seconds=.9, compile=1.15) for x in a]
assert tune.select(a, fast) == '-O3'
for override in (dict(result=7), dict(seconds=.96)):
    assert tune.select(a, [*fast[:2], dict(fast[2], **override)]) == '-O2'
assert tune.select(a, [dict(x, compile=1.16) for x in fast]) == '-O2'
assert tune.select(a[:1], fast[:1]) == '-O2'
s = b.stats(dict(elapsed=1, steps=30, gaps=[10]*90+[100], hz=120, repeats=10), 6, {})
assert s['fps'] == s['app_fps'] == 91 and s['display_hz'] == 120 and s['display_source'] == 'reported display'
assert s['p99'] == s['app_p99'] == 100 and s['low'] == 10 and s['missed'] == 19
delayed = b.stats(dict(elapsed=1, steps=30, gaps=[20]*45+[200], hz=120, repeats=10), 6, {})
assert delayed['app_fps'] == 46 and delayed['app_p99'] == 200 and delayed['missed'] == 64
assert delayed['display_hz'] == s['display_hz'] == 120       # submission changed; display cadence did not
predicted = b.stats(dict(elapsed=1, steps=30, gaps=[10]*90, hz=90, repeats=0), 6, {}, True)
assert predicted['display_source'] == 'predicted OpenXR'
reported = dict(s, display_source='predicted OpenXR', cpu=1, between=1, gpu=2, gpu_samples=2, gpu_dropped=1, gpu_invalid=0,
                width=640, height=480, drops=0, repeats=10, skipped=0, thermal=0)
text = b.report(dict(recommended=None, current={}, hz=120, compiler={}, samples=[reported], vr=True))
assert 'VR benchmarking substitutes a panel for normal game layers' in text
assert 'predicted OpenXR cadence is not normal-play display validation' in text
assert 'App gap median' in text and 'display 120.00 Hz (predicted OpenXR)' in text and '1 dropped' in text

speed_check = r'''
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint64_t u64; typedef uint32_t u32;
static u64 clock_now;
u64 win_now(void) { return clock_now; }
u64 win_row_wait = 1;
void win_benchmark_end(void) {}
#define L8(at) 0
#define L32(at) 0
#define AT_me 0
#define AT_players 0
#define AT_actors 0
#include "speed.h"
int main(void)
{
    trial.active = 1;
    trial.start = trial.last = 10000;
    clock_now = 20000;
    bench_present(1, 0, 60, 2, 640, 480, 100, 1280, 720);
    clock_now = 30000;
    bench_present(0, 0, 60, 0, 0, 0, 0, 0, 0);
    clock_now = 45000;
    bench_present(1, 0, 60, 0, 640, 480, 100, 1280, 720);
    bench_gpu_sample(4, BENCH_GPU_OK);
    bench_gpu_sample(1000, BENCH_GPU_DROPPED);
    bench_gpu_sample(NAN, BENCH_GPU_OK);
    bench_gpu_sample(0, BENCH_GPU_INVALID);
    if (trial.frames != 2 || trial.repeats != 1 || trial.hz != 60) return 1;
    if (trial.gaps[0] != 1 || trial.gaps[1] != 2.5) return 2;   /* completion varies at stable display Hz */
    if (trial.gpu_n != 2 || trial.gpu != 6 || trial.gpu_dropped != 1 || trial.gpu_invalid != 2) return 3;
    trial_save(.004);
    char json[4096] = {0};
    FILE *f = fopen("sample.json", "r");
    if (!f) return 4;
    fread(json, 1, sizeof json - 1, f); fclose(f);
    if (!strstr(json, "\"gaps_metric\":\"application_completion\"")) return 5;
    if (!strstr(json, "\"hz_metric\":\"reported_display_or_predicted_openxr\"")) return 6;
    if (!strstr(json, "\"gpu_samples\":2,\"gpu_dropped\":1,\"gpu_invalid\":2")) return 7;
    if (!strstr(json, "\"gaps\":[1.0000,2.5000]")) return 8;
    return 0;
}
'''
c_check(speed_check)

coordinator_check = r'''
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
static int waits;
static pid_t fake_fork(void) { return 44; }
static pid_t fake_waitpid(pid_t pid, int *st, int options) { ++waits; *st = 7 << 8; return pid; }
#define fork fake_fork
#define waitpid fake_waitpid
#include "bench_play.h"
int main(int argc, char **argv)
{
    if (argc != 2 || setenv("SM64DS_KIT", argv[1], 1)) return 2;
    char marker[1024]; snprintf(marker, sizeof marker, "%s/../game/benchmark.json", argv[1]);
    benchmark("android", "/unused");
    if (waits != 1 || access(marker, F_OK)) return 3;
    benchmark("android", "/unused");
    if (waits != 1) return 4;                       /* a failure does not auto-retry */
    if (unlink(marker)) return 5;
    benchmark("android", "/unused");                /* deleting the marker remains a manual retry */
    if (waits != 2 || access(marker, F_OK)) return 6;
    return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    kit, game = Path(d)/'kit', Path(d)/'game'
    kit.mkdir(); game.mkdir()
    logged = c_check(coordinator_check, str(kit))
    assert 'coordinator exited 7' in logged.stderr
    assert b.read(game/'benchmark.json')['status'] == 'failed'

with tempfile.TemporaryDirectory() as d:
    root = Path(d)
    kit, game = root/'kit', root/'game'
    kit.mkdir(); game.mkdir()
    settings = kit/'settings.json'
    marker = game/'benchmark.json'
    b.write(settings, {'Volume': 12, 'SmoothMotion': 0, 'AntiAliasing': 0, 'FrameRate': 30, 'Account': 'private'})
    b.write(kit/'port-video.json', {'Resolution3D': 50, 'other': 7})
    before = settings.read_bytes()
    def play(env, folder, timeout):
        assert 'Account' not in b.read(folder/'settings.json')
        assert env['SM64DS_MODS'] == '0' and env['SM64DS_SAVE_PATH'] == 'Z:' + str(folder/'scratch.sav')
        assert folder != kit and 'SM64DS_ACCOUNT_API' not in env
        sec = float(env['SM64DS_BENCH'].split(',')[-1])
        b.write(folder/'sample.json', dict(elapsed=sec, steps=30*sec, gaps=[1000/60]*int(60*sec),
            hz=60, moves=25*sec, actors=100, skipped=0, repeats=0, height=720, gpu=2, cpu=8, between=3,
            percent=int(env['SM64DS_3D'])))
    def skip(env, folder, timeout): (folder/'skip').touch()
    def fail(*args): raise RuntimeError('No surface')
    for action, expected in ((skip, 'skipped'), (fail, 'failed'), (play, 'kept')):
        b.run(kit, game, False, action, lambda *args: 'keep')
        assert b.read(marker)['status'] == expected and settings.read_bytes() == before
        b.run(kit, game, False, lambda *_: sys.exit('startup loop'))
        marker.unlink()
    original = b.write
    def full(path, data):
        if path == settings: raise OSError('disk full')
        original(path, data)
    with patch.object(b, 'write', full):
        b.run(kit, game, False, play, lambda *args: 'apply')
    assert b.read(marker)['status'] == 'failed' and b.resolution(kit, False) == 50
    assert settings.read_bytes() == before and b.read(kit/'port-video.json')['other'] == 7
    marker.unlink()
    b.run(kit, game, False, play, lambda *args: 'apply')
    assert b.read(marker)['status'] == 'applied' and 'private' not in marker.read_text()
    assert b.read(settings)['Volume'] == 12 and b.read(settings)['Account'] == 'private'
    assert b.read(settings)['SmoothMotion'] == 1 and b.read(settings)['FrameRate'] == 'display'
    assert b.resolution(kit, False) == 200 and b.read(kit/'port-video.json')['other'] == 7
    for action in ('again', 'both'):
        if marker.exists(): marker.unlink()
        b.run(kit, game, False, play, lambda *args: action)
        assert not marker.exists() and (game/'benchmark-both').exists() == (action == 'both')
    marker.unlink(missing_ok=True)
    def stuck(env):                                       # iPhone: a trial that never gets to its scene ends by itself
        folder = Path(dict(v.split(b'=', 1) for v in env.split(b'\0') if v)[b'SM64DS_BENCH_DIR'].decode())
        for _ in range(500):
            if (folder / 'skip').exists(): return
            time.sleep(.01)
        raise AssertionError('no time limit')
    timer = threading.Timer
    with patch('threading.Timer', lambda seconds, f: timer(seconds / 1000, f)): b.iphone(kit, game, stuck)
    assert b.read(marker)['status'] == 'skipped'
    class CC: jobs = 1
    with patch.object(tune, 'measure', side_effect=KeyboardInterrupt):
        try: tune.tune(CC, d, 'build', [])
        except KeyboardInterrupt: pass
    assert tune.tune(CC, d, 'build', []) == ('-O2', 1)
    with patch.object(tune, 'measure', return_value=dict(opt='-O3', jobs=1)) as m:
        assert tune.tune(CC, d, 'upgrade', []) == ('-O3', 1)
        assert tune.tune(CC, d, 'upgrade', []) == ('-O3', 1)
        assert m.call_count == 1
    # A slow external compiler must not hold setup past the trial deadline.
    class Slow:
        x86 = d
        clang = [sys.executable, '-c', 'import time; time.sleep(5)']
        run = staticmethod(subprocess.check_call)
    (root/'x000.c').write_text('int x;')
    try: tune.measure(Slow, d, d, [], 1, budget=.1)
    except subprocess.TimeoutExpired: pass
    else: raise AssertionError('compiler timeout ignored')

    # In-process iOS calls cannot be interrupted, but their completion is a scheduling boundary.
    class Sync:
        x86 = d
        clang = []
        calls = []
        now = [0.]
        expire = ''
        @classmethod
        def run(cls, args):
            cls.calls.append('compile')
            cls.now[0] += .01
            if cls.expire == 'compile': cls.now[0] = 2
        @classmethod
        def library(cls, *args):
            cls.calls.append('link')
            if cls.expire == 'link': cls.now[0] = 2
        @classmethod
        def open_probe(cls, *args):
            cls.calls.append('open')
            raise AssertionError('stage scheduled after deadline')
    for stage, expected in (('compile', ['compile']),
                            ('link', ['compile', 'compile', 'compile', 'link'])):
        Sync.calls, Sync.expire, Sync.now[0] = [], stage, 0
        with patch.object(tune.time, 'monotonic', lambda: Sync.now[0]):
            try: tune.measure(Sync, d, d, [], 1, budget=1)
            except TimeoutError: pass
            else: raise AssertionError('synchronous %s deadline ignored' % stage)
        assert Sync.calls == expected and 'open' not in Sync.calls

    class Cached:
        x86 = zig = d
        clang = []
        sources = set()
        @staticmethod
        def run(args, timeout):
            if args[-3].endswith('probe.c'): raise StopIteration
            assert Path(args[-3]).read_text() == 'int x;'
            assert args[-3] not in Cached.sources
            Cached.sources.add(args[-3])
    try: tune.measure(Cached, d, d, [], 2)
    except StopIteration: pass
    assert len(Cached.sources) == 7
print('Benchmark checks passed')
