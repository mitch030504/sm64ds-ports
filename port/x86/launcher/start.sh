#!/bin/bash
# start.sh [prepare | LAUNCHER OPTIONS]: what the Steam entry starts: Tango's launcher, and behind its Play button the game in VR. Everything stands in ROOT
# (made by install.sh): kit/ = the game's folder exactly as on a PC, app/ = the translated game per version, launcher/ = the launcher for ARM, src/ = this.
umask 077
src=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); root=${SM64DS_VR_ROOT:-$(cd "$src/../../.." && pwd)}; here=$src/launcher
mkdir -p "$root/cache" && root=$(cd "$root" && pwd) || exit 1; kit=$root/kit
if [ "${SM64DS_VR_LOCK:-}" = "$root" ] && [ -n "${SM64DS_VR_LOCK_FD:-}" ] && [ "/proc/$BASHPID/fd/$SM64DS_VR_LOCK_FD" -ef "$root/cache/lock" ]; then
    lock_fd=$SM64DS_VR_LOCK_FD
else
    exec {lock_fd}>"$root/cache/lock" || exit 1
fi
flock -n "$lock_fd" || { echo "start.sh: another install, preparation or launcher is already running" >&2; exit 1; }
export SM64DS_VR_ROOT=$root SM64DS_VR_LOCK=$root SM64DS_VR_LOCK_FD=$lock_fd PYTHON=${PYTHON:-$root/python/bin/python3} OPENXR_INCLUDE=${OPENXR_INCLUDE:-$src/third_party/openxr}
# a newer version of ours that the launcher fetched (hook/NewRelease.cs): its AppRun installs it and comes back here. Moved first: tried once only
newer() { [ ! -f "$root/cache/update.AppImage" ] || { mv "$root/cache/update.AppImage" "$root/cache/updating.AppImage" && exec "$root/cache/updating.AppImage" "$@"; }; }
[ "$1" = prepare ] || { rm -f "$root/cache/restart"; newer "$@"; }
[ "$1" = prepare ] || [ -n "$SM64DS_SCREEN" ] || exec "$here/screen.sh" "$0" "$@"                   # the launcher on a screen in the headset
av="libavformat libavcodec libavutil libswresample"
sum() { sha256sum "$1" | cut -c1-16; }
say() { echo "$*"; [ -n "$DISPLAY" ] && zenity --error --width=420 --title="SM64DS VR" --text="$*" 2>/dev/null; }
child=
stop_tree() {
    local p=${1:-} i s reaped=
    [ -n "$p" ] || return 0
    kill -TERM -- "-$p" 2> /dev/null || kill -TERM "$p" 2> /dev/null
    for ((i = 0; i < 20; ++i)); do
        if [ -z "$reaped" ]; then
            if [ -r "/proc/$p/stat" ]; then
                s=$(<"/proc/$p/stat"); s=${s##*) }
                if [ "${s%% *}" = Z ]; then wait "$p" 2> /dev/null; reaped=1; fi
            elif ! kill -0 "$p" 2> /dev/null; then wait "$p" 2> /dev/null; reaped=1; fi
        fi
        kill -0 -- "-$p" 2> /dev/null || kill -0 "$p" 2> /dev/null || break
        sleep 0.1
    done
    kill -KILL -- "-$p" 2> /dev/null || kill -KILL "$p" 2> /dev/null
    [ -n "$reaped" ] || wait "$p" 2> /dev/null
    return 0
}
ends() { trap - EXIT; trap '' TERM INT HUP; stop_tree "$child"; }

ready() {                                                                    # both programs fit what stands in kit/ now
    local g p l s; g=$(sum "$kit/walk_window.exe"); [ -n "$g" ] || return 1                             # the launcher also anew when our part of it, or the system's libraries, changed
    l=$({ cat "$kit/SM64DSLauncher.exe" "$here/hook.dll" "$here/unpack.py" "$here/winlibs.c" "$here/video.c"; pkg-config --modversion sdl2 $av; } | sha256sum | cut -c1-16)
    if [ ! -d "$root/launcher" ] && [ -d "$root/launcher.previous" ]; then mv "$root/launcher.previous" "$root/launcher" || return 1; fi
    if [ "$(cat "$root/launcher/of" 2>/dev/null)" != "$l" ] || [ ! -f "$root/launcher/SM64DSLauncher.Ava.dll" ]; then
        rm -rf "$root/launcher.new"
        { "$PYTHON" -I "$here/unpack.py" "$kit/SM64DSLauncher.exe" "$root/launcher.new" "$root/cache" &&
          "$root/dotnet/dotnet" exec --runtimeconfig "$here/hook.runtimeconfig.json" "$here/hook.dll" "$root/launcher.new/SM64DSLauncher.Ava.dll" &&
          clang -shared -fPIC -O2 "$here/winlibs.c" -o "$root/launcher.new/crypt32.dll" $(pkg-config --cflags --libs sdl2) &&
          clang -shared -fPIC -O2 "$here/video.c" -o "$root/launcher.new/mfplat.dll" $(pkg-config --cflags --libs $av) &&
          (cd "$root/launcher.new" && cp crypt32.dll winmm.dll && cp crypt32.dll kernel32.dll && cp crypt32.dll xinput1_4.dll && cp mfplat.dll mfreadwrite.dll && cp mfplat.dll ole32.dll) &&
          echo "$l" > "$root/launcher.new/of"; } > "$root/launcher.log" 2>&1 || { say "The launcher of this version could not be fitted. See $root/launcher.log"; return 1; }
        rm -rf "$root/launcher.previous" || return 1
        [ ! -d "$root/launcher" ] || mv "$root/launcher" "$root/launcher.previous" || return 1
        mv "$root/launcher.new" "$root/launcher" || { mv "$root/launcher.previous" "$root/launcher"; return 1; }
        rm -rf "$root/launcher.previous"
    fi
    mkdir -p "$root/app" || return 1
    s=$(set -eo pipefail; cd "$src"; {
        "${CC:-clang}" --version
        sha256sum x86c.py hooks.txt build-lib.sh launcher/screen.c ./*.h ./cpu.c ./win*.c ./mods.c ./clip.c ./host.c ./vr_game.c \
            host/* third_party/openxr/openxr/*.h ../third_party/stb/*.h ../wasm/host_{common,linux,frame}/* "$kit/walk_window.symtab"
    } | sha256sum) || return 1
    if [ "$(cat "$root/app/$g/game.id" 2>/dev/null)" != "$s" ] || [ ! -x "$root/app/$g/walk_window" ] || [ ! -s "$root/app/$g/image.bin" ] || [ -f "$root/app/$g/benchmark-both" ]; then
        "$src/translate.sh" "$kit" "$root/app/$g" "$s" & p=$!
        while kill -0 $p 2>/dev/null; do                                     # 184 files of C and as many objects, more or less
            echo $(( $(find "$root/app/$g.part" -name 'x*.c' -o -name 'x*.o' 2>/dev/null | wc -l) * 97 / 370 )); sleep 1
        done | { [ -n "$DISPLAY" ] && zenity --progress --auto-close --no-cancel --width=420 --title="SM64DS VR" --text="Getting game version $(version) ready for the headset.\nOnce per version, a few minutes." 2>/dev/null || cat > /dev/null; }
        wait $p || { say "Game version $(version) could not be translated. See $root/app/$g.log"; return 1; }
        find "$root/app" -mindepth 1 -maxdepth 1 ! -name "$g*" -exec rm -rf {} +        # older versions: nothing starts them any more
    elif [ "${SM64DS_VR_FLAT:-}" != 1 ] && { [ ! -x "$root/app/$g/screen" ] || [ -f "$root/app/$g/screen.failed" ]; }; then
        SCREEN_ONLY=1 "$src/build-lib.sh" "$root/app/$g" >> "$root/app/$g.log" 2>&1 || :   # retry only the presenter; flat mode still works
    fi
}
version() { "$PYTHON" -I -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$kit/version.json"; }

[ "$1" != prepare ] || { ready; exit; }                                       # install.sh: so that the first start needs no wait
if [[ $1 = benchmark || $1 = benchmark-both ]]; then
    app=$root/app/$(sum "$kit/walk_window.exe")
    rm -f "$app/benchmark.json"
    if [ "$1" = benchmark-both ] && [ -d "$app" ]; then touch "$app/benchmark-both"; fi
    shift
fi
while :; do
    ready || exit 1
    [ "$SM64DS_SCREEN" != later ] || [ ! -x "$root/app/$(sum "$kit/walk_window.exe")/screen" ] || exec env -u SM64DS_SCREEN "$0" "$@"
    [ -x "$kit/sm64ds-vr" ] && cmp -s "$here/sm64ds-vr" "$kit/sm64ds-vr" || install -m 755 "$here/sm64ds-vr" "$kit/sm64ds-vr"
    "$PYTHON" -I "$here/settings.py" "$kit"                                  # an update brings Tango's launcher_config.json back
    was=$(sum "$kit/SM64DSLauncher.exe")$(sum "$kit/walk_window.exe")
    chip=(); [ ! -d "$SM64DS_SCREEN" ] || chip=(LIBGL_KOPPER_DRI2=1 MESA_LOADER_DRIVER_OVERRIDE=zink MESA_VK_WSI_DEBUG=sw DISABLE_GAMESCOPE_WSI=1)      # hook/StartupHook.cs, DrawOnChip
    if [ -d "$SM64DS_SCREEN" ]; then
        env "${chip[@]}" LD_LIBRARY_PATH="${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH:}$root/launcher" DOTNET_ROOT="$root/dotnet" DOTNET_STARTUP_HOOKS="$here/hook.dll${DOTNET_STARTUP_HOOKS:+:$DOTNET_STARTUP_HOOKS}" DOTNET_CLI_TELEMETRY_OPTOUT=1 SM64DS_KIT="$kit" SM64DS_OURS="$(cat "$root/installed" 2> /dev/null) SM64DS-VR-aarch64.AppImage" \
            "$root/dotnet/dotnet" "$root/launcher/SM64DSLauncher.Ava.dll" "$@"
        rc=$?
    else
        trap ends EXIT; trap 'exit 143' TERM INT HUP
        setsid env "${chip[@]}" LD_LIBRARY_PATH="${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH:}$root/launcher" DOTNET_ROOT="$root/dotnet" DOTNET_STARTUP_HOOKS="$here/hook.dll${DOTNET_STARTUP_HOOKS:+:$DOTNET_STARTUP_HOOKS}" DOTNET_CLI_TELEMETRY_OPTOUT=1 SM64DS_KIT="$kit" SM64DS_OURS="$(cat "$root/installed" 2> /dev/null) SM64DS-VR-aarch64.AppImage" \
            "$root/dotnet/dotnet" "$root/launcher/SM64DSLauncher.Ava.dll" "$@" & child=$!
        wait "$child"; rc=$?
        stop_tree "$child"; child=
        trap - EXIT TERM INT HUP
    fi
    [ ! -e "$root/cache/restart" ] || { [ ! -d "$SM64DS_SCREEN" ] || exit 0; exec env -u SM64DS_SCREEN "$0" "$@"; }        # screen.sh ends first and does the same
    [ "$was" != "$(sum "$kit/SM64DSLauncher.exe")$(sum "$kit/walk_window.exe")" ] || exit $rc       # updated: the same again with the new version
done
