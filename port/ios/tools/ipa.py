"""port/ios/tools/ipa.py SHELL.ipa GAME KIT OUT.ipa: puts the game that tools/cc.py made (the folder GAME) and its files (KIT, the game's folder) into the app. Not signed: Sideloadly, AltStore and the like do that with the player's own Apple ID.
OUT has the player's game in it: it is for their own phone, not to be passed on. ipa.py --test: checks itself."""
import os, sys, zipfile
OWN = {"account.dat", "lobby_install.txt", "install_id.txt"}               # who this computer is for Tango's server: the phone is another one
LEAVE = {"SM64DSLauncher.exe", "PLACE YOUR ROM HERE", "walk_window.symtab", "sm64ds", "mods", "user", "cache", "pending", "handoff", "playlog", "screenshots", "reports",
         "extraction.log", "crash_state.txt", "perf_state.txt", "changelog_cache.json", "settings.json.lastgood"}      # the launcher, the cartridge's file (what is needed of it is in extracted/), what a computer has gathered


def files(d, leave=()):
    for at, ds, fs in os.walk(d):
        if at == d: ds[:] = [x for x in ds if x not in leave]
        ds.sort()
        for f in sorted(fs):
            if f not in OWN and (at != d or f not in leave): yield os.path.join(at, f), os.path.relpath(os.path.join(at, f), d).replace(os.sep, "/")


def pack(shell, game, kit, out):
    for need in (game + "/game.dylib", game + "/image.bin", kit + "/walk_window.exe"):
        if not os.path.exists(need): raise SystemExit("not there: " + need)
    with zipfile.ZipFile(shell) as a, zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED, compresslevel=6, strict_timestamps=False) as z:
        app = {n.split("/")[1] for n in a.namelist() if n.startswith("Payload/") and n.count("/") > 1}
        if len(app) != 1 or not list(app)[0].endswith(".app"): raise SystemExit("%s is not our app" % shell)
        app = "Payload/%s/" % app.pop()
        for i in a.infolist():
            if not i.filename.startswith((app + "game/", app + "kit/", app + "Frameworks/game.dylib")): z.writestr(i, a.read(i))
        z.write(game + "/game.dylib", app + "Frameworks/game.dylib")
        for n in ("image.bin", "names.txt"): z.write(game + "/" + n, app + "game/" + n)
        for p, n in files(kit, LEAVE): z.write(p, app + "kit/" + n)
    os.replace(out + ".part", out)


def test():
    import tempfile
    with tempfile.TemporaryDirectory() as t:
        def put(n, text="x"):
            os.makedirs(os.path.dirname(t + "/" + n), exist_ok=True)
            with open(t + "/" + n, "w") as f: f.write(text)
        for n in ("game/game.dylib", "game/image.bin", "game/names.txt", "kit/walk_window.exe", "kit/SM64DSLauncher.exe", "kit/PLACE YOUR ROM HERE/a.nds", "kit/account.dat", "kit/user/x", "kit/save/sm64ds.sav", "kit/save/account.dat", "kit/build/user/x"): put(n)
        with zipfile.ZipFile(t + "/shell.ipa", "w") as z: z.writestr("Payload/A.app/A", "app"); z.writestr("Payload/A.app/kit/old", "old")
        pack(t + "/shell.ipa", t + "/game", t + "/kit", t + "/1.ipa"); pack(t + "/1.ipa", t + "/game", t + "/kit", t + "/2.ipa")          # also over one that has a game
        for o in "/1.ipa", "/2.ipa":
            got = sorted(n[len("Payload/A.app/"):] for n in zipfile.ZipFile(t + o).namelist())
            assert got == ["A", "Frameworks/game.dylib", "game/image.bin", "game/names.txt", "kit/build/user/x", "kit/save/sm64ds.sav", "kit/walk_window.exe"], got
    print("ipa: ok")


if __name__ == "__main__":
    if sys.argv[1:] == ["--test"]: sys.exit(test())
    if len(sys.argv) != 5: sys.exit(__doc__)
    pack(*sys.argv[1:])
