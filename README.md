# Super Mario 64 DS for Android

[Tango's PC port of Super Mario 64 DS](https://tangos.dev/port) as an app for Android phones and tablets: no VR, no streaming, no emulator. With Tango's launcher,
settings, mods and online play together with PC players.

**In development. There is no app to download yet.** So far it has only run on a virtual phone (Android 16) and not on a real one.

**Nothing of the game is in here.** You need your own cartridge dump (European version, `.nds`, SHA-1 `1367529f2cb23e76ef295cb1727333ae8f0a6cd7`). The app does the rest on the phone:

1. It fetches Tango's official PC release from tangos.dev and checks its checksum.
2. It translates the game in it, `walk_window.exe`, from a Windows program into one for the phone's own processor, and builds it.
3. Tango's launcher runs as it is, with small stand-ins for the parts of Windows it asks for.

This is unofficial. It is not made or supported by Tango or Nintendo: please report problems here and not to Tango.

## What works on the virtual phone

- The launcher: settings, mods from the catalogue and from a file, videos, changelog
- Every control by touch, with buttons that can be moved, resized and hidden; gamepad, keyboard and mouse
- The game's own additions: photo mode, map, save states, custom characters, speedrun files, HD textures, screenshots
- VS and co-op with PC players on Tango's server. Adventure Online and parties have only been tried on a private server

## Not done yet

- Real phones (ARM processors) and Android 10 to 15
- Tablets, split screen, sound settings, the dressing room, and the launcher's update of the game are still being checked
- A finished sign-in with a Tango account

## Building it

`port/android/build/all.sh DIR` makes the app in `DIR` on a Linux PC; what it needs is written at its top. `A=x86_64` makes the one for the Android emulator.

- `port/android/`: the app: the screen, touch, sound, and what builds the game on the phone
- `port/x86/`: the translator (`x86c.py`), and what answers the game in place of Windows
- everything else is Tango's PC port, unchanged; its own description is [README-PC.md](README-PC.md)

GitHub allows one fork of a repository per account, and mine is the [VR version for the Steam Frame](https://github.com/mitch030504/sm64ds-frame-vr). So this one is
not marked as a fork, but it has the full history of [tangosdev/sm64ds-pc-port](https://github.com/tangosdev/sm64ds-pc-port) and is built on top of it.

Licence: see [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md).
