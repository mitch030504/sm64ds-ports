"""Shared first-play policy. One ordinary, paced game per sample, with a private kit."""
import json, math, os, sys, tempfile, time
from pathlib import Path

VERSION = 1
NAMES = {0: 'Title and menus', 374: 'Dual-screen minigame', 1: 'Outdoor traversal',
         6: 'Actors and geometry', 9: 'Effects', 21: 'Rapid camera'}
OPTIONS = {
    'FrameRate': 'Game pacing', 'Refresh': 'Active display or OpenXR runtime (Hz)', 'VSync': 'FIFO or headset compositor',
    'StartFullscreen': 'Desktop window only', 'Aspect': 'Display shape', 'RenderScale': '2D and menu scale, -1 automatic',
    'Resolution3D': 'Flat 3D scale (%)', 'EyeScale': 'Headset eyes only (%)',
    'Renderer': 'Port uses Vulkan only', 'GraphicsChip': 'Selected by platform Vulkan driver',
    'CardGeometry': 'CPU model transforms in this port', 'PresentBackend': 'Native compositor only',
    'AntiAliasing': '4x MSAA where available', 'SmoothModels': 'Model detail', 'TextureFilter': 'Texture sampling',
    'PresentFilter': 'Flat 2D scaling, headset uses compositor', 'DrawDistance': 'World detail', 'HdTextures': 'Keep installed texture preference',
    'Effects': 'No independent particle quality control', 'SmoothMotion': 'Intermediate frames',
    'HdHudArt': 'HUD artwork', 'HdMenusArt': 'Menu artwork', 'ImprovedMinimap': 'Map detail',
    'MinimapScale': 'Map size', 'HudPlacement': 'Layout follows the game and screen',
    'ChatScale': 'Chat size', 'OneScreenMenus': 'Menu layout', 'SaveMenuOnTop': 'Launcher controlled',
    'MinigameHiRes': 'Minigame detail', 'MinigameUpscale': 'Minigame scaling',
    'MinigameGap': 'Screen spacing', 'GaplessMinigames': 'Continuous picture', 'GapFillMode': 'Gap treatment',
    'GapColor': 'Gap colour', 'GapPeek': 'Gap visibility', 'MovingBackground': 'Launcher only, kept as chosen',
    'SecondScreen': 'Android external display, kept as chosen', 'Foveation': 'OpenXR extension and hardware',
    'DynamicResolution': 'Automatic in VR during play',
}


def read(path):
    try:
        with path.open(encoding='utf-8-sig') as f: return json.load(f)
    except FileNotFoundError: return {}


def write(path, data):
    tmp = path.with_suffix('.tmp')
    with tmp.open('w') as f: json.dump(data, f, indent=2, allow_nan=False)
    os.replace(tmp, path)


def stats(raw, scenario, config, vr=False):
    gaps = raw.pop('gaps')
    elapsed = raw['elapsed']
    if not gaps or elapsed <= 0 or raw['hz'] <= 0: raise ValueError('No application samples')
    # Charge a final stall to the last fresh frame even if nothing else was presented.
    tail = elapsed * 1000 - sum(gaps)
    if tail > 1500 / raw['hz']: gaps[-1] += tail
    ordered = sorted(gaps)
    count = len(gaps)
    def percentile(p): return ordered[math.ceil(count * p) - 1]
    def fps(xs): return 1000 * len(xs) / max(.001, sum(xs))
    tenth = max(1, count // 10)
    app = dict(median=percentile(.5), p95=percentile(.95), p99=percentile(.99),
               low=fps(ordered[-math.ceil(count / 100):]), first=fps(gaps[:tenth]), last=fps(gaps[-tenth:]))
    result = dict(raw, scenario=scenario, settings=config, fps=count / elapsed, app_fps=count / elapsed,
                  display_hz=raw['hz'], display_source='predicted OpenXR' if vr else 'reported display',
                  ticks=raw['steps'] / elapsed,
                  missed=max(0, round(elapsed * raw['hz']) - count - raw['repeats']))
    for name, value in app.items():
        result[name] = result['app_' + name] = value   # the old names retain their application-gap meaning
    return result


def stable(s, target, vr):
    scene = s['scenario'] in (0, 374)
    need = min(target, 60) if scene else target
    scale = s['settings']['EyeScale' if vr else 'Resolution3D']
    if not scene and (s['percent'] != scale or s['moves'] < .25 * s['steps'] or not s['actors']): return False
    if not scene and scale > 100 and (not s['gpu'] or s['gpu'] * target > 1000): return False
    return (s['ticks'] >= 29.4 and s['fps'] >= .98 * need and
            s['skipped'] <= .02 * s['steps'] and s.get('thermal', 0) < 3 and
            (s['elapsed'] < 10 or s['last'] >= .98 * need))


def optimize(sample, current, vr, remaining):
    key = 'EyeScale' if vr else 'Resolution3D'
    cfg = {k: current[k] for k in OPTIONS if k in current}
    cfg.update({key: 100}, FrameRate='display', SmoothMotion=1, RenderScale=3, Renderer=1,
               DrawDistance=10000, MinigameHiRes=1, MinigameUpscale=1)
    if not vr:
        cfg.update(StartFullscreen=True, AntiAliasing=1, VSync=1, SmoothModels=1, TextureFilter=2)
        cfg.setdefault('PresentFilter', 2)
    cfg.setdefault('ImprovedMinimap', True)
    cfg.setdefault('HdHudArt', True)
    cfg.setdefault('HdMenusArt', True)
    def check(c): return sample(6, c, 2)
    first = check(cfg)
    hz = first['hz']
    target = hz
    # XR swapchain dimensions change at every eye scale.
    def screen(s): return (None, None) if vr else (s.get('screen_w'), s.get('screen_h'))
    w, h = screen(first)
    if not vr and w and h:
        shape = round(min(max(w / h, 4 / 3), 4), 7)
        # Recheck at the actual display shape. Never relabel the first sample.
        size = 125 if h < 720 else 100
        fitted = dict(cfg, Aspect=shape, ChatScale=max(size, cfg.get('ChatScale', 100)),
                      MinimapScale=max(size / 100, cfg.get('MinimapScale', 1)))
        if fitted != cfg:
            cfg = fitted
            if stable(first, min(hz, 60), False): first = check(fitted)
    def passes(s):
        return screen(s) == (w, h) and stable(s, target, vr) and abs(s['hz'] - hz) < max(.6, hz * .01)
    verified = []
    def native(s):
        return not vr and s['percent'] >= 100 and s['fps'] >= .98 * 60 and s['ticks'] >= 29.4
    native60 = native(first)
    def qualify(c, s):
        nonlocal native60
        native60 |= native(s)
        if not passes(s): return False
        verified.append(c)
        return True

    lighter = dict(cfg, SmoothModels=0, DrawDistance=100, RenderScale=2)
    if not vr: lighter.update(AntiAliasing=0, TextureFilter=0)
    if first['settings'] != cfg or not qualify(cfg, first):
        low = check(lighter)
        if qualify(lighter, low):
            # Restore costly settings one at a time. Never combine unverified wins.
            for k in ('DrawDistance', 'AntiAliasing', 'SmoothModels', 'TextureFilter', 'RenderScale'):
                if k not in cfg or cfg[k] == lighter.get(k) or remaining() < 96: continue
                candidate = dict(lighter, **{k: cfg[k]})
                if qualify(candidate, check(candidate)): lighter = candidate
        elif not vr and native60 and hz > 60:
            target = 60
            for c in (cfg, lighter):
                candidate = dict(c, FrameRate=60)
                if qualify(candidate, check(candidate)): break
        elif vr or not native60:
            costs = {100: low['gpu']}
            for scale in (75, 50):
                candidate = dict(lighter, **{key: scale})
                test = check(candidate)
                costs[scale] = test['gpu']
                if qualify(candidate, test): break
                if not vr and stable(test, 60, False):
                    target = 60
                    candidate = dict(candidate, FrameRate=60)
                    if qualify(candidate, check(candidate)): break
            if not verified and not vr:
                target = 30
                for scale in (100, 75, 50):
                    if scale != 50 and costs.get(scale, 0) > 1000 / target: continue
                    candidate = dict(lighter, Resolution3D=scale, FrameRate=30, SmoothMotion=0)
                    if qualify(candidate, check(candidate)): break
    if not verified: return None, hz
    best = verified[-1]
    if remaining() > 98:
        larger = dict(best, RenderScale=max(5, min(8, round((h or first['height']) / 192))))
        if passes(sample(0, larger, 2)) and qualify(larger, check(larger)): best = larger
    if best[key] == 100 and target == hz and first['gpu']:
        for scale in (125, 150, 200):
            if remaining() < 78: break
            candidate = dict(best, **{key: scale})
            if not qualify(candidate, check(candidate)): break
    # Each new process has to load the level and warm up before the timed part.
    scenarios = [21, 1, 9, 0, 374, 6]
    while verified and remaining() >= 61:
        cfg = verified.pop()
        for scenario in scenarios:
            seconds = 30 if scenario == 6 else 2 if scenario in (0, 374) else 3
            if remaining() < (36 if scenario == 6 else 40): return None, hz
            if not passes(sample(scenario, cfg, seconds)): break
        else: return cfg, hz
        if scenario != 6:  # Fail cheaply on the last bottleneck. Always finish with the long trial.
            scenarios.remove(scenario)
            scenarios.insert(0, scenario)
        if not verified and scenario in (0, 374) and remaining() > 68 and cfg['RenderScale'] > 1:
            simpler = dict(cfg, RenderScale=1, MinigameUpscale=0, MinigameHiRes=0)
            verified.append(simpler)
        if not verified and cfg.get('SmoothModels') and remaining() > 70:
            simpler = dict(lighter, FrameRate=cfg['FrameRate'])
            qualify(simpler, check(simpler))
        if not verified and not vr and native60 and target > 60 and remaining() > 70:
            target = 60
            capped = dict(cfg, FrameRate=60, Resolution3D=100)
            qualify(capped, check(capped))
        if not verified and 50 < cfg[key] <= 100 and (vr or not native60):
            smaller = dict(cfg, **{key: 75 if cfg[key] >= 100 else 50})
            if remaining() > 70: qualify(smaller, check(smaller))
    return None, hz


def route(n, seconds, config, folder):
    scene = n in (0, 374)
    warmup = {6: 160, 9: 125}.get(n, 90)
    env = dict(SM64DS_BENCH='%d,%d,%g' % (scene, warmup, seconds),
               SM64DS_BENCH_DIR=str(folder), SM64DS_ASSET_ROOT='Z:' + str(folder),
               SM64DS_SAVE_PATH='Z:' + str(folder / 'scratch.sav'), SM64DS_VOLUME='0', SM64DS_MODS='0',
               SM64DS_NO_DIALOG='1', SM64DS_FRAME_RATE_MAX='2000', SM64DS_3D=str(config.get('Resolution3D', 100)),
               SM64DS_EYE_SCALE=str(config.get('EyeScale', 100)))
    if n == 374: env.update(SM64DS_SCENE='374', SM64DS_SCENE_WINDOW='1')
    if not scene:
        env.update(SM64DS_LEVEL=str(n), SM64DS_HOST_PAD=','.join('1000@%d-%d' % (i, i+5) for i in range(25, 1150, 35)),
                   SM64DS_STICK_SCRIPT=','.join('%d-%d:%d:%d' % (70+i*60, 129+i*60, x, y)
                     for i, (x, y) in enumerate([(0, 32000), (32000, 0), (-20000, 26000), (0, -32000), (-32000, 0)] * 4)),
                   SM64DS_RSTICK_SCRIPT=','.join('%d-%d:%d:0' % (95+i*40, 134+i*40, (-1)**i * (32000 if n == 21 else 19000)) for i in range(26)))
    return env


def report(result):
    cfg, old, hz = result['recommended'], result['current'], result['hz']
    cc = result['compiler']
    lines = ['Compiler %s, %s workers' % (cc['opt'], cc['jobs']) if cc else 'Compiler results unavailable']
    if cc.get('unavailable') or cc.get('interrupted'): lines.append('Compiler trial incomplete. Using safe defaults.')
    if cfg:
        target = cfg['FrameRate'] if cfg['FrameRate'] != 'display' else hz
        if result.get('vr'):
            lines.append('Benchmark panel passed with a %.1f FPS application target; OpenXR predicted %.2f Hz' % (target, hz))
        else:
            lines.append('Benchmark passed with a %.1f FPS application target on a reported %.2f Hz display' % (target, hz))
        if target < hz: lines.append('Lower frame rate to keep simulation at full speed.')
        if min(cfg.get('Resolution3D', 100), cfg.get('EyeScale', 100)) < 100:
            lines.append('Reduced 3D detail to keep frame delivery stable.')
    else:
        source = 'predicted OpenXR' if result.get('vr') else 'reported display'
        lines.append('No complete configuration passed at %.2f Hz %s cadence. Keeping your settings.' % (hz, source))
    lines.append('Application gaps measure completion; display Hz is reported, or predicted for OpenXR, not a scanout measurement.')
    if result.get('vr'):
        lines.append('VR benchmarking substitutes a panel for normal game layers; predicted OpenXR cadence is not normal-play display validation.')
    for s in result['samples']:
        if cfg and s['settings'] != cfg: continue
        source = s.get('display_source', 'predicted OpenXR' if result.get('vr') else 'reported display')
        lines.append('%s  app %.1f FPS  display %.2f Hz (%s)  %.1f ticks/s  app 1%% low %.1f' %
                     (NAMES[s['scenario']], s['fps'], s.get('display_hz', s['hz']), source, s['ticks'], s['low']))
    if result['samples']:
        s = result['samples'][-1]
        gpu = '%.2f ms' % s['gpu'] if s['gpu'] else 'unavailable'
        if 'gpu_samples' in s:
            gpu += ' [%d samples, %d dropped, %d invalid]' % (s['gpu_samples'], s.get('gpu_dropped', 0), s.get('gpu_invalid', 0))
        lines += ['CPU %.2f ms  Interpolation %.2f ms  GPU %s' % (s['cpu'], s['between'], gpu),
                  'App gap median %.1f ms  P95 %.1f  P99 %.1f  Missed display deadlines %d' % (s['median'], s['p95'], s['p99'], s['missed']),
                  '%d x %d   Drops %d  Repeats %d  Skipped %d' % (s.get('width', 0), s['height'], s.get('drops', 0), s['repeats'], s['skipped']),
                  'Start %.1f app FPS  End %.1f app FPS' % (s['first'], s['last']),
                  'Limit: ' + ('thermal' if s.get('thermal', 0) >= 3 else 'simulation' if s['ticks'] < 29.4 else 'GPU' if s['gpu'] * hz > 950 else 'display or pacing')]
    lines.append('Current -> recommended')
    for k, why in OPTIONS.items():
        a = round(hz, 2) if k == 'Refresh' else old.get(k, 'default')
        lines.append('%s  %s -> %s  (%s)' % (k, a, (cfg or {}).get(k, a), why))
    return '\n'.join(lines)


def run(kit, game, vr, play, display=None):
    kit, game = Path(kit), Path(game)
    path = game / 'benchmark.json'
    try:
        with path.open('x') as f: json.dump(dict(version=VERSION, status='interrupted'), f)
    except FileExistsError: return
    settings = kit / 'settings.json'
    key = 'EyeScale' if vr else 'Resolution3D'
    old = read(settings)
    old = {k: old[k] for k in OPTIONS if k in old and isinstance(old[k], (int, float, str))}
    old[key] = resolution(kit, vr)
    result = dict(version=VERSION, compiler=read(game / 'compiler.json'), samples=[], current=old, vr=vr)
    start = time.monotonic()
    def left(): return 145 - (time.monotonic() - start)
    with tempfile.TemporaryDirectory(dir=game) as tmp:
        folder = Path(tmp)
        for name in ('build', 'extracted', 'hd_ui', 'music', 'romdata.manifest', 'version.json'):
            if (kit / name).exists(): (folder / name).symlink_to(kit / name)
        def sample(n, cfg, sec):
            if left() < sec: raise TimeoutError('Benchmark budget exhausted')
            write(folder / 'settings.json', cfg)
            label = 'Validating' if sec >= 30 else 'Testing'
            eta = min(left(), 37) if sec >= 30 else left()
            label += ' %s at %s%%\n%d%% complete, about %d s left' % (NAMES[n], cfg[key], 100 - eta*100/145, eta)
            if result['compiler']:
                label += '\nCompiler %s, %d workers' % (result['compiler']['opt'], result['compiler']['jobs'])
            if result['samples']: label += '\nLast sample %.1f app FPS' % result['samples'][-1]['fps']
            (folder / 'progress').write_text(label)
            raw = folder / 'sample.json'
            if raw.exists(): raw.unlink()
            launched = time.monotonic()
            play(route(n, sec, cfg, folder), folder, min(left() + 5, sec + 22))
            wall = time.monotonic() - launched
            if (folder / 'skip').exists(): raise InterruptedError()
            if not result['samples'] and (folder / 'legacy-3d').exists() and not (kit / 'port-video.json').exists():
                old[key] = int((folder / 'legacy-3d').read_text())
            s = stats(read(raw), n, cfg, vr)
            s['launch_exit_s'] = max(0, wall - s['elapsed'] - s.get('warmup_s', 0))
            if (folder / 'thermal').exists(): s['thermal'] = int((folder / 'thermal').read_text())
            if s['elapsed'] < sec - .1: raise ValueError('Short sample')
            result['samples'].append(s)
            write(path, dict(result, status='testing'))
            return s
        try:
            cfg, hz = optimize(sample, old, vr, left)
            result.update(recommended=cfg, hz=hz, status='ready')
            write(path, result)
            text = report(result)
            if display: answer = display(text, bool(cfg))
            else:
                (folder / 'report').write_text(text)
                (folder / 'progress').write_text('Results')
                play(route(0, 180, cfg or old, folder), folder, 200)
                answer = (folder / 'choice').read_text().strip()
            if answer == 'apply' and cfg:
                latest = read(settings)
                latest.update({k:v for k,v in cfg.items() if k != key and v != old.get(k)})
                video = kit / 'port-video.json'
                previous = read(video) if video.exists() else None
                write(video, {**(previous or {}), key: cfg[key]})
                try: write(settings, latest)
                except (OSError, ValueError):
                    if previous is None: video.unlink()
                    else: write(video, previous)
                    raise
                result['status'] = 'applied'
            elif answer in ('again', 'both'):
                if answer == 'both': (game / 'benchmark-both').touch()
                path.unlink()
                return
            else: result['status'] = 'kept'
        except InterruptedError: result['status'] = 'skipped'
        except (OSError, KeyError, ValueError, RuntimeError) as e:
            result.update(status='failed', reason=str(e))
        write(path, result)


def resolution(kit, vr):
    value = read(Path(kit) / 'port-video.json').get('EyeScale' if vr else 'Resolution3D', 100)
    return value if value in (50, 75, 100, 125, 150, 200) else 100


def desktop():
    import tkinter as tk
    from tkinter import ttk
    w = tk.Tk(className='sm64ds-ports')
    w.title('Game performance')
    w.attributes('-fullscreen', True)
    w.attributes('-topmost', True)
    page = ttk.Frame(w, padding=18)
    page.place(relx=.5, rely=.5, anchor='center')
    label = ttk.Label(page, text='Testing graphics', justify='center', font=('TkDefaultFont', 16))
    label.pack(pady=12)
    buttons = ttk.Frame(page)
    buttons.pack(side='bottom')
    answer = tk.StringVar()
    def choose(a): answer.set(a)
    w.protocol('WM_DELETE_WINDOW', lambda: choose('skip'))
    def button(title, action):
        ttk.Button(buttons, text=title, command=lambda: choose(action)).pack(side='left', padx=4)
    button('Skip', 'skip')
    def progress(folder):
        label.configure(text=(folder / 'progress').read_text())
        w.lift()
        w.update()
        if answer.get(): (folder / 'skip').touch()
    def show(text, ok):
        label.configure(text='Performance results')
        box = tk.Text(page, wrap='word', width=82, height=max(6, min(32, (w.winfo_screenheight()-180)//20)))
        box.insert('1.0', text)
        box.configure(state='disabled')
        box.pack(pady=10)
        for b in buttons.winfo_children(): b.destroy()
        if ok: button('Apply recommended settings', 'apply')
        button('Keep mine', 'keep')
        button('Run benchmark again', 'again')
        button('Rebuild and retest', 'both')
        w.wait_variable(answer)
        return answer.get()
    return w, progress, show


def launch(platform, kit, game, exe):
    import subprocess
    mobile = platform in ('android', 'quest')
    vr = platform in ('frame', 'quest')
    if (Path(game) / 'benchmark.json').exists(): return
    window = show = None
    if platform == 'linux': window, progress, show = desktop()
    # Only the IPC directory and display/runtime variables cross this boundary.
    base = {k:v for k,v in os.environ.items() if not k.startswith(('SM64', 'PORT_', 'X86_', 'DOTNET_'))}
    for k in ('SM64DS_SCREEN', 'SM64DS_SCREEN_HZ'):
        if k in os.environ: base[k] = os.environ[k]
    def play(env, folder, timeout):
        command = [exe] if mobile else [exe, game, str(folder)]
        with subprocess.Popen(command, env={**base, **env}, cwd=folder, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL) as p:
            deadline = time.monotonic() + timeout
            try:
                while p.poll() is None:
                    if window: progress(folder)
                    if time.monotonic() > deadline: raise TimeoutError('Game did not finish')
                    time.sleep(.15)
            finally:
                if p.poll() is None: p.kill()
            if p.returncode and not (folder / 'skip').exists(): raise RuntimeError('Workload stopped with exit status %d' % p.returncode)
    try: run(kit, game, vr, play, show)
    finally:
        if window: window.destroy()


if __name__ == '__main__':
    launch(*sys.argv[1:])


def iphone(kit, game, play):
    import threading
    def one(env, folder, timeout):
        late = threading.Timer(timeout, (folder / 'skip').touch)     # no process to end here: the game looks for this file at every step
        late.start()
        try: play(b''.join(os.fsencode(k + '=' + v) + b'\0' for k, v in env.items()) + b'\0')
        finally: late.cancel()
    run(kit, game, False, one)
