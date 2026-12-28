#!/bin/bash
# port/android/build/test.sh: settings.py on a new phone, unfolded, folded again, and after the player chose a shape; the saves' backup; driver packages, good and bad
set -e; s=$(cd "$(dirname "$0")/../tools" && pwd)/settings.py; d=$(mktemp -d); trap 'rm -r "$d"' EXIT; mkdir "$d/kit"
is() { python3 "$s" "$d/kit" "$1"; a=$(python3 -c 'import json,sys; print(round(json.load(open(sys.argv[1]))["Aspect"], 3))' "$d/kit/settings.json"); [ "$a" = "$2" ] || { echo "$1: $a, not $2"; exit 1; }; }
is 2400x1080 2.222; is 2400x1080 2.222; is 2208x1840 1.333; is 2400x1080 2.222
echo '{"Aspect": 1.7777778, "Volume": 7}' > "$d/kit/settings.json"; is 2208x1840 1.778; is 2400x1080 1.778; grep -q '"Volume": 7' "$d/kit/settings.json"
echo '{broken' > "$d/kit/settings.json"; python3 "$s" "$d/kit" 2400x1080; grep -q broken "$d/kit/settings.json"; echo "settings.py: fine"
# Android has org.json itself, a PC has not
curl -fsS -m 60 https://repo1.maven.org/maven2/org/json/json/20250517/json-20250517.jar -o "$d/json.jar"; echo "3ea61b2a06e31edf1c91134fe9106b0ebb16628be169f3db75bc7a2b06b45796  $d/json.jar" | sha256sum -c --quiet
j=$(dirname "$s")/../java/io/github/mitch030504/sm64ds; mkdir "$d/saves" "$d/driver" "$d/cls"; javac -cp "$d/json.jar" -d "$d/cls" "$j/Saves.java" "$j/Driver.java"
for c in Saves:saves Driver:driver; do java -ea -cp "$d/json.jar:$d/cls" io.github.mitch030504.sm64ds.${c%:*} "$d/${c#*:}"; done
