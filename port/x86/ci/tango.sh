#!/bin/bash
# port/x86/ci/tango.sh DIR [TAG]: does our release TAG (the newest) go together with Tango's newest one? In DIR it does what a player's PC does at the first start, out of our finished file: gets
# Tango's release, fits the launcher, translates the game and builds it. No cartridge: nothing is played, so a game that builds and then goes wrong is not found. The versions for phones and
# headsets take the same names out of the game (hooks.txt), which are looked for here.
# It says which step or name failed and never what the compiler said: that shows the game's code, and logs on GitHub are public. For a person it is in DIR/log.
set -eo pipefail
R=mitch030504/sm64ds-ports; mkdir -p "$1"; cd "$1"; export APPDIR=$PWD/squashfs-root SM64DS_ROOT=$PWD/root TMPDIR=$PWD
if [ ! -d squashfs-root ]; then
    t=${2:-$(gh api "repos/$R/releases?per_page=30" --jq '[.[] | select(.draft | not) | .tag_name | select(test("^v[0-9]+[.][0-9]+[.][0-9]+$"))][0]')}
    gh release download "$t" -R $R -p SM64DS-linux-x86_64.AppImage --clobber; chmod +x SM64DS-linux-x86_64.AppImage; ./SM64DS-linux-x86_64.AppImage --appimage-extract > /dev/null
fi
echo "ours: $(cat squashfs-root/dev/version)"; bad=0
nice squashfs-root/AppRun prepare > log 2>&1 < /dev/null || { bad=1; echo "WRONG: it stops at: $(grep -oE "^(Downloading Tango's release|Preparing the launcher|Preparing the game)" log | tail -1)"; }
[ -e root/kit/walk_window.exe ] || exit 1                                  # nothing fetched: no use in looking for names
squashfs-root/dev/python/bin/python3 -I - squashfs-root/dev/src/port/x86 root <<'P' || bad=1
import contextlib, io, os, sys
x86, root = sys.argv[1:]; sys.path.insert(0, x86); sys.argv = ["x86c.py"]; sys.dont_write_bytecode = True
import x86c
said = io.StringIO()
with contextlib.redirect_stderr(said): x86c.Image(root + "/kit").lists(x86 + "/hooks.txt")      # one that is missing is only said there, and the game is made without it
gone = [l for l in said.getvalue().splitlines() if ": _strlen is" not in l]                      # never was in a release: the game's is written into its callers
at = root + "/launcher/"
if os.path.isdir(at):                                                                            # what hook/*.cs asks the launcher for by name; without it a button or the update notice is missing
    has = b"".join(open(at + f, "rb").read() for f in os.listdir(at) if f.startswith("SM64DSLauncher") and f.endswith(".dll"))
    gone += ["the launcher has no " + n for n in ("MonitorInfo FastestOverride SteamShortcut IsSteamRunning IHomeView SetStatus SetProgress AskAsync ExitApp HomeDialogs YesNo ReportNote Buttons Links "
             "TryOpenInBrowser _home _l Settings AutoUpdate SettingsPage OpenPlaylogs DescribeGameState Crash WriteManualReport").split() if n.encode() + b"\0" not in has]
for l in gone: print("WRONG: " + l)
sys.exit(bool(gone))
P
[ $bad = 0 ] && echo "goes together with Tango's newest release"; exit $bad
