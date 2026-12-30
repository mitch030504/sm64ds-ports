"""port/ios/test/more.py HOOKS.txt HOOKS.h: our C wants names of the game that own.c has not. Behind the translated program's own. In the app own() does it: simulator.sh puts a line behind phone/cc.py."""
import re, sys


def more(hooks, header):
    h, new = open(header).read(), []
    for l in open(hooks):
        l = l.split("#")[0].split()
        if l and l[0] == "hook" and "ORIG_%s " % l[1] not in h: new.append("static __attribute__((unused)) void ORIG_%s(Cpu *c) { (void)c; __builtin_trap(); }\n" % l[1])
        if l and l[0] == "data" and "AT_%s " % l[1] not in h: new.append("#define AT_%s 0u\n" % l[1])
    with open(header, "a") as f: f.write("/* more.py: this program has none of these */\n" + "".join(new))


def own(cc):
    import json, urllib.request                                             # what fetch.py does first: a real download with the app's own TLS and certificates; without it the app says so and the test stops
    with urllib.request.urlopen("https://tangos.dev/port/manifest.json", timeout=60) as r: print("a download: ok, release", json.load(r).get("version"), file=sys.stderr)
    was = cc["run"]
    def run(cmd):
        was(cmd)
        if cmd[0] not in ("clang", "base"): more(cc["x86"] + "/hooks.txt", cmd[3] + "/hooks.h")
    cc["run"] = run


if __name__ == "__main__": more(*sys.argv[1:])
