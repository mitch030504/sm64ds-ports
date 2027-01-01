#!/bin/bash
# Print a successful ios-tools run with both usable SDK artifacts. The optional
# IOS_TOOLS_RUN/IOS_TOOLS_SHA pair is an explicit compatibility pin; otherwise
# compare the tool recipe at the candidate revision with this checkout.
set -uo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
repo=${GITHUB_REPOSITORY:-}
if [ "${1:-}" = select ]; then shift; fi
source_sha=${1:-${GITHUB_SHA:-}}
branch=ios-tools
pin_run=${IOS_TOOLS_RUN:-}
pin_sha=${IOS_TOOLS_SHA:-}

if [ -z "$repo" ] || [ -z "$source_sha" ]; then
    echo 'GITHUB_REPOSITORY and the source SHA are required' >&2
    exit 2
fi
if [ -n "$pin_run" ]; then
    case $pin_run in *[!0-9]*) echo 'IOS_TOOLS_RUN must be a numeric run ID' >&2; exit 2;; esac
fi

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
recovery() {
    echo 'Run .github/workflows/ios-tools.yml manually on main and wait for both SDK jobs, then rerun this workflow.' >&2
    echo 'For a known compatible older toolchain, dispatch ios-app with both tools_run and tools_sha pinned; pins are never rebuilt automatically.' >&2
}
fail() {
    echo "::error::$*" >&2
    recovery
    exit 1
}

# Only inputs which change libmaker.dylib or its clang resource headers belong
# in this hash. In particular, app-only edits on main must not invalidate tools.
recipe_hash() {
    local tree=$1 path
    {
        awk -F';' '{ for (i=1; i<=NF; i++) { gsub(/^[[:space:]]+|[[:space:]]+$/, "", $i); if ($i ~ /^min=/) { print $i; found=1 } } } END { exit !found }' "$tree/port/ios/build.sh" || return 1
        # Ignore how the pinned source is downloaded and staged. The version,
        # checksum, target and actual compiler/linker recipe must still match.
        awk '/^tools\)/ { tools=1; next } /^maker\)/ { exit } tools {
            if (/sdk=\$3 v=/ || /set -- /) print
            else if (build) print
            if (/set -- /) build=1
        }' "$tree/port/ios/build.sh" || return 1
        sed -n '/^tools)/,/^maker)/p' "$tree/port/ios/build.sh" | grep -Eo '[a-f0-9]{64}' || return 1
        for path in port/ios/make/CMakeLists.txt port/ios/make/tools.cpp; do
            printf '\n--- %s ---\n' "$path"
            cat "$tree/$path" || return 1
        done
        printf '\n--- ios-tools workflow ---\n'
        grep -E '^[[:space:]]+runs-on:|port/ios/build\.sh tools|name: "tools-|path: "tools/' "$tree/.github/workflows/ios-tools.yml" || return 1
    } | sha256sum | awk '{print $1}'
}

fetch_recipe() {
    local sha=$1 dest=$2 path
    for path in port/ios/build.sh port/ios/make/CMakeLists.txt port/ios/make/tools.cpp .github/workflows/ios-tools.yml; do
        mkdir -p "$dest/$(dirname "$path")" || return 1
        gh api "repos/$repo/contents/$path?ref=$sha" > "$tmp/content.json" || return 1
        jq -er '.content | select(type == "string" and length > 0)' "$tmp/content.json" | base64 -d > "$dest/$path" || return 1
    done
    recipe_hash "$dest"
}

artifacts_ok() {
    local id=$1 response
    response=$(gh api "repos/$repo/actions/runs/$id/artifacts?per_page=100") || return 1
    jq -e '
        (.artifacts | type == "array") and
        any((.artifacts // [])[]; .name == "tools-iphoneos" and .expired == false) and
        any((.artifacts // [])[]; .name == "tools-iphonesimulator" and .expired == false)
    ' <<< "$response" > /dev/null
}

local_hash=
consider() {
    local id=$1 sha=$2 trusted=${3:-false} remote_hash
    if ! artifacts_ok "$id"; then
        echo "ios-tools run $id has missing, expired, or unreadable SDK artifacts; skipping" >&2
        return 1
    fi
    if [ "$trusted" = true ] || [ "$sha" = "$source_sha" ]; then
        printf '%s\n' "$id"
        return 0
    fi
    if [ -z "$local_hash" ]; then
        local_hash=$(recipe_hash "$root") || return 1
    fi
    remote_hash=$(fetch_recipe "$sha" "$tmp/recipe-$id") || {
        echo "ios-tools run $id recipe could not be verified; skipping" >&2
        return 1
    }
    if [ "$remote_hash" != "$local_hash" ]; then
        echo "ios-tools run $id has a different tool recipe; skipping" >&2
        return 1
    fi
    printf '%s\n' "$id"
}

# A run+SHA pin is deliberate compatibility information, and also works when
# the old run has fallen out of the list endpoint's history.
if [ -n "$pin_run" ]; then
    response=$(gh api "repos/$repo/actions/runs/$pin_run") || fail "Could not read pinned ios-tools run $pin_run"
    fields=$(jq -r --arg repo "$repo" --arg branch "$branch" --arg sha "$pin_sha" '
        select((.head_branch == $branch or .head_branch == "main") and .status == "completed" and .conclusion == "success" and
          .head_repository.full_name == $repo and (.event == "push" or .event == "workflow_dispatch") and
          (.path == ".github/workflows/ios-tools.yml" or (.head_branch == "main" and .path == ".github/workflows/ios-app.yml")) and
          ($sha == "" or .head_sha == $sha)) |
        [.id, .head_sha] | @tsv
    ' <<< "$response") || fail "Pinned run $pin_run has an invalid response"
    [ -n "$fields" ] || fail "Pinned run $pin_run is not a successful ios-tools run on $branch with the requested SHA"
    id=${fields%%$'\t'*}; sha=${fields#*$'\t'}
    if [ -n "$pin_sha" ]; then
        selected=$(consider "$id" "$sha" true) || fail "Pinned run $pin_run does not have both unexpired SDK artifacts"
        printf '%s\n' "$selected"
        exit 0
    fi
    selected=$(consider "$id" "$sha") || fail "Pinned run $pin_run is not compatible with this source"
    printf '%s\n' "$selected"
    exit 0
fi

# Search by artifact so expired runs and app-only pushes don't cost one API
# call each. A toolchain rebuilt by ios-app on main can serve later releases.
page=1
while :; do
    response=$(gh api "repos/$repo/actions/artifacts?name=tools-iphoneos&per_page=100&page=$page") || fail 'Could not list toolchains'
    count=$(jq -er '.artifacts | select(type == "array") | length' <<< "$response") || fail 'Could not read the toolchain list'
    while read -r id; do
        [ -n "$id" ] || continue
        run=$(gh api "repos/$repo/actions/runs/$id") || fail "Could not verify tools run $id"
        sha=$(jq -er --arg sha "$pin_sha" --arg repo "$repo" '
            select(.status == "completed" and
              (.conclusion == "success" or (.conclusion == "failure" and .path == ".github/workflows/ios-app.yml")) and
              .head_repository.full_name == $repo and (.event == "push" or .event == "workflow_dispatch") and
              (.head_branch == "main" or .head_branch == "ios-tools") and
              (.path == ".github/workflows/ios-tools.yml" or (.head_branch == "main" and .path == ".github/workflows/ios-app.yml")) and
              ($sha == "" or .head_sha == $sha)) | .head_sha
        ' <<< "$run") || continue
        # A later app build can fail after both compiler jobs succeeded.
        if [ "$(jq -r .conclusion <<< "$run")" = failure ]; then
            jobs=$(gh api "repos/$repo/actions/runs/$id/jobs?per_page=100") || continue
            jq -e --arg sha "$sha" '
                [.jobs[] | select(.head_sha == $sha and .conclusion == "success") | .name]
                | contains(["rebuild / tools (iphoneos)", "rebuild / tools (iphonesimulator)"])
            ' <<< "$jobs" >/dev/null || continue
        fi
        if selected=$(consider "$id" "$sha"); then
            printf '%s\n' "$selected"
            exit 0
        fi
    done < <(jq -r '.artifacts[] | select(.expired == false and .name == "tools-iphoneos") | .workflow_run.id // empty' <<< "$response")
    [ "$count" -eq 100 ] || break
    page=$((page + 1))
done
if [ "${IOS_TOOLS_REBUILD:-}" = true ] && [ -z "$pin_sha" ]; then
    echo rebuild
    exit 0
fi
fail 'No successful toolchain build has a matching recipe and both unexpired SDK artifacts'
