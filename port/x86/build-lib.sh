#!/bin/bash
# build-lib.sh DIR [-O1|-O2|-O3] [walk_window]: compile the C in DIR (made by x86c.py): DIR/walk_window, the game, and DIR/test.so for difftest.py. S=-fsanitize=address: watch over the memory of the files that are not translated.
# It is the headset's; with P=phone the phone's, to try things on a PC: its screen is a picture in memory (SM64_HOST_SHOTS saves it, android/native/testaid.c).
# P=linux is the desktop's: the same with a window (linux/window.c).
# Needs clang, ninja, glslc, SDL2, Vulkan, curl, openssl, X11.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); cd "$1"; O=${2:--O2}; X=${X:-}; S=${S:-}; P=${P:-headset}; mkdir -p obj spv
H="-D_GNU_SOURCE=1 -I$here -I$here/host -Ispv -I$here/../third_party/stb $(pkg-config --cflags sdl2)"
if [ "$P" != headset ]; then
  n=$here/../android/native; H="-I$n $H"; vk=1.1; shaders="$n/gx.vert: $n/gx.frag: $n/gx.frag:_z $n/full.vert: $n/compose.frag:"
  parts="$here/draw_game.c $n/host.c $n/picture.c $n/gx_vk.c $n/driver.c $n/moves.c $n/second.c $n/testaid.c"
  clip=clip; [ "$P" = phone ] || { clip=; parts="$parts $here/../linux/window.c"; H="-DHOST_WINDOW $H"; }
else
  w=$(cd "$here/../wasm" && pwd); n=$w/host_frame; H="-DHOST_FRAME -I$w/host_common -I$w/host_linux -I$n $H -I${OPENXR_INCLUDE:-/usr/include}"; vk=1.3; shaders="$n/gx.vert: $n/gx.frag: $n/full.vert: $n/gx.vert:_vr $n/gx.frag:_vr"
  clip=clip; parts="$here/host.c $here/vr_game.c $n/vr.c $n/vr_view.c $n/moves.c $n/gx_vk.c $n/xr.c $n/keys.c $w/host_linux/port_sdl.c $w/host_common/testaid.c"
fi
# -ffp-contract=off: a multiply and an add stay two roundings, as in the original
# semantic-interposition, patchable-function-entry: no function is built into another, and each starts with room for a jump: a mod may change it (mods.c)
F="-fPIC -std=gnu11 -fsemantic-interposition -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-math-errno -ftrapping-math -I$here -I."
# PLAIN=1: what iOS will run, on Linux (plain.h): the memory's place is found when it starts, and the rest of what iOS wants
if [ -n "${PLAIN:-}" ]; then
  sed 's|^#define X86_AT .*|extern u8 *const x86_at_const __asm__("x86_at");\n#define X86_MOVES "x86_at"\n#define X86_AT ((u64)(uintptr_t)x86_at_const)|' "$here/cpu.h" > cpu.h.new; cmp -s cpu.h.new cpu.h || cp cpu.h.new cpu.h; rm cpu.h.new; F="-DPLAIN -D_GNU_SOURCE= -Wno-macro-redefined -include cpu.h $F"
fi
{ echo "cc = ${CC:-clang}"; echo "f = $F"
  echo 'rule c'; echo ' command = $cc $f $o -MMD -MF $out.d -c $in -o $out'; echo ' depfile = $out.d'; echo ' deps = gcc'; echo ' description = $in'
  echo 'rule so'; echo ' command = $cc -shared -Wl,-Bsymbolic -o $out $in -lm'; echo ' description = $out'
  echo 'rule exe'; echo " command = \$cc $S -rdynamic -o \$out \$in -lm -lpthread -ldl -lvulkan -lcurl -lcrypto -lX11 $(pkg-config --libs sdl2)"; echo ' description = $out'
  o=; for s in x[0-9]*.c table.c; do
    obj=obj/${s%.c}.o; o="$o $obj"
    if [ "${REUSE_GAME:-}" != 1 ] || [ ! -s "$obj" ]; then
      echo "build $obj: c $s"; echo " o = $O -w -fpatchable-function-entry=4"
    fi
  done
  echo 'rule spv'; echo " command = glslc --target-env=vulkan$vk -O -mfmt=c \$d -MD -MF \$out.d -o \$out \$in"; echo ' depfile = $out.d'
  v=; for s in $shaders; do t=$(basename "${s%:*}"); i=${t%.*}${s##*:}.${t##*.}.inc; echo "build spv/$i: spv ${s%:*}"; [ -z "${s##*:}" ] || { d=${s##*:_}; echo " d = -D${d^^}"; }; v="$v spv/$i"; done
  h=; for s in $parts; do i=$(basename "$s" .c); echo "build obj/$i.o: c $s ||$v"; echo " o = -O2 -g -Wall -Wno-unused-parameter $H $S"; h="$h obj/$i.o"; done
  for s in cpu testlib win win_file win_ui win_net mods $clip; do echo "build obj/$s.o: c $here/$s.c"; echo " o = -O2 -g -Wall -Wextra -Wno-format-truncation $X $S"; done
  echo "build test.so: so$o obj/cpu.o obj/testlib.o"; echo "build walk_window: exe$o obj/cpu.o obj/win.o obj/win_file.o obj/win_ui.o obj/win_net.o obj/mods.o${clip:+ obj/clip.o}$h"; echo "default test.so walk_window"; } > build.ninja
if [ "${SCREEN_ONLY:-}" != 1 ]; then
  rm -f walk_window          # a build that fails leaves none, and the last line says so
  nice ninja -j "${J:-6}" "${@:3}" 2>&1 | sed -E '/^\[[0-9]+\/[0-9]+\] [^ ]+$/d' | tail -60 | cut -c1-300
fi
if [ "$P" = headset ]; then         # the launcher's screen in the headset, of the same parts; without it the launcher is a window as ever
  rm -f screen
  if ! pkg-config --print-errors --exists x11 xext xtst xdamage 2> screen.failed; then
    :
  elif ! ${CC:-clang} -std=gnu11 -O2 -Wall -Wno-unused-parameter $H "$here/launcher/screen.c" obj/{xr,vr,vr_view,moves,gx_vk,keys}.o -o screen -lvulkan -lX11 -lXext -lXtst -lXdamage -lm -lpthread -ldl; then
    rm -f screen; echo "viewer link failed; the game can still run flat" > screen.failed
  else
    rm -f screen.failed
  fi
fi
[ "${SCREEN_ONLY:-}" = 1 ] || ls -la walk_window
