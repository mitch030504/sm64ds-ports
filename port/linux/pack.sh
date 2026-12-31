#!/bin/bash
# port/linux/pack.sh OUT VERSION: OUT/dev (build.sh) as one file, OUT/SM64DS-linux-x86_64.AppImage
set -euo pipefail
port=$(cd "$(dirname "$0")/.." && pwd); O=$(cd "$1" && pwd) version=$2; D=$O/dl a=$O/app; out=$O/SM64DS-linux-x86_64.AppImage
q=$(command -v mksquashfs || true)
if [ -z "$q" ]; then                                       # out of AppImage's own tool, which brings one
    [ -e "$D/appimagetool" ] || curl -fsSL -o "$D/appimagetool" https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
    echo "ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0  $D/appimagetool" | sha256sum -c --quiet; chmod +x "$D/appimagetool"
    [ -d "$O/tool/squashfs-root" ] || (cd "$O/tool"; "$D/appimagetool" --appimage-extract > /dev/null); q=$O/tool/squashfs-root/usr/bin/mksquashfs
fi
rm -rf "$a"; mkdir "$a"; cp -rl "$O/dev" "$a/dev"; cp "$port/x86/launcher/icon.svg" "$a/sm64ds-ports.svg"; cp "$port/x86/launcher/icon.svg" "$a/.DirIcon"; cp "$port/../LICENSE" "$port/../CREDITS.md" "$a/"; cp "$O/LICENSES.txt" "$a/"
printf '%s\n' '#!/bin/sh' 'exec "$APPDIR/dev/python/bin/python3" -I "$APPDIR/dev/src/port/linux/start.py" "$@"' > "$a/AppRun"; chmod +x "$a/AppRun"
printf '%s\n' '[Desktop Entry]' Type=Application 'Name=Super Mario 64 DS' 'Comment=The unofficial Linux version of the PC port' Exec=AppRun Icon=sm64ds-ports 'Categories=Game;' StartupWMClass=sm64ds-ports "X-AppImage-Version=$version" > "$a/sm64ds-ports.desktop"
"$q" "$a" "$O/fs" -root-owned -noappend -comp zstd -Xcompression-level 19 -b 1M -quiet -no-progress > /dev/null
"$port/linux/appimage.sh" "$D/runtime" "$O/fs" "$out" "${out##*/}"
rm -rf "$O/fs" "$a"
