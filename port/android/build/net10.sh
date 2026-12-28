#!/bin/bash
# port/android/build/net10.sh OUT: into the folder OUT: dotnet/ (.NET for Android with what Microsoft leaves out of that package: its list of files), launcher/ (what Tango's launcher needs on Android: Skia and HarfBuzz in its versions, Avalonia's part without a window system, our screen for it: port/android/launcher, hook.dll). Nothing of Tango's
set -e; . "$(dirname "$0")/env.sh"; o=$(readlink -f "$1"); V=10.0.16; c=nuget; mkdir -p $c; x=$(mktemp -d "$A/x.XXXX"); trap 'rm -rf "$x"' EXIT
get() { [ -e "$c/$1.$2.nupkg" ] || { curl -fsS -m 200 "https://api.nuget.org/v3-flatcontainer/$1/$2/$1.$2.nupkg" -o "$c/part" && mv "$c/part" "$c/$1.$2.nupkg"; }; }
get microsoft.netcore.app.runtime.$RID $V; get skiasharp.nativeassets.android 3.119.4; get harfbuzzsharp.nativeassets.android 8.3.1.3; get avalonia.headless 12.1.3; get avalonia 12.1.3
f=$o/dotnet/shared/Microsoft.NETCore.App/$V; l=$o/launcher; mkdir -p "$f" "$o/dotnet/host/fxr/$V" "$l"
unzip -qoj $c/microsoft.netcore.app.runtime.$RID.$V.nupkg 'runtimes/*/lib/net10.0/*' 'runtimes/*/native/*.so' 'runtimes/*/native/*.dll' -d "$f"; mv "$f/libhostfxr.so" "$o/dotnet/host/fxr/$V/"
python3 -I - "$f" $V $RID <<'P'
import json, os, sys
f, v, rid = sys.argv[1:]; n = "Microsoft.NETCore.App/" + v; t = ".NETCoreApp,Version=v10.0"
own = sorted(x for x in os.listdir(f) if x.endswith((".dll", ".so")))
json.dump({"runtimeTarget": {"name": t + "/" + rid, "signature": ""}, "compilationOptions": {}, "targets": {t: {}, t + "/" + rid: {n: {
    "runtime": {x: {} for x in own if x.endswith(".dll")}, "native": {x: {} for x in own if x.endswith(".so")}}}},
    "libraries": {n: {"type": "package", "serviceable": True, "sha512": ""}}}, open(f + "/Microsoft.NETCore.App.deps.json", "w"))
P
for n in SkiaSharp HarfBuzzSharp; do p=$(ls $c/${n,,}.nativeassets.android.*.nupkg); i=$(unzip -Z1 "$p" | grep -E "(${ABI}|${RID/bionic/android}|android-${RID##*-})/.*lib$n\.so$|\.aar$" | head -1)
    case $i in *.aar) unzip -qop "$p" "$i" > "$x/a.zip"; unzip -qoj "$x/a.zip" "jni/$ABI/lib$n.so" -d "$l";; *) unzip -qoj "$p" "$i" -d "$l";; esac; [ -s "$l/lib$n.so" ]; done
unzip -qoj $c/avalonia.headless.12.1.3.nupkg 'lib/net10.0/Avalonia.Headless.dll' -d "$l"
mkdir -p "$x/av" "$x/s"; unzip -qoj $c/avalonia.12.1.3.nupkg 'lib/net10.0/*.dll' -d "$x/av"; cp "$l/Avalonia.Headless.dll" "$x/av/"
cp "$PORT"/android/launcher/* "$x/s/"; (cd "$x/s"; DOTNET_CLI_TELEMETRY_OPTOUT=1 AVALONIA=$PWD/../av AVALONIA_VERSION=12.1.3 nice dotnet build -nodeReuse:false -p:UseSharedCompilation=false -c Release -v q --nologo -o out Screen.csproj 2>&1 | grep -E "error" | sort -u | grep -v " 0 Error" || true); cp "$x/s/out/Avalonia.X11.dll" "$l/"
cp "$PORT"/x86/launcher/hook "$x/hook" -r; (cd "$x/hook"; DOTNET_CLI_TELEMETRY_OPTOUT=1 nice dotnet build -nodeReuse:false -p:UseSharedCompilation=false -c Release -v q --nologo -o out hook.csproj 2>&1 | grep -E "error" | sort -u | grep -v " 0 Error" || true); cp "$x"/hook/out/hook.{dll,runtimeconfig.json} "$l/"; ls "$l"
# compiled ahead: this .NET is Mono, which otherwise compiles all of it anew at every start of the launcher. What the launcher loads, from the public packages, which are the files Tango's has; for other files
# Mono passes these by and compiles as before. --no-relax: Mono changes the jumps in them itself and wants them as it wrote them. Not worth it: the launcher itself (0.1 s, and only with Windows Forms beside it)
m=microsoft.netcore.app.runtime.aot.linux-x64.cross.${RID/linux-bionic/android}; get $m $V; for p in avalonia.skia avalonia.themes.fluent avalonia.harfbuzz; do get $p 12.1.3; done; get skiasharp 3.119.4; get harfbuzzsharp 8.3.1.3
mkdir -p "$x/aot" "$x/in" "$x/so"; unzip -qoj $c/$m.$V.nupkg 'tools/*' -d "$x/aot"; chmod +x "$x"/aot/*
for p in avalonia avalonia.skia avalonia.themes.fluent avalonia.harfbuzz; do unzip -qoj $c/$p.12.1.3.nupkg 'lib/net10.0/*.dll' -d "$x/in"; done; unzip -qoj $c/skiasharp.3.119.4.nupkg 'lib/net10.0/SkiaSharp.dll' -d "$x/in"; unzip -qoj $c/harfbuzzsharp.8.3.1.3.nupkg 'lib/net8.0/HarfBuzzSharp.dll' -d "$x/in"
cp "$f"/*.dll "$l"/{Avalonia.Headless,Avalonia.X11,hook}.dll "$x/in/"
ahead() { (cd "$x"; MONO_PATH=in LD_LIBRARY_PATH=aot nice aot/mono-aot-cross --aot=mtriple=$A-linux-android,asmonly,nodebug,outfile=so/$1.s in/$1.dll && nice "$CC" -shared -nostdlib -Wl,--no-relax -Wl,-soname,$1.dll.so -Wl,-z,max-page-size=16384 -s -o so/$1.dll.so so/$1.s) > "$x/so/$1.log" 2>&1 || { echo "not compiled ahead: $1" >&2; tail -3 "$x/so/$1.log" >&2; exit 255; }; }
export -f ahead; export x CC A; system="System.Private.CoreLib System.Private.Uri System.Runtime System.Runtime.InteropServices System.Collections System.Collections.Concurrent System.Collections.Specialized System.Collections.NonGeneric System.Linq System.Memory System.Threading System.ObjectModel System.Console System.ComponentModel System.ComponentModel.Primitives System.ComponentModel.TypeConverter System.Diagnostics.Process System.IO.MemoryMappedFiles System.Net.Http System.Text.Json System.Text.Encodings.Web"
ours="Avalonia.Base Avalonia.Controls Avalonia.Skia Avalonia.Themes.Fluent Avalonia.Markup Avalonia.Markup.Xaml Avalonia.OpenGL Avalonia.HarfBuzz Avalonia.Headless Avalonia.X11 SkiaSharp HarfBuzzSharp hook"
x=$(readlink -f "$x"); printf '%s\n' $system $ours | xargs -P 6 -I{} bash -c 'ahead {}'
for n in $system; do cp "$x/so/$n.dll.so" "$f/"; done; for n in $ours; do cp "$x/so/$n.dll.so" "$l/"; done; du -ch "$f"/*.dll.so "$l"/*.dll.so | tail -1
