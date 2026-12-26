#!/bin/bash
# build-lib.sh DIR [-O1|-O2]: compile the C in DIR (made by x86c.py) for this PC, to try things without a phone: DIR/walk_window, the game, whose
# screen is a picture in memory (SM64_HOST_SHOTS saves it, android/native/testaid.c), and DIR/test.so for difftest.py.
# S=-fsanitize=address: watch over the memory of the files that are not translated. Needs clang, ninja, glslc, SDL2, Vulkan, curl, openssl, X11.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); cd "$1"; O=${2:--O1}; X=${X:-}; S=${S:-}; mkdir -p obj spv
n=$here/../android/native; H="-I$here -I$here/host -Ispv -I$n -I$here/../third_party/stb $(pkg-config --cflags sdl2)"
# -ffp-contract=off: a multiply and an add stay two roundings, as in the original
# semantic-interposition, patchable-function-entry: no function is built into another, and each starts with room for a jump: a mod may change it (mods.c)
F="-fPIC -std=gnu11 -fsemantic-interposition -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -I$here -I."
{ echo "cc = ${CC:-clang}"; echo "f = $F"
  echo 'rule c'; echo ' command = $cc $f $o -MMD -MF $out.d -c $in -o $out'; echo ' depfile = $out.d'; echo ' deps = gcc'; echo ' description = $in'
  echo 'rule so'; echo ' command = $cc -shared -Wl,-Bsymbolic -o $out $in -lm'; echo ' description = $out'
  echo 'rule exe'; echo " command = \$cc $S -rdynamic -o \$out \$in -lm -lpthread -ldl -lvulkan -lcurl -lcrypto -lX11 $(pkg-config --libs sdl2)"; echo ' description = $out'
  o=; for s in x[0-9]*.c table.c; do echo "build obj/${s%.c}.o: c $s"; echo " o = $O -w -fpatchable-function-entry=4"; o="$o obj/${s%.c}.o"; done
  echo 'rule spv'; echo ' command = glslc --target-env=vulkan1.1 -O -mfmt=c -MD -MF $out.d -o $out $in'; echo ' depfile = $out.d'
  v=; for s in gx.vert gx.frag full.vert compose.frag; do echo "build spv/$s.inc: spv $n/$s"; v="$v spv/$s.inc"; done
  h=; for s in host picture gx_vk moves testaid; do echo "build obj/$s.o: c $n/$s.c ||$v"; echo " o = -O2 -g -Wall -Wno-unused-parameter $H $S"; h="$h obj/$s.o"; done
  echo "build obj/draw_game.o: c $here/draw_game.c"; echo " o = -O2 -g -Wall -Wno-unused-parameter $H $S"
  for s in cpu testlib win win_file win_ui win_net mods clip; do echo "build obj/$s.o: c $here/$s.c"; echo " o = -O2 -g -Wall -Wextra -Wno-format-truncation $X $S"; done
  echo "build test.so: so$o obj/cpu.o obj/testlib.o"; echo "build walk_window: exe$o obj/cpu.o obj/win.o obj/win_file.o obj/win_ui.o obj/win_net.o obj/mods.o obj/clip.o obj/draw_game.o$h"; echo "default test.so walk_window"; } > build.ninja
nice ninja -j "${J:-8}" 2>&1 | grep -vE '^\[[0-9]+/[0-9]+\] [^ ]+$' | tail -60 | cut -c1-300 || true
ls -la walk_window
