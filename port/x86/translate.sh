#!/bin/bash
# translate.sh KIT OUT [GAME_ID]: build in OUT.part. Keep the working game until its replacement links.
set -eo pipefail
here=$(cd "$(dirname "$0")" && pwd); kit=$1 out=$2 part=$2.part
exec > "$out.log" 2>&1
trap 'rc=$?; [ $rc = 0 ] || echo "translate.sh: failed ($rc)"' EXIT
if [ ! -d "$out" ] && [ -d "$out.previous" ]; then mv "$out.previous" "$out"; fi
key=$({ "${CC:-clang}" --version && sha256sum "$here"/{x86c.py,cpu.h,hooks.txt,build-lib.sh} "$kit"/walk_window.{exe,symtab}; } | sha256sum)
if [ "$(cat "$part/base.id" 2>/dev/null)" != "$key" ] || [ "$(cat "$part/game.id" 2>/dev/null)" != "${3:-}" ]; then rm -rf "$part"; fi
mkdir -p "$part/obj"
echo "$key" > "$part/base.id"
echo "${3:-}" > "$part/game.id"
reuse=0
if [ "$(cat "$out/base.id" 2>/dev/null)" = "$key" ] && [ ! -f "$out/benchmark-both" ] &&
    [ -s "$out/table.c" ] && [ -s "$out/x000.c" ] && [ -f "$out/image.bin" ] && [ -f "$out/names.txt" ] &&
    [ -s "$out/funcs.h" ] && [ -s "$out/hooks.h" ] && [ -s "$out/compiler.json" ]; then
    # Ninja would see new header timestamps after every install. Only reuse
    # the translation, never native objects or shaders from the old version.
    cp -p "$out"/{x[0-9]*.c,table.c,*.h,image.bin,names.txt,compiler.json} "$part/"
    for o in "$out"/obj/{x[0-9]*.o,table.o}; do
        if [ -s "$o" ]; then cp -p "$o" "$part/obj/"; fi
    done
    if [ -f "$out/benchmark.json" ]; then cp "$out/benchmark.json" "$part/"; fi
    reuse=1
else
    "${PYTHON:-python3}" "$here/x86c.py" "$kit" "$part" -j "${J:-6}"
fi
trial=$(J=${J:-6} "${PYTHON:-python3}" "$here/tune.py" "$part" "$key" | tee "$part/profile.log" | tail -1)
cat "$part/profile.log"
read -r opt jobs <<< "$trial"
REUSE_GAME=$reuse J=$jobs "$here/build-lib.sh" "$part" "$opt" walk_window
[ -x "$part/walk_window" ] || exit 1
rm -rf "$out.previous"
if [ -d "$out" ]; then mv "$out" "$out.previous"; fi
if ! mv "$part" "$out"; then [ ! -d "$out.previous" ] || mv "$out.previous" "$out"; exit 1; fi
rm -rf "$out.previous"
