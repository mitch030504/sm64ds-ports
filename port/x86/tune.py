"""One local compiler trial per translation. Never change the game's ABI or FP flags."""
import json, os, sys, tempfile, time
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from statistics import median


def compile_all(todo, build, jobs):
    # Submit only work that can start now. A failed compiler stops the queue, not its peers.
    sizes = [os.path.getsize(t[0]) for t in todo]
    total, done, start = sum(sizes), 0, time.monotonic()
    objs = [None] * len(todo)
    with ThreadPoolExecutor(jobs) as pool:
        pending, sent = {}, 0
        while pending or sent < len(todo):
            while sent < len(todo) and len(pending) < jobs:
                pending[pool.submit(build, todo[sent])] = sent
                sent += 1
            for future in wait(pending, return_when=FIRST_COMPLETED).done:
                i = pending.pop(future)
                objs[i] = future.result()
                done += sizes[i]
                t = time.monotonic() - start
                eta = ", %d s left" % (t * (total - done) / done) if t > 15 and done else ""
                print("at %d of %d%s" % (sent - len(pending), len(todo), eta), flush=True)
    return objs


def limit(jobs):
    cpu = len(os.sched_getaffinity(0)) if hasattr(os, 'sched_getaffinity') else os.cpu_count() or 1
    try:
        with open('/proc/meminfo') as f:
            jobs = min(jobs, next(int(s.split()[1]) for s in f if s.startswith('MemAvailable:')) // (700 * 1024))
    except (OSError, StopIteration): pass   # iOS setup already bounded J by available memory
    return max(1, min(cpu, jobs))


def select(a, b):
    return '-O3' if (len(a) == len(b) >= 3 and
                     median(y['compile'] for y in b) <= 1.15 * median(x['compile'] for x in a) and
                     all(x['result'] == y['result'] and y['seconds'] * 1.05 <= x['seconds']
                         for x, y in zip(a, b))) else '-O2'


def peak():
    try:
        import resource as r
        return max(r.getrusage(k).ru_maxrss for k in (r.RUSAGE_SELF, r.RUSAGE_CHILDREN)) // (1024 if sys.platform in ('ios', 'darwin') else 1)
    except (ImportError, AttributeError, OSError): return None


def measure(cc, part, tmp, flags, jobs, budget=35):
    import ctypes, itertools, shutil
    # Compile a real translated unit for cost and size. Time a standalone kernel
    # so no unresolved imports, game state, credentials or save data are needed.
    files = sorted(os.path.join(part, f) for f in os.listdir(part) if f.startswith('x') and f.endswith('.c'))
    sample = sorted(files, key=os.path.getsize)[len(files) // 2]
    # Bound setup cost on old phones. End on a complete translated function.
    with open(sample, 'rb') as f: prefix = f.read(48000)
    end = prefix.rfind(b'\n}\n')
    if end > 16000:
        sample = tmp + '/sample.c'
        with open(sample, 'wb') as f: f.write(prefix[:end + 3])
    opts = [f for f in flags if f != '-O2'] + ['-I' + part, '-I' + cc.x86]
    runs = {'-O2': [], '-O3': []}
    speeds = {}
    deadline = time.monotonic() + budget
    serial = itertools.count()

    def remaining():
        left = deadline - time.monotonic()
        if left <= 0: raise TimeoutError('compiler trial')
        return left

    def unit():
        # Zig caches by source path even when the object name changes.
        if not hasattr(cc, 'zig'): return sample
        return shutil.copyfile(sample, tmp + '/trial%d.c' % next(serial))

    def build(src, opt, dest):
        cmd = cc.clang + opts + [opt, '-c', src, '-o', dest]
        if hasattr(cc, 'library'):  # iOS calls Clang in-process
            remaining()
            cc.run(cmd)
            remaining()             # a synchronous call cannot be interrupted; stop before the next stage
        else:
            cc.run(cmd, timeout=remaining())
            remaining()

    def batch(n):
        remaining()
        sources = [unit() for _ in range(n)]
        start = time.monotonic()
        with ThreadPoolExecutor(n) as pool:
            list(pool.map(lambda i: build(sources[i], '-O2', tmp + '/%d.o' % i), range(n)))
        remaining()
        return n / (time.monotonic() - start)

    if hasattr(cc, 'zig'): build(unit(), '-O2', tmp + '/warm.o')
    for n in sorted({1, max(1, jobs // 2), jobs}):
        speeds[n] = min(batch(n), batch(n))
    fastest = max(speeds, key=speeds.get)
    funcs = {}
    for opt in runs:
        obj = tmp + '/kernel.o'
        build(cc.x86 + '/probe.c', opt, obj)
        if hasattr(cc, 'library'):
            name = opt + '.dylib'
            remaining()
            cc.library(tmp, name, [obj])
            remaining()
            lib = cc.open_probe(tmp + '/' + name)
            remaining()
        else:
            name = tmp + '/' + opt + '.so'
            cc.link([obj], name, timeout=remaining())
            remaining()
            lib = ctypes.CDLL(name)
            remaining()
        funcs[opt] = lib.tune_probe
        funcs[opt].restype = ctypes.c_uint
        remaining()
        funcs[opt](1)
        remaining()
    for i in range(3):
        for opt in list(runs)[::1 if i != 1 else -1]:
            remaining()
            obj, src = tmp + '/sample.o', unit()
            start = time.monotonic()
            build(src, opt, obj)
            cost = time.monotonic() - start
            start = time.monotonic()
            result = funcs[opt](i + 2)
            remaining()
            runs[opt].append(dict(result=result, seconds=time.monotonic() - start, compile=cost,
                                  size=os.path.getsize(obj), peak_kib=peak()))
            print('profile %s at %d of 6' % (opt, sum(map(len, runs.values()))), flush=True)
    remaining()
    return dict(opt=select(*runs.values()), jobs=fastest, profiles=runs, units_per_second=speeds)


def tune(cc, part, key, flags, trial=True):
    path = part + '/compiler.json'
    jobs = limit(cc.jobs)
    try:
        with open(path) as f: r = json.load(f)
        if r['version'] == 1 and r['build'] == key and r['opt'] in ('-O2', '-O3') and type(r['jobs']) is int:
            return r['opt'], max(1, min(jobs, r['jobs']))
    except (OSError, ValueError, TypeError, KeyError): pass
    if not trial: return '-O2', jobs
    def save(data):
        with open(path + '.new', 'w') as f: json.dump(dict(version=1, build=key, **data), f)
        os.replace(path + '.new', path)
    # A killed compiler must not put setup into a retry loop.
    save(dict(opt='-O2', jobs=1, interrupted=True))
    try:
        print('profile compiler at 0 of 6', flush=True)
        with tempfile.TemporaryDirectory(dir=getattr(cc, "tmp", part)) as tmp:
            r = measure(cc, part, tmp, flags, jobs)
    except (Exception, SystemExit) as e:
        print('Compiler test unavailable:', str(e)[-400:], flush=True)
        save(dict(opt='-O2', jobs=jobs, unavailable=True))
        return '-O2', jobs
    save(r)
    return r['opt'], r['jobs']


if __name__ == '__main__':     # Steam Frame, alongside build-lib.sh
    import subprocess
    x86 = os.path.dirname(os.path.abspath(__file__))
    clang = [os.getenv('CC', 'clang')]
    jobs = int(os.getenv('J', 6))
    run = subprocess.check_call
    def link(objs, out, timeout): run(clang + ['-shared', *objs, '-o', out], timeout=timeout)
    flags = '-O2 -std=gnu11 -fPIC -fsemantic-interposition -fpatchable-function-entry=4 -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -w'.split()
    print(*tune(sys.modules[__name__], sys.argv[1], sys.argv[2], flags))
