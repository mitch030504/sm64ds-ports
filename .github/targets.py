"""Conservative packaging choices. Tags, manual runs and missing history get all targets."""
import json, os, subprocess

ALL = {'frame', 'linux', 'android', 'quest', 'windows'}


def targets(path):
    if path == 'CREDITS.md': return {'frame', 'linux'}
    if path.endswith('.md'): return set()
    if path.startswith('port/ios/tools/'): return {'linux'}
    if path.startswith('port/ios/'): return set()  # ios-app.yml runs separately
    if path == 'port/linux/appimage.sh': return {'linux', 'frame'}
    if path.startswith('port/linux/'): return {'linux'}
    if path == "port/android/tools/translate.py": return {"android", "quest", "linux"}
    if path.startswith(('port/android/native/', 'port/android/tools/')): return {'linux', 'android'}
    if path.startswith('port/android/'):
        if path.endswith('/Install.java') or path.endswith(('/net.sh', '/env.sh')): return {'android', 'quest'}
        return {'android'}
    if path.startswith(('port/x86/quest/', 'port/wasm/host_frame/')): return {'quest', 'frame'}
    if path.startswith('port/x86/'): return ALL - {'windows'}
    return ALL


def changed():
    base = os.getenv('BASE')
    if not base or os.environ['GITHUB_EVENT_NAME'] == 'workflow_dispatch' or os.environ['GITHUB_REF_TYPE'] == 'tag':
        return ALL
    diff = subprocess.run(['git', 'diff', '--no-renames', '--name-only', '-z', base, 'HEAD', '--'], stdout=subprocess.PIPE)
    if diff.returncode or not diff.stdout: return ALL
    files = os.fsdecode(diff.stdout).rstrip('\0').split('\0')
    return set().union(*(targets(f) for f in files))


if __name__ == '__main__':
    assert targets('port/ios/app.m') == set()
    assert 'quest' in targets('port/android/tools/translate.py')
    assert targets('port/android/native/gx.vert') == {'android', 'linux'}
    assert targets('port/linux/appimage.sh') == {'linux', 'frame'}
    assert 'quest' in targets('port/android/java/io/github/mitch030504/sm64ds/Install.java')
    assert targets('port/x86/tune.py') == ALL - {'windows'}
    assert targets('.github/workflows/ports.yml') == ALL
    selected = changed()
    print('native=' + json.dumps(bool(selected)))
    for name in ('frame', 'linux', 'windows'):
        print(f'{name}={json.dumps(name in selected)}')
    print('apps=' + json.dumps(sorted(selected & {'android', 'quest'})))
