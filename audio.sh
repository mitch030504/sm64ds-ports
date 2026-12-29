#!/bin/bash
# which simulators of this machine have sound?
xcodebuild -version | head -1; sw_vers -productVersion; echo "the Mac's own sound devices:"; system_profiler SPAudioDataType | grep -E "^ {8}[A-Za-z]|Default|Transport" ; xcrun simctl list runtimes | grep iOS
xcrun -sdk iphonesimulator clang -target arm64-apple-ios16.0-simulator -fobjc-arc audio.m -framework AudioToolbox -framework AVFAudio -framework Foundation -framework CoreFoundation -o audio
xcrun simctl list devices available -j | python3 -c '
import json, re, sys
for r, l in json.load(sys.stdin)["devices"].items():
    d = [d for d in l if re.fullmatch(r"iPhone \d+( Pro)?", d["name"])]
    if "iOS" in r and d: print(d[-1]["udid"], r.split(".")[-1])' | tail -1 | while read -r id what; do
    echo "== $what"; xcrun simctl boot "$id"; xcrun simctl bootstatus "$id" -b > /dev/null; for how in "" session; do echo "-- ${how:-plain}"; ( xcrun simctl spawn "$id" "$PWD/audio" $how 2>&1 & p=$!; for i in $(seq 25); do kill -0 $p 2> /dev/null || break; sleep 1; done; kill $p 2> /dev/null; wait $p; echo "ended with $? after $i s" ) < /dev/null; done; xcrun simctl shutdown "$id"
done
