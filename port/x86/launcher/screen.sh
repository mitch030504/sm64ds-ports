#!/bin/bash
# screen.sh PROGRAM [ARGUMENTS]: the program on a screen of its own in the headset, to be pointed at (screen.c), instead of in a window that Steam works with the
# buttons of a gamepad. The game takes the headset over while it runs (sm64ds-vr) and gives it back. SM64DS_VR_FLAT=1, or no headset: a window as ever.
root=$SM64DS_VR_ROOT; here=$(cd "$(dirname "$0")" && pwd)
game=$(sha256sum "$root/kit/walk_window.exe" 2>/dev/null | cut -c1-16)
bin() { [ -n "$game" ] && [ -x "$root/app/$game/screen" ] && echo "$root/app/$game/screen"; }
[ -n "$(bin)" ] || exec env SM64DS_SCREEN=later "$@"                                                         # not built yet: start.sh comes back when it is
[ "$SM64DS_VR_FLAT" != 1 ] && type -P Xvfb openbox setsid > /dev/null || exec env SM64DS_SCREEN=none "$@"
export XR_RUNTIME_JSON=${XR_RUNTIME_JSON:-/opt/steamvr/steamxr_linuxarm64.json}
dir=$(mktemp -d "${XDG_RUNTIME_DIR:-/var/tmp}/sm64ds-vr.XXXXXX") || exit 1
mkfifo "$dir/.wait" || { rm -rf "$dir"; exit 1; }
exec {wait_fd}<>"$dir/.wait" || { rm -rf "$dir"; exit 1; }
view=; main=; wm=; x=
running() { local p=${1:-} s; [ -n "$p" ] && kill -0 "$p" 2> /dev/null || return 1; if [ -r "/proc/$p/stat" ]; then s=$(<"/proc/$p/stat"); s=${s##*) }; [ "${s%% *}" != Z ]; else return 0; fi; }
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
ends() { trap - EXIT; trap '' TERM INT HUP; stop_tree "$main"; stop_tree "$view"; stop_tree "$wm"; stop_tree "$x"; exec {wait_fd}>&-; rm -rf "$dir"; }
trap ends EXIT; trap 'exit 143' TERM INT HUP
setsid Xvfb -displayfd 3 -screen 0 1440x1080x24 -nolisten tcp -noreset 3> "$dir/display" 2> /dev/null & x=$!
for ((i = 0; i < 100; ++i)); do [ -s "$dir/display" ] && break; running "$x" || break; sleep 0.05; done
if [ ! -s "$dir/display" ]; then ends; trap - TERM INT HUP; exec env SM64DS_SCREEN=none "$@"; fi
to=:$(cat "$dir/display")
show() { : > "$dir/ready"; setsid env SM64DS_SCREEN="$dir" SM64DS_DISPLAY="$DISPLAY" DISPLAY=$to "$(bin)" "$dir/pad" > "$dir/ready" 2> "$root/last-screen.log" & view=$!; echo $view > "$dir/view"; }
show; for ((i = 0; i < 100; ++i)); do [ -s "$dir/ready" ] && break; running "$view" || break; sleep 0.05; done
if [ ! -s "$dir/ready" ] || ! running "$view"; then ends; trap - TERM INT HUP; exec env SM64DS_SCREEN=none "$@"; fi          # no headset, or the viewer could not start
setsid env DISPLAY=$to openbox --config-file "$here/screen.xml" 2> /dev/null & wm=$!
setsid env -u WAYLAND_DISPLAY DISPLAY=$to GDK_SCALE=2 PATH="$here/links:$PATH" SM64DS_SCREEN="$dir" SM64DS_DISPLAY="$DISPLAY" SM64DS_WAYLAND="$WAYLAND_DISPLAY" "$@" & main=$!
while running "$main"; do
    if [ -s "$dir/game" ] && running "$(<"$dir/game")"; then :                                    # the game has the headset
    elif ! running "$view"; then
        [ -e "$dir/game" ] || break                                                                                # closed from the headset
        stop_tree "$view"; view=; rm -f "$dir/game"; show
    fi
    read -r -t 0.2 -u "$wait_fd" || :
done
rc=0; if running "$main"; then rc=143; else wait "$main"; rc=$?; fi
stop_tree "$main"; main=
[ ! -e "$root/cache/restart" ] || { ends; trap - TERM INT HUP; exec env -u SM64DS_SCREEN "$@"; }                                                 # a newer version of ours is ready: start.sh, newer
exit $rc
