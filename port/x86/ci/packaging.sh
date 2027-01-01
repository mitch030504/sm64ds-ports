#!/bin/bash
# Regression tests for native-build failure waiting and deterministic dev packaging.
set -eu
PORT=$(cd "$(dirname "$0")/../.." && pwd); export PORT
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
ndk=$t/ndk; bin=$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin; mkdir -p "$bin"
cat > "$t/clang" <<'EOF'
#!/bin/bash
out=
while [ $# -gt 0 ]; do
    if [ "$1" = -o ]; then out=$2; shift 2; else shift; fi
done
case $out in *libmain.so) exit 42;; esac
sleep 0.2; : > "$out.done"
EOF
chmod +x "$t/clang"
ln -s "$t/clang" "$bin/x86_64-linux-android29-clang"
ln -s "$t/clang" "$bin/aarch64-linux-android29-clang"
export NDK=$ndk
mkdir "$t/android"
if (cd "$t/android" && A=x86_64 bash "$PORT/android/build/native.sh"); then exit 1; else [ $? = 42 ]; fi
[ -f "$t/android/x86_64/dev/launcher/mfplat.dll.done" ]
mkdir "$t/quest"; cp "$PORT/x86/quest/build/native.sh" "$t/quest/native.sh"
if bash "$t/quest/native.sh" "$t/quest/app" "$t/quest/dev"; then exit 1; else [ $? = 42 ]; fi
[ -f "$t/quest/dev/launcher/crypt32.dll.done" ]
d=$t/dev; mkdir -p "$d/launcher" "$d/src/port/x86/launcher" "$d/src/port/android/tools"
: > "$d/launcher/launcher.dll"; : > "$d/src/port/x86/launcher/unpack.py"; : > "$d/src/port/android/tools/fit.py"
printf game > "$d/game"; chmod +x "$d/game"
pack=$PORT/x86/pack-dev.sh
bash "$pack" android "$d" "$t/one" >/dev/null
cp "$d/launcher.id" "$t/id"
touch -d '2001-01-01 UTC' "$d/game"
bash "$pack" android "$d" "$t/two" >/dev/null
cmp "$t/one/dev.tgz" "$t/two/dev.tgz"
[ "$(tar -tzf "$t/two/dev.tgz" | tail -n 1)" = end ]
printf change >> "$d/game"
bash "$pack" android "$d" "$t/three" >/dev/null
cmp "$t/id" "$d/launcher.id"
printf change >> "$d/launcher/launcher.dll"
bash "$pack" android "$d" "$t/four" >/dev/null
if cmp -s "$t/id" "$d/launcher.id"; then exit 1; fi
mkdir "$t/extracted"; tar -xpf "$t/four/dev.tgz" -C "$t/extracted"
[ -x "$t/extracted/game" ]
q=$t/quest-dev; mkdir -p "$q/launcher" "$q/src/port/x86/launcher" "$q/src/port/x86/quest" "$q/bin"
: > "$q/launcher/launcher.dll"; : > "$q/src/port/x86/launcher/unpack.py"; : > "$q/src/port/x86/quest/fit.py"
printf play > "$q/bin/play"; chmod +x "$q/bin/play"
bash "$pack" quest "$q" "$t/quest-pack" >/dev/null
mkdir "$t/quest-extracted"; tar -xpf "$t/quest-pack/dev.tgz" -C "$t/quest-extracted"
[ -x "$t/quest-extracted/bin/play" ]
[ -f "$t/quest-extracted/src/port/x86/quest/fit.py" ]
(
    cd "$PORT/.."
    tag=v$(<port/x86/launcher/version)
    export GITHUB_REPOSITORY=owner/repo GITHUB_SHA=test-sha GITHUB_OUTPUT=$t/tag-output
    export mock_runs='{"workflow_runs":[]}' mock_jobs='{"jobs":[]}' mock_gh_fail=
    gh() {
        [ -z "$mock_gh_fail" ] || return 1
        case $2 in
            */jobs) printf '%s\n' "$mock_jobs" ;;
            *) printf '%s\n' "$mock_runs" ;;
        esac
    }
    sleep() { :; }
    export -f gh sleep
    runs_for() {
        jq -n --arg tag "$tag" --arg sha "$1" --arg status "$2" \
            '{workflow_runs:[{id:1,event:"push",head_branch:$tag,head_sha:$sha,status:$status,conclusion:"success"}]}'
    }
    check_tag() {
        : > "$GITHUB_OUTPUT"
        bash .github/check-tag.sh ios.yml
        if [ "$1" = skip ]; then
            [ "$(<"$GITHUB_OUTPUT")" = skip-mac=true ]
        else
            [ ! -s "$GITHUB_OUTPUT" ]
        fi
    }
    mock_runs=$(runs_for "$GITHUB_SHA" completed)
    export GITHUB_EVENT_NAME=workflow_dispatch GITHUB_REF=refs/heads/main
    check_tag no-skip
    export GITHUB_EVENT_NAME=push GITHUB_REF=refs/tags/$tag
    check_tag no-skip
    export GITHUB_REF=refs/heads/main
    check_tag skip
    mock_runs=$(runs_for "$GITHUB_SHA" queued)
    mock_jobs='{"jobs":[{"name":"mac","status":"queued"}]}'
    check_tag no-skip
    mock_runs=$(runs_for "$GITHUB_SHA" in_progress)
    mock_jobs='{"jobs":[{"name":"mac","status":"in_progress"}]}'
    check_tag skip
    mock_runs=$(runs_for other-sha completed)
    check_tag no-skip
    mock_runs=$(runs_for "$GITHUB_SHA" completed)
    mock_gh_fail=1
    check_tag no-skip
)
