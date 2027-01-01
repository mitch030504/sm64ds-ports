#!/bin/bash
# port/ios/launcher/net.sh PART OUT: .NET and Avalonia for Tango's launcher on an iPhone, from public packages. Nothing of Tango's is in it: phone/launcher.py takes the launcher itself from the player's own copy.
#   il OUT       on Linux or a Mac, with .NET's SDK: OUT/net (bcl/ .NET's own files, l/ Avalonia and ours, w/ the names of Windows' files the launcher refers to), OUT/lib (Mono, Skia, HarfBuzz, the compiler), OUT/cross
#   native OUT   on a Mac: compiles them ahead: OUT/lib/net.dylib and libmonosgen-2.0.dylib. OUT/net/names: what is in it
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); port=${here%/ios/*}; mkdir -p "$2"; cd "$2"; O=$PWD V=10.0.16 A=12.1.3
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
case $1 in
il)
    rm -rf o  # local AOT objects belong to the previous managed inputs
    t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; mkdir -p pkg net/{bcl,l,w} lib cross "$t/av"
    while read -r sum name v; do                                    # PACKAGE.VERSION.nupkg as $t/PACKAGE
        p=pkg/$name.$v.nupkg
        if ! echo "$sum  $p" | shasum -a 256 -c - > /dev/null 2>&1; then rm -f "$p" "$p.part"; curl -fsSL --retry 3 -m 300 -o "$p.part" "https://api.nuget.org/v3-flatcontainer/$name/$v/$name.$v.nupkg"; echo "$sum  $p.part" | shasum -a 256 -c - > /dev/null || { echo "$name $v: $(shasum -a 256 "$p.part")"; exit 1; }; mv "$p.part" "$p"; fi
        mkdir -p "$t/$name"; unzip -qo "$p" -d "$t/$name"
    done < "$here/packages.txt"
    cp "$t"/avalonia*/lib/net10.0/*.dll "$t/av/"; cp "$t"/skiasharp/lib/net10.0/SkiaSharp.dll "$t"/harfbuzzsharp/lib/net8.0/HarfBuzzSharp.dll "$t"/microcom.runtime/lib/net8.0/MicroCom.Runtime.dll "$t/av/"
    ours() { (cd "$t/$1"; AVALONIA=$t/av AVALONIA_VERSION=$A nice dotnet build -nodeReuse:false -p:UseSharedCompilation=false -c Release -v q "${@:3}" -o out "$2.csproj" > log 2>&1 || { grep -E "error" log | sort -u; exit 1; }); }
    mkdir "$t"/{screen,desktop,process}; cp "$port"/android/launcher/* "$here/Eagl.cs" "$t/screen/"; cp "$here"/Desktop.* "$port/android/launcher/avalonia.snk" "$t/desktop/"; cp "$here"/{Process.*,ms.snk} "$t/process/"; cp -r "$port/x86/launcher/hook" "$t/hook"
    ours screen Screen -p:DefineConstants=IOS; cp "$t/screen/out/Avalonia.X11.dll" "$t/av/"; ours desktop Desktop; cp "$t/desktop/out/Avalonia.Desktop.dll" "$t/av/"; ours process Process; ours hook hook
    r=$t/microsoft.netcore.app.runtime.mono.ios-arm64/runtimes/ios-arm64; cp "$r"/lib/net10.0/*.dll net/bcl/; cp "$r/native/System.Private.CoreLib.dll" "$t/process/out/System.Diagnostics.Process.dll" net/bcl/
    for n in Base Controls Dialogs HarfBuzz Headless Markup Markup.Xaml Metal OpenGL Remote.Protocol Skia Themes.Fluent Vulkan X11 Desktop; do cp "$t/av/Avalonia.$n.dll" net/l/; done; cp "$t"/av/{Avalonia,SkiaSharp,HarfBuzzSharp,MicroCom.Runtime}.dll "$t/hook/out/hook.dll" net/l/
    python3 - "$t/microsoft.windowsdesktop.app.ref/ref/net10.0" net/w <<'P'
import sys                                                          # Microsoft's reference files have the names and no code; .NET would not load them for the attribute that says so: it gets another name
for n in "Microsoft.Win32.SystemEvents System.Drawing.Common System.Private.Windows.Core System.Private.Windows.GdiPlus System.Windows.Forms System.Windows.Forms.Primitives".split():
    b = open("%s/%s.dll" % (sys.argv[1], n), "rb").read(); a = b"\0ReferenceAssemblyAttribute\0"
    if b.count(a) != 1: sys.exit(n + ": not a reference file?")
    open("%s/%s.dll" % (sys.argv[2], n), "wb").write(b.replace(a, b"\0ReferenceAssemblyAttributf\0"))
P
    cp "$r"/native/libSystem.*.dylib lib/; cp "$r"/native/libmonosgen-2.0.a "$r"/native/libmono-component-{marshal-ilgen,debugger-stub,diagnostics_tracing-stub,hot_reload-stub}-static.a cross/
    for n in SkiaSharp HarfBuzzSharp; do cp "$t/$(tr A-Z a-z <<< $n).nativeassets.ios/runtimes/ios/native/lib$n.framework/lib$n" "lib/lib$n.dylib"; done
    python3 "$here/aot.py" "$t/microsoft.netcore.app.runtime.aot.osx-arm64.cross.ios-arm64/tools/mono-aot-cross" lib/libaot.dylib; mv lib/libaot.dylib.main net/aot.main; for arch in arm64 x64; do cp "$t/microsoft.netcore.app.runtime.aot.osx-$arch.cross.ios-arm64/tools/mono-aot-cross" "cross/mono-$arch"; done
    cp "$r/../../LICENSE.TXT" net/NET-LICENSE.txt; cp "$r/../../THIRD-PARTY-NOTICES.TXT" net/NET-THIRD-PARTY.txt; for n in skiasharp harfbuzzsharp; do cp "$t/$n/LICENSE.txt" "net/$n-LICENSE.txt"; done
    # what the launcher uses all the time; the rest of .NET is interpreted
    printf '%s\n' bcl/System.{Private.CoreLib,Private.Uri,Runtime,Collections,Collections.Concurrent,Collections.Immutable,Collections.Specialized,ComponentModel,ComponentModel.Primitives,ComponentModel.TypeConverter,Console,Diagnostics.Process,IO.MemoryMappedFiles,Linq,Memory,Net.Http,Net.Primitives,Net.Security,Net.Sockets,ObjectModel,Runtime.InteropServices,Security.Cryptography,Text.Encodings.Web,Text.Json,Threading} \
        l/Avalonia.{Base,Controls,Desktop,Dialogs,HarfBuzz,Headless,Markup,Markup.Xaml,OpenGL,Skia,Themes.Fluent,X11} l/{HarfBuzzSharp,SkiaSharp,MicroCom.Runtime,hook} > cross/list
    sed 's#.*/##' cross/list > net/names; while read -r x; do [ -e "net/$x.dll" ] || { echo "$x is not there"; exit 1; }; done < cross/list; du -sh net lib cross;;
native)
    mkdir -p o; [ -s cross/list ] || { echo "cross/list is empty"; exit 1; }
    sed 's#.*/##' cross/list > o/names; cmp -s o/names net/names || { echo "net/names does not match cross/list"; exit 1; }
    export compiler=cross/mono-x64
    if [ "$(uname -m)" = arm64 ]; then compiler=cross/mono-arm64; fi
    chmod +x "$compiler"
    one() { n=${1#*/}; [ -s "o/$n.o" ] || { MONO_PATH=net/bcl:net/l:net/w "$compiler" "--aot=asmonly,full,interp,static,nodebug,outfile=o/$n.s" "net/$1.dll" && xcrun -sdk iphoneos clang -target arm64-apple-ios15.0 -c "o/$n.s" -o "o/$n.part" && mv "o/$n.part" "o/$n.o" && rm "o/$n.s"; } > "o/$n.log" 2>&1 || { tail -5 "o/$n.log"; exit 255; }; }
    export -f one; xargs -P "$(sysctl -n hw.ncpu)" -I{} bash -c 'one {}' < cross/list
    link() { xcrun -sdk iphoneos clang -target arm64-apple-ios15.0 -dynamiclib -nostdlib++ -Wl,-undefined,dynamic_lookup -Wl,-x -install_name "@rpath/$1" -o "lib/$1" "${@:2}"; }
    objs=(); while read -r x; do n=${x#*/}; [ -s "o/$n.o" ] || { echo "$n.o is not there"; exit 1; }; objs+=("o/$n.o"); done < cross/list
    link net.dylib "${objs[@]}"
    # Microsoft's libmonosgen-2.0.dylib has only the empty part marshal-ilgen, which what is compiled here needs
    link libmonosgen-2.0.dylib -Wl,-force_load,cross/libmonosgen-2.0.a -Wl,-force_load,cross/libmono-component-marshal-ilgen-static.a cross/libmono-component-*-stub-static.a -framework Foundation -lobjc -lz -liconv
    xcrun nm -gU lib/net.dylib > o/net.nm; while read -r x; do s=$(tr '.-' '__' <<< "$x"); grep "_mono_aot_module_${s}_info$" o/net.nm > /dev/null || { echo "$x is not in net.dylib"; exit 1; }; done < net/names; ls -la lib;;
*) echo "$1?"; exit 2;;
esac
