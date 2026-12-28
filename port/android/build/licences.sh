#!/bin/bash
# port/android/build/licences.sh: the licences of everything the app brings along that is not ours, as $A/assets/LICENSES.txt (run after tools.sh and net10.sh)
set -e; . "$(dirname "$0")/env.sh"; t=$A/tools; u=$t/all/data/data/com.termux/files/usr/share/doc; mkdir -p $A/assets; o=$A/assets/LICENSES.txt; x=$(mktemp -d "$A/x.XXXX"); trap 'rm -rf "$x"' EXIT
part() { printf '\n\n================================================================\n%s\n================================================================\n\n' "$1"; shift; for f in "$@"; do [ -s "$f" ] || { echo "$f is missing" >&2; exit 1; }; tr -d '\r' < "$f"; echo; done; }
{ echo "What this app brings along. None of it is changed; the programs come from Termux's packages (https://github.com/termux/termux-packages), whose recipes name the"
  echo "sources. libiconv is under the LGPL: a library file of its own (dev/usr/lib/libiconv.so in the app's folder) that may be replaced; source: https://ftp.gnu.org/pub/gnu/libiconv/"
  while read -r _ _ n v; do case $n in clang | libcompiler-rt | lld) part "$n $v: see libllvm";; termux-licenses) ;; zstd) part "$n $v: used under its BSD licence, Copyright (c) Meta Platforms, Inc. and affiliates; https://github.com/facebook/zstd/blob/dev/LICENSE";; liblzma) part "$n $v (the library only)" $u/$n/COPYING;; *) part "$n $v" $(for f in $u/$n/*; do [ ! -L $f ] || f=${u%doc}LICENSES/$(basename $(readlink $f)); [[ $f == *GPL-3* ]] || echo $f; done);; esac; done < $t/list
  for p in nuget/*.nupkg; do case $p in *runtime.aot.*) continue;; *runtime.linux-bionic*) [[ $p == *$RID* ]] || continue;; esac; unzip -qop "$p" '*.nuspec' > $x/nuspec; n=$(sed -n 's/.*<id>\(.*\)<\/id>.*/\1/p' $x/nuspec); v=$(sed -n 's/.*<version>\(.*\)<\/version>.*/\1/p' $x/nuspec | head -1)
      l=$(unzip -Z1 "$p" | grep -iE '^(LICENSE|THIRD-PARTY-NOTICES)[^/]*$' || true); rm -rf $x/lic; mkdir -p $x/lic; [ -z "$l" ] || unzip -qoj "$p" $l -d $x/lic
      if [ -n "$l" ]; then part "$n $v" $x/lic/*; else part "$n $v"; sed -n 's/.*<license[^>]*>\(.*\)<\/license>.*/\1 licence/p; s/.*<projectUrl>\(.*\)<\/projectUrl>.*/\1/p; s/.*<copyright>\(.*\)<\/copyright>.*/\1/p' $x/nuspec; fi; done
  part "Android NDK: Bionic, libc++ and compiler-rt" "$NDK/NOTICE"; part "curl" $A/net/c/COPYING; part "OpenSSL (in the game itself)" $A/net/o/LICENSE.txt
} > $o; wc -c $o; grep -c '^====' $o
