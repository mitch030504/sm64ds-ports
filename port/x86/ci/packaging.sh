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
    export mock_artifacts='{"artifacts":[]}' mock_artifacts_fail=
    gh() {
        [ -z "$mock_gh_fail" ] || return 1
        case $2 in
            */jobs) printf '%s\n' "$mock_jobs" ;;
            */artifacts*)
                [ -z "$mock_artifacts_fail" ] || return 1
                printf '%s\n' "$mock_artifacts"
                ;;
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
        bash .github/check-tag.sh "${2:-ios.yml}"
        if [ "$1" = skip ]; then
            [ "$(<"$GITHUB_OUTPUT")" = skip-mac=true ]
        else
            [ ! -s "$GITHUB_OUTPUT" ]
        fi
    }
    export mock_artifacts='{"artifacts":[{"name":"trial","expired":false},{"name":"iphone","expired":false}]}'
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
    mock_jobs='{"jobs":[{"name":"mac","status":"completed","conclusion":"success"}]}'
    export mock_artifacts='{"artifacts":[]}'
    check_tag no-skip
    export mock_artifacts='{"artifacts":[{"name":"trial","expired":false}]}'
    check_tag skip
    mock_runs=$(runs_for other-sha completed)
    check_tag no-skip
    mock_runs=$(runs_for "$GITHUB_SHA" completed)
    export mock_artifacts='{"artifacts":[]}'
    check_tag no-skip
    export mock_artifacts='{"artifacts":[{"name":"trial","expired":true}]}'
    check_tag no-skip
    export mock_artifacts='{"artifacts":[{"name":"trial","expired":false}]}'
    check_tag skip
    export mock_artifacts='{"artifacts":[{"name":"iphone","expired":false}]}'
    check_tag skip ports.yml
    export mock_artifacts='{"artifacts":[{"name":"iphone","expired":true}]}'
    check_tag no-skip ports.yml
    export mock_artifacts='{"artifacts":[{"name":"trial","expired":false}]}'
    export mock_artifacts_fail=1
    check_tag no-skip
    export mock_artifacts_fail=
    mock_gh_fail=1
    check_tag no-skip
    for path in port/x86/cpu.h 'port/x86/host/**' port/x86/launcher/version; do
        grep -F "'$path'" .github/workflows/ios.yml > /dev/null
    done
)
(
    cd "$PORT/.."
    export IOS_TOOLS_REBUILD=false GITHUB_REPOSITORY=owner/repo GITHUB_SHA=test-sha IOS_TOOLS_RUN= IOS_TOOLS_SHA=
    export tool_runs='{"workflow_runs":[{"id":13,"head_branch":"main","head_sha":"test-sha","status":"completed","conclusion":"success"},{"id":12,"head_branch":"ios-tools","head_sha":"other-sha","status":"completed","conclusion":"success"},{"id":11,"head_branch":"ios-tools","head_sha":"test-sha","status":"completed","conclusion":"success"}]}'
    export tool_artifacts_12='{"artifacts":[{"name":"tools-iphoneos","expired":false},{"name":"tools-iphonesimulator","expired":false}]}'
    export tool_artifacts_11="$tool_artifacts_12" tool_recipe_delta=different
    gh() {
        local path content
        case $2 in
            */actions/artifacts\?name=tools-iphoneos*)
                jq '{artifacts:[.workflow_runs[] | {name:"tools-iphoneos",expired:false,workflow_run:{id:.id}}]}' <<< "$tool_runs" ;;
            */actions/runs/1[123])
                jq --argjson id "${2##*/}" '.workflow_runs[] | select(.id == $id) |
                    . + {event:"push",head_repository:{full_name:"owner/repo"},path:(if .id == 13 then ".github/workflows/unrelated.yml" elif .head_branch == "main" then ".github/workflows/ios-app.yml" else ".github/workflows/ios-tools.yml" end)}' <<< "$tool_runs" ;;
            */actions/runs/12/artifacts*) printf '%s\n' "$tool_artifacts_12" ;;
            */actions/runs/12/jobs*) printf '%s\n' "$tool_jobs" ;;
            */actions/runs/11/artifacts*) printf '%s\n' "$tool_artifacts_11" ;;
            */actions/runs/99/artifacts*) printf '%s\n' "$tool_artifacts_12" ;;
            */actions/runs/99) printf '%s\n' '{"id":99,"event":"push","head_repository":{"full_name":"owner/repo"},"path":".github/workflows/ios-tools.yml","head_branch":"ios-tools","head_sha":"pinned-sha","status":"completed","conclusion":"success"}' ;;
            */contents/*)
                path=${2#*/contents/}; path=${path%%\?*}
                if [ "$path" = port/ios/make/tools.cpp ] && [ -n "$tool_recipe_delta" ]; then
                    content=$(printf '%s' "$tool_recipe_delta" | base64 -w 0)
                else
                    content=$(base64 -w 0 "$path")
                fi
                jq -n --arg content "$content" '{content:$content}'
                ;;
            *) return 1 ;;
        esac
    }
    export -f gh
    [ "$(bash .github/ios-tools.sh select test-sha)" = 11 ]
    export tool_runs='{"workflow_runs":[{"id":12,"head_branch":"ios-tools","head_sha":"other-sha","status":"completed","conclusion":"success"}]}' tool_recipe_delta=
    [ "$(bash .github/ios-tools.sh select test-sha)" = 12 ]
    export tool_runs='{"workflow_runs":[{"id":11,"head_branch":"ios-tools","head_sha":"test-sha","status":"completed","conclusion":"success"}]}'
    export tool_artifacts_11='{"artifacts":[{"name":"tools-iphoneos","expired":false}]}'
    [ "$(IOS_TOOLS_REBUILD=true bash .github/ios-tools.sh select test-sha 2>/dev/null)" = rebuild ]
    if bash .github/ios-tools.sh select test-sha > /dev/null 2> "$t/tools-error"; then exit 1; fi
    grep -F 'both unexpired SDK artifacts' "$t/tools-error" > /dev/null
    export tool_artifacts_11='{"artifacts":[{"name":"tools-iphoneos","expired":false},{"name":"tools-iphonesimulator","expired":true}]}'
    if bash .github/ios-tools.sh select test-sha > /dev/null 2>&1; then exit 1; fi
    export tool_runs='{"workflow_runs":[{"id":12,"head_branch":"main","head_sha":"other-sha","status":"completed","conclusion":"success"}]}'
    [ "$(bash .github/ios-tools.sh select test-sha)" = 12 ]
    export tool_runs=${tool_runs/success/failure}
    export tool_jobs='{"jobs":[{"name":"rebuild / tools (iphoneos)","head_sha":"other-sha","conclusion":"success"},{"name":"rebuild / tools (iphonesimulator)","head_sha":"other-sha","conclusion":"success"}]}'
    [ "$(bash .github/ios-tools.sh select test-sha)" = 12 ]
    export tool_jobs=${tool_jobs/success/failure}
    [ "$(IOS_TOOLS_REBUILD=true bash .github/ios-tools.sh select test-sha)" = rebuild ]
    export IOS_TOOLS_RUN=99 IOS_TOOLS_SHA=pinned-sha
    [ "$(bash .github/ios-tools.sh select test-sha)" = 99 ]
)

# Run the production branches with local stand-ins for the SDK and downloads.
(
    cd "$t/quest"
    printf '#!/bin/sh\nmkdir -p net/out/lib\necho local > net/out/lib/libcurl.a\n' > net.sh
    chmod +x net.sh
    unset NET_ARCHIVE
    branch=$(grep '^if .*NET_ARCHIVE' "$PORT/x86/quest/build/all.sh")
    bash -ec "$branch"
    grep -qx local net/out/lib/libcurl.a
    echo shared > net/out/lib/libcurl.a
    tar cf "$t/net.tar" -C net out
    rm -rf net
    NET_ARCHIVE="$t/net.tar" bash -ec "$branch"
    grep -qx shared net/out/lib/libcurl.a
)
(
    port=$PORT D=$t/cache d=$t/linux
    mkdir -p "$D" "$d"/{spv,python/bin,src/port/x86}
    cp "$port/x86/cpu.h" "$d/src/port/x86/"
    ln -s "$(command -v python3)" "$d/python/bin/python3"
    echo fixture > "$D/SM64DS-iphone.ipa"
    sed -n '/^if .*SM64DS-iphone.ipa/,/^fi$/p' "$port/linux/build.sh" > "$t/stage.sh"
    . "$t/stage.sh"
    cmp "$D/SM64DS-iphone.ipa" "$d/ios/SM64DS-iphone.ipa"
    grep -q '^#define X86_MOVES' "$d/ios/cpu.h"
    cmp "$port/android/tools/translate.py" "$d/src/port/ios/tools/translate.py"
)
