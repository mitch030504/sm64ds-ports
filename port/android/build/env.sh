# port/android/build/env.sh: which processor: A=aarch64 (phones) or x86_64 (the emulator, Chromebooks), and what each tool calls it. Every script here works in the current folder, with a folder per processor
export A=${A:-aarch64} NDK=${NDK:-$HOME/Android/Sdk/ndk/27.2.12479018} SDK=${SDK:-$HOME/Android/Sdk}
export PORT=${PORT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}
case $A in aarch64) ABI=arm64-v8a RID=linux-bionic-arm64 OSSL=android-arm64;; x86_64) ABI=x86_64 RID=linux-bionic-x64 OSSL=android-x86_64;; *) echo "A=$A?"; exit 2;; esac
T=$NDK/toolchains/llvm/prebuilt/linux-x86_64; CC="$T/bin/$A-linux-android29-clang"
mkdir -p "$A"
