"""port/ios/test/check.py SAVE: did our test program (own.c), in the app, hear what touch.txt does? SAVE: its folder save. Things have to come in this order."""
import os, re, sys
d = sys.argv[1]
read = lambda n: open(d + "/" + n, errors="replace").read()
print(read("own.txt")); bad = [] if "own: ok" in read("own.txt") else ["own.txt: the program's own checks"]
text = read("now.txt"); print(text); now = dict(re.findall(r"(\w+) (\d+)", text)); w, h = map(int, re.search(r"size (\d+) (\d+)", text).groups())
if int(now["pictures"]) < 600 or w < h: bad.append("now.txt: few pictures, or the size is wrong")
if int(now["sounds"]) < 100 and not os.environ.get("NO_SOUND"): bad.append("now.txt: the sound does not run")
log = [{k: int(v) for k, v in re.findall(r"(\w+) (-?\d+)", l)} for l in read("log.txt").splitlines()]
near = lambda v, part, of: abs(v - part * of) < 0.02 * of
steps = [("the stylus comes down in the middle", lambda l, o: l["held"] and near(l["x"], .5, w) and near(l["y"], .5, h)), ("it is drawn along", lambda l, o: l["held"] and near(l["x"], .6, w) and near(l["y"], .6, h)), ("it goes", lambda l, o: not l["held"]),
         ("a key: now a level", lambda l, o: l["level"] == 1 and l["pad"] == 0), ("the stick to the right", lambda l, o: l["lx"] > 32000 and abs(l["ly"]) < 700), ("let go", lambda l, o: l["lx"] == 0), ("A", lambda l, o: l["pad"] == 0x1000), ("not A", lambda l, o: l["pad"] == 0),
         ("RT", lambda l, o: l["rt"] == 255), ("not RT", lambda l, o: l["rt"] == 0), ("the camera is held", lambda l, o: l["right"] == 1), ("it turns", lambda l, o: l["right"] == 1 and l["x"] > o["x"] + 100), ("let go", lambda l, o: l["right"] == 0),
         ("a tap is the stylus", lambda l, o: l["held"] and near(l["x"], .5, w) and near(l["y"], .45, h)), ("and short", lambda l, o: not l["held"]), ("A again", lambda l, o: l["pad"] == 0x1000), ("the thumb slides to B", lambda l, o: l["pad"] == 0x2000), ("not B", lambda l, o: l["pad"] == 0), ("the d-pad up", lambda l, o: l["pad"] == 1), ("the thumb slides to its right", lambda l, o: l["pad"] == 8), ("not the d-pad", lambda l, o: l["pad"] == 0),
         ("two keys for writing, one for a menu", lambda l, o: l["keys"] == 4), ("a list rolls", lambda l, o: l["wheel"] != 0 and not l["held"]), ("a tap in a menu", lambda l, o: l["held"] and near(l["x"], .5, w)), ("gone", lambda l, o: not l["held"])]
at, was = 0, log[0]
for name, ok in steps:
    k = next((k for k in range(at, len(log)) if ok(log[k], was)), None)
    if k is None: bad.append("not heard: " + name); break
    was = log[k]; at = k; print("heard: " + name)
if bad: print("\n".join(str(l) for l in log[-25:])); sys.exit("WRONG: " + "; ".join(bad))
print("all right")
