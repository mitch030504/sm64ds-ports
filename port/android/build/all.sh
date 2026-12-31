#!/bin/bash
# port/android/build/all.sh DIR: the app from nothing, in DIR: DIR/sm64ds-aarch64.apk for phones and tablets (A=x86_64 for the emulator), about 5 minutes and 3 GB. Needs the Android SDK (platform 36, build-tools 36.1.0) and NDK 27.2.12479018, a JDK 17 or newer, the .NET SDK 10 or newer,
# cmake, ninja, perl, python3 with pip, curl, zip and gh. For a release: VERSION and KEY, see apk.sh. The parts can also be run one at a time, each in DIR
set -e; b=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; cd "$1"
if [ -n "${NET_ARCHIVE:-}" ]; then
    [ "${A:-aarch64}" = aarch64 ]; mkdir -p aarch64/net; tar xf "$NET_ARCHIVE" -C aarch64/net
else "$b/net.sh"; fi
"$b/tools.sh"; "$b/dev.sh"; "$b/licences.sh"; "$b/apk.sh" --built
