#!/bin/bash
# port/ios/test/own.sh OUT: own.c as OUT/kit (a folder like the game's: walk_window.exe, .symtab) and translated in OUT/c, with the names our C wants of the game and this program has not. Needs mingw's 32-bit gcc and capstone.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); x86=$here/../../x86; mkdir -p "$1/kit" "$1/c"; cd "$1"
i686-w64-mingw32-gcc -O1 -std=gnu11 -Wall -march=pentium4 -mfpmath=sse -msse2 -fno-jump-tables -fno-builtin -fno-toplevel-reorder -fno-asynchronous-unwind-tables -fno-stack-protector -mno-stack-arg-probe -nostdlib -Wl,-e,_start@0 -Wl,--subsystem,windows -Wl,--disable-dynamicbase -Wl,--image-base,0x10000000 \
  "$here/own.c" -lkernel32 -luser32 -lgdi32 -lwinmm -lxinput1_4 -o kit/walk_window.exe
# at_ALIAS is under the name that hooks.txt has for ALIAS
i686-w64-mingw32-nm kit/walk_window.exe | awk -v "hooks=$x86/hooks.txt" 'BEGIN {while ((getline l < hooks) > 0) {split(l, f, " "); if (f[1] == "hook" || f[1] == "data") name["_at_" f[2]] = f[3]}}
  $3 in name {print name[$3] "\t" $1; next} $2 ~ /^[Tt]$/ && $3 !~ /^\./ {print $3 "\t" $1}' > kit/walk_window.symtab
python3 "$x86/x86c.py" kit c -j 2 2>&1 | grep -v 'is not in this release'
python3 - "$x86" c/hooks.h <<'P'
import re, sys
h, new = open(sys.argv[2]).read(), []
for l in open(sys.argv[1] + "/hooks.txt"):
    l = l.split("#")[0].split()
    if l and l[0] == "hook" and "ORIG_%s " % l[1] not in h: new.append("static __attribute__((unused)) void ORIG_%s(Cpu *c) { (void)c; __builtin_trap(); }\n" % l[1])
    if l and l[0] == "data" and "AT_%s " % l[1] not in h: new.append("#define AT_%s 0u\n" % l[1])
with open(sys.argv[2], "a") as f: f.write("/* own.sh: this program has none of these */\n" + "".join(new))
P
