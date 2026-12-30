"""port/ios/test/lib.py DEV OWN OUT: game.dylib of our own test program (own.sh OWN), with the same compiler and the same C as the game's. DEV is made here: what port/ios/tools/cc.py expects around it. IOS=simulator: for Apple's.
Also OUT/needs.txt: what the library looks for in the app. Needs ziglang (pip), llvm-nm, glslc, and the headers of curl, OpenSSL and Vulkan in DEV/inc."""
import os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
import ziglang
dev, own, out = (os.path.abspath(p) for p in sys.argv[1:4])
port = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
tools = dev + "/src/port/android/tools"; os.makedirs(tools, exist_ok=True); os.makedirs(dev + "/spv", exist_ok=True); os.makedirs(out + "/obj", exist_ok=True)
for a, b in ("x86", "x86"), ("android/native", "android/native"), ("third_party", "third_party"), ("ios", "ios"):
    if not os.path.lexists(dev + "/src/port/" + b): os.symlink(port + "/" + a, dev + "/src/port/" + b)
if not os.path.lexists(dev + "/zig"): os.symlink(os.path.dirname(ziglang.__file__), dev + "/zig")
shutil.copy(port + "/ios/tools/cc.py", tools)
for s, more in ("gx.vert", []), ("gx.frag", []), ("full.vert", []), ("compose.frag", []), ("gx_z.frag", ["-DZ"]): subprocess.run(["glslc", "--target-env=vulkan1.1", "-O", "-mfmt=c", *more, "-o", "%s/spv/%s.inc" % (dev, s), "%s/android/native/%s" % (port, s.replace("_z", ""))], check=True)
sys.path.insert(0, tools); sys.dont_write_bytecode = True
import cc
game = [own + "/c/" + f for f in sorted(os.listdir(own + "/c")) if f.endswith(".c")]
ours = ["-std=gnu11", "-O2", "-fPIC", "-D_GNU_SOURCE", "-DCURL_STATICLIB", "-I" + own + "/c"] + ["-I" + d for d in (cc.x86, cc.x86 + "/host", dev + "/spv", cc.native, cc.native + "/sdl", cc.src + "/third_party/stb")] + cc.FLAGS + os.environ.get("X", "").split()


def build(f):
    o = out + "/obj/" + os.path.basename(f)[:-2] + ".o"
    cc.run(cc.clang + (cc.BASE + ["-I" + cc.x86, "-I" + own + "/c"] if f in game else ours) + ["-c", f, "-o", o])
    return o


with ThreadPoolExecutor(cc.jobs) as pool: objs = list(pool.map(build, game + cc.FILES))
if os.path.exists(out + "/base.o"): os.remove(out + "/base.o")
cc.run(cc.LD + ["-r", "-o", out + "/base.o"] + objs[:len(game)])
cc.finish(out, objs[len(game):])
for n in "image.bin", "names.txt": shutil.copy(own + "/c/" + n, out)
nm = subprocess.run([os.environ.get("NM") or "llvm-nm", "-u", "-j", out + "/game.dylib"], stdout=subprocess.PIPE, text=True, check=True).stdout.split()
with open(out + "/needs.txt", "w") as f: f.writelines(n + "\n" for n in nm if n.startswith(("_vk", "_curl_", "_EVP_", "_SDL_")))
