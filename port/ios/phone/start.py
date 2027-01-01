"""port/ios/phone/start.py: makes the game in the app, as android's Setup does with programs: Tango's release, the player's own cartridge dump, the translation. The app (setup.m) calls make() and hears of it by `say`.
DEV: what phone/pack.sh packed, in the app. ROOT: kit/ (Tango's release with extracted/ out of the dump) and game/. Goes on where it was stopped. start.py DEV ROOT ROM.nds: the same on a computer, for tests."""
import os, runpy, ssl, sys, urllib.error


class Failed(Exception): pass


class Lines:
    """stands in for stdout: "at N of M" and "translated N of M" move the bar, the rest is for the log"""
    def __init__(self, say): self.say, self.what, self.rest = say, "", ""
    def step(self, what): self.what = what; self.say(what, 0, 0)
    def flush(self): sys.stderr.flush()
    def write(self, s):
        *all, self.rest = (self.rest + s).split("\n")
        for l in all:
            w = l.replace(",", " ").split()                                # translate.py may add ", N s left"
            if len(w) == 6 and w[0] == "profile": self.say("Testing compiler " + w[1], int(w[3]), int(w[5]))
            elif len(w) in (4, 7) and w[0] in ("at", "translated") and w[2] == "of" and w[1].isdigit() and w[3].isdigit(): self.say(self.what + (". About %d minutes left" % (int(w[4]) // 60 + 1) if len(w) == 7 else ""), int(w[1]), int(w[3]))
            elif w: sys.stderr.write(l + "\n")
        return len(s)


def run(path, *args):
    """a program of ours or Tango's, in this process: what it would have ended with"""
    was, sys.argv = sys.argv, [path, *args]
    try: runpy.run_path(path, run_name="__main__"); return 0
    except SystemExit as e:
        if e.code in (None, 0): return 0
        if isinstance(e.code, int): return e.code
        raise Failed(str(e.code)[-1500:])
    finally: sys.argv = was


def make(dev, root, rom, say):
    tools, kit, out = dev + "/src/port/android/tools", root + "/kit", sys.stdout
    sys.stdout = lines = Lines(say)
    try:
        os.makedirs(root, exist_ok=True); lines.step("Downloading Tango's release")
        status = run(tools + "/fetch.py", kit, rom or root)
        if status == 2: raise Failed("The release could not be downloaded. Check your connection.")
        if status == 3: raise Failed("The European version of Super Mario 64 DS is needed, a .nds file.")
        if not os.path.isdir(kit + "/extracted/dsd"):
            lines.step("Unpacking your copy of the game")
            if run(kit + "/extract_assets.py"): raise Failed("Your copy of the game could not be unpacked.")
        lines.step("Making the game. Once per version, 10 to 30 minutes. Keep the app open")
        if run(tools + "/translate.py", dev, kit, root + "/game"): raise Failed("The game could not be made.")
        if os.path.isdir(dev + "/net"):
            lines.step("Making the launcher"); import launcher
            launcher.make(dev, kit, root + "/launcher")
        return ""
    except SystemExit as e: return str(e)
    except Failed as e: return str(e)
    except (urllib.error.URLError, ConnectionError, TimeoutError, ssl.SSLError) as e: return "%s\n\nIs there a connection to the internet?" % e
    except Exception as e:
        if getattr(e, "errno", 0) == 28: return "No free space is left on this device."
        import traceback
        traceback.print_exc(); return "%s: %s" % (type(e).__name__, e)
    finally: sys.stdout = out


if __name__ == "__main__":
    print(make(*sys.argv[1:4], lambda what, n, of: print(what, "%d/%d" % (n, of) if of else "", file=sys.stderr)) or "done")
