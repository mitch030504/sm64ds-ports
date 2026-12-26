"""port/android/tools/settings.py KIT WIDTHxHEIGHT: Tango's launcher starts our game, and a new settings.json begins with what suits a phone; what the player changes later stays"""
import json, os, sys


def edit(path, change):
    try:
        with open(path, encoding="utf-8-sig") as f: old = json.load(f)
    except FileNotFoundError: old = None
    except ValueError: return                                               # not ours to repair: the launcher does that
    new = change(dict(old or {}), old is None)
    if new == old: return
    with open(path + ".part", "w") as f: json.dump(new, f, indent=2)
    os.replace(path + ".part", path)


w, h = (int(n) for n in sys.argv[2].split("x"))
shape = round(min(max(w / h, 4 / 3), 4), 7)
# a phone that unfolds has another screen: a picture that filled the last one ("Match this monitor") fills this one too, a shape the player chose stays
seen = os.path.join(sys.argv[1], "..", "screen-shape")
try:
    with open(seen) as f: was = float(f.read())
except (OSError, ValueError): was = shape


def fit(j): return {**j, "Aspect": shape} if was != shape and isinstance(j.get("Aspect"), (int, float)) and abs(j["Aspect"] - was) < .001 else j


# the pointer is a finger: it is not held by the game, and a tap is the DS's stylus, no punch
# what Settings.RecommendedForNewPlayers gives on a PC, because the launcher does that only when there is no file yet
fresh_ones = {"FrameRate": "display", "AntiAliasing": 1, "VSync": 1, "DrawDistance": 10000, "AutoUpdate": True, "KeepLives": True, "GraphicsCardOnce": True, "SmoothMotion": 1, "RenderScale": 3, "MinigameHiRes": 1, "MouseCapture": False, "MouseAttack": 0, "MovingBackground": False, "StartFullscreen": True, "Aspect": shape}
edit(os.path.join(sys.argv[1], "launcher_config.json"), lambda j, fresh: {**j, "GameExeRelativePath": "sm64ds"})
edit(os.path.join(sys.argv[1], "settings.json"), lambda j, fresh: {**fit(j), **(fresh_ones if fresh else {}), "LauncherWidth": 4000})          # the width: more than any screen has, so it takes all there is
with open(seen, "w") as f: f.write(str(shape))
