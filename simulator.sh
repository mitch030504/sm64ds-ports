#!/bin/bash
# [NO_SOUND=1] [SIM_IOS=18.6] [INSIDE=1: the game made on a computer and put into the app] port/ios/test/simulator.sh: on a Mac with an Apple chip: simulator.tar (the app) and own/ (test/lib.py's), both here in the current folder, run in Apple's simulator. Pictures, logs and what our program heard: seen/.
set -exo pipefail
here=$(cd "$(dirname "$0")" && pwd)
app=io.github.mitch030504.sm64ds; mkdir -p seen; tar xf simulator.tar; a=simulator/SM64DS.app
# the newest iOS there, or SIM_IOS=18.6
id=$(xcrun simctl list devices available -j | python3 -c 'import json, os, re, sys; l = [([int(m[1]), int(m[2])], d["udid"]) for r, l in json.load(sys.stdin)["devices"].items() if (m := re.fullmatch(r".*iOS-(\d+)-(\d+)", r)) for d in l if re.fullmatch(r"iPhone \d+( Pro)?", d["name"])]; w = os.environ.get("SIM_IOS"); v, u = max(x for x in l if not w or x[0] == [int(n) for n in w.split(".")]); print("iOS", v, file=sys.stderr); print(u)')
xcrun simctl list devices available | grep "$id"; xcrun simctl boot "$id"; xcrun simctl bootstatus "$id" -b > /dev/null
codesign -s - -f $a; xcrun simctl install "$id" $a; xcrun simctl launch "$id" $app; sleep 8; xcrun simctl io "$id" screenshot seen/empty.png; xcrun simctl terminate "$id" $app      # no game in it: it says so
if [ -n "${INSIDE:-}" ]; then mkdir -p $a/game $a/kit; cp own/simulator/game.dylib $a/Frameworks/; cp own/simulator/{image.bin,names.txt} $a/game/; cp own/own/kit/* $a/kit/; codesign -s - -f $a/Frameworks/game.dylib
else cp "$here/more.py" $a/dev/src/port/android/tools/; echo 'import more; more.own(globals())' >> $a/dev/src/port/android/tools/cc.py
    printf '%s\n' '' 'real = route' 'def route(n, seconds, config, folder): return dict(real(n, seconds, config, folder), SM64DS_BENCH="1,90,%g" % seconds)' >> $a/dev/src/port/x86/benchmark.py; fi       # our program has no levels: its one scene stands for all; codesign -s - -f $a
xcrun simctl install "$id" $a; d=$(xcrun simctl get_app_container "$id" $app data)/Documents; mkdir -p "$d"; rm -f "$d/last-game.log"; cp "$here/touch.txt" "$d/"; h="${d%/Documents}/Library/Application Support/sm64ds"
[ -n "${INSIDE:-}" ] || { mkdir -p "$h/kit/extracted/dsd"; cp own/own/kit/* "$h/kit/"; }       # as if Tango's release and the cartridge were there: the app makes our program out of the .exe
echo ${NO_SOUND:+NO_SOUND=1} > "$d/env.txt"              # there at all: no benchmark before the game
after() {                                                  # also when a step fails
    set +e; cp -r "$d/save" "$d/last-game.log" seen/
    pgrep -x SM64DS > /dev/null || { echo "THE APP IS GONE"; sleep 15; }                     # its report takes a while
    find ~/Library/Logs/DiagnosticReports /Library/Logs/DiagnosticReports -name 'SM64DS*' -exec cp {} seen/ \; 2> /dev/null
    xcrun simctl spawn "$id" log show --last 4m --style compact --predicate 'process == "SM64DS" OR eventMessage CONTAINS "sm64ds"' 2> /dev/null | grep -iE "error|fault|crash|exit|terminat|signal|exception" | tail -60 > seen/system.txt
}
trap after EXIT
shot() { for i in $(seq 90); do grep -q " keys $1 " "$d/save/log.txt" 2> /dev/null && break; sleep .5; done; sleep "$2"; xcrun simctl io "$id" screenshot "seen/$3.png"; }      # so long after our program heard that many keys
SIMCTL_CHILD_MVK_CONFIG_LOG_LEVEL=2 xcrun simctl launch "$id" $app -dpad.on 1          # a setting: the d-pad is there offline too
for i in $(seq 240); do [ $i != 6 ] || xcrun simctl io "$id" screenshot seen/making.png; [ -s "$d/save/own.txt" ] && break; ! grep -q "\[setup\] asks" "$d/last-game.log" 2> /dev/null || break; sleep 1; done; ls -la "$d"
[ -s "$d/save/own.txt" ] || { xcrun simctl io "$id" screenshot seen/stuck.png; cat "$d/last-game.log"; echo "WRONG: our program does not run"; exit 1; }
shot 1 2 level; shot 2 2.5 keyboard; shot 5 4 panel
cp "$d/save/now.txt" seen/before.txt; xcrun simctl launch "$id" com.apple.Preferences; sleep 8; cp "$d/save/now.txt" seen/away.txt; xcrun simctl launch "$id" $app; sleep 6; xcrun simctl io "$id" screenshot seen/back.png        # to the background and back
cp "$d/save/now.txt" seen/again.txt; tail -40 "$d/last-game.log"
# ---- is all of it right?
set +x
python3 "$here/check.py" "$d/save"; cat seen/{before,away,again}.txt
n() { grep -o 'pictures [0-9]*' "seen/$1.txt" | cut -d' ' -f2; }; [ "$(n again)" -gt "$(n away)" ] || { echo "it does not go on after the background"; exit 1; }
# ---- once more, now with others: the chat, the phone's keyboard, a panel
xcrun simctl terminate "$id" $app; mkdir -p seen/first; cp "$d/save/"*.txt "$d/last-game.log" seen/first/; rm "$d/save/log.txt"; cp "$here/chat.txt" "$d/touch.txt"; xcrun simctl launch "$id" $app -dpad.on 0
shot 3 3 chat; shot 4 .7 closed; for i in $(seq 90); do ! grep -q " panel 1" "$d/save/log.txt" || break; sleep .5; done; sleep 1; xcrun simctl io "$id" screenshot seen/party.png; sleep 9
grep "keyboard" "$d/last-game.log"; [ "$(grep -c "keyboard takes [1-9]" "$d/last-game.log")" -ge 2 ] || { echo "WRONG: the keyboard did not come twice"; exit 1; }
python3 "$here/check.py" "$d/save" chat
[ -z "${INSIDE:-}" ] || exit 0
# ---- and the benchmark before the first PLAY: it measures, shows what it found (nobody walks in our program, so it recommends nothing), and Keep mine leads to the game
xcrun simctl terminate "$id" $app; mkdir -p seen/second; cp "$d/save/"*.txt "$d/last-game.log" seen/second/; rm -r "$d/save" "$d/env.txt" "$d/touch.txt"; b="$h/game/benchmark.json"; rm -f "$b"
SIMCTL_CHILD_NO_SOUND=${NO_SOUND:-} xcrun simctl launch "$id" $app -dpad.on 0; sleep 5; xcrun simctl io "$id" screenshot seen/testing.png
for i in $(seq 170); do ! ls "$h"/game/tmp*/report 2> /dev/null || break; sleep 1; done; sleep 3; xcrun simctl io "$id" screenshot seen/results.png; cp "$b" seen/benchmark.json; cat "$h"/game/tmp*/report || true
grep -q '"scenario"' "$b" && grep -q '"status": "ready"' "$b" || { cat "$b" "$d/last-game.log"; echo "WRONG: the benchmark measured nothing"; exit 1; }
[ ! -e "$d/save/own.txt" ] || { echo "WRONG: the benchmark writes among the player's files"; exit 1; }
for f in "$h"/game/tmp*/; do echo keep > "$f/choice"; done; for i in $(seq 60); do [ ! -s "$d/save/now.txt" ] || break; sleep 1; done; xcrun simctl io "$id" screenshot seen/kept.png
grep '"status"' "$b"; grep -q '"status": "kept"' "$b" && [ -s "$d/save/now.txt" ] || { cat "$d/last-game.log"; echo "WRONG: Keep mine does not lead to the game"; exit 1; }
echo "the benchmark: all right"
