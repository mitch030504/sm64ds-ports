# Super Mario 64 DS beyond Windows: Steam Frame VR, Quest, Android, iPhone, and Linux

[Tango's PC port of Super Mario 64 DS](https://tangos.dev/downloads) on devices it was not made for, with Tango's launcher, settings, mods and online play together with PC players.
Everything runs on the device itself: no PC, no streaming, no emulator.

| | State | |
|---|---|---|
| **Steam Frame, in VR** | early version, tested on a real headset | [install](#install) |
| **Meta Quest 3 and 3S, in VR** | never tried on a real one | [install](#meta-quest-3-and-3s-not-tried-on-one-yet) |
| **Android phones and tablets** | early version, tried on three real phones | [install](#android-phones-and-tablets) |
| **Linux desktop (x86_64)** | new, tried on one PC without a visible screen | [install](#linux-desktop-new) |
| **iPhone and iPad** | early version, tried on one real iPhone, jailbroken: testers wanted | [install](#iphone-and-ipad-testers-wanted) |

**Nothing of the game is in here.** You need your own cartridge dump (European version, `.nds`). The app or installer does the rest:

1. It fetches Tango's official PC release from tangos.dev and checks its checksum.
2. The device translates the **game** in it, `walk_window.exe`, from a Windows program into one for its own processor. The drawing for VR or the phone is built in.
3. Tango's launcher is not translated. It runs as it is, with small stand-ins for the parts of Windows it asks for.

**New versions.** When the launcher starts, it looks at this repository's releases on GitHub and says when there is a newer one: Update, What's new, or Later. Update fetches it, checks its checksum and installs it;
on Android and the Quest, Android itself asks once more. Nothing is sent but the question. It is off when automatic updates are off in the launcher's settings. Version 0.4.5 and older cannot do this yet: fetch the next one by hand.

This is not a project of Tango's or Nintendo's. Please report problems here and not to Tango.

## First launch and performance

Since 0.7.0 there are two local tests, for Android, iPhone and iPad, Linux, Steam Frame and Quest. **They have only been tried on a PC, on virtual phones and in checks without a device, not on a real phone or headset.** Please report it if the recommended settings do not suit yours. Allow about **two to three extra minutes** for testing, in addition to the usual build time. Actual time depends on the device.

**Updating from 0.7.1 onward.** Install over your existing copy to keep your saves and settings. The installer reuses a compatible game. Changes to the launcher or performance tests alone do not require a game rebuild. When only the port’s own code changes, the installer can recompile that part and link it to the saved translation. A changed game, translator, compiler or missing build files can still require a full build. You can also request one with the retest options below.

**Coming from 0.7.0.** The official Android ARM64, Linux and iPhone builds can reuse their existing translation if the game files still match. Quest and Steam Frame need one full build to start using the new checks.

1. Before the full build, the device compiles part of the translated game and times a small calculation with both compiler profiles. It tries different numbers of workers. It chooses `-O3` only if all three results match, each run is at least 5% faster and median compilation time increases by at most 15%. Otherwise it uses `-O2`. This choice is automatic. The separate iPhone package with an already compiled game lacks the on-device setup tools and skips both tests.
2. On the first **Play**, the game runs offline behind the progress screen. It uses a temporary folder, its own save and no player mods or account. The test visits the title, four levels and a minigame. A passing candidate must also survive 30 seconds in a busy level. **Apply recommended settings** saves both launcher and port options. **Keep mine** and **Skip** leave the picture settings alone. If nothing passes or the test stops, play continues with your settings.

The test aims for 30 simulation steps a second and at least 98% of display refresh during gameplay. Menus can draw at most 60 distinct pictures a second. On a flat screen the test keeps native 3D resolution if it can sustain 60 FPS. Headsets favour keeping up with the headset. When there is room it tries 125%, 150% and 200% in order. Unsupported allocations fall back to smaller targets. The headset keeps its usual tracking, foveation and automatic scaling during play.

**Retest** with *Run benchmark again* on the results screen. On Android and iOS, the **≡** menu can also schedule a graphics test or a rebuild with both tests. Reopen the app for a rebuild. On Linux and Steam Frame, pass `benchmark` or `benchmark-both` to the AppImage. On the headset use B to skip or keep, A to apply, the d-pad to turn pages, X to retest and Y to rebuild and retest. On Quest, you can also put a file named `benchmark.txt` containing `graphics` or `both` next to the cartridge dump in the app’s external files folder before opening it. The app removes the request once read. Retests start on the next Play after setup.

Results stay in `compiler.json` and `benchmark.json` beside the translated game. For each graphics trial, `warmup_s` measures warmup before timing starts, `launch_exit_s` covers the remaining startup and shutdown time, and `row_wait_ms` totals the time spent waiting for rendering helpers during the timed run. Display counts use distinct frames submitted successfully to Vulkan or OpenXR. The display or headset compositor can repeat or discard a frame after submission. GPU time and thermal status depend on device support. Missing GPU times cannot qualify higher-than-native resolution. The thresholds are provisional pending longer tests on physical devices.

## On the Steam Frame

The levels are all around you. It has been tested on a real headset, but by scripts: hardly anyone has worn it while playing. Please report what feels wrong.

### What works

- Every level in 3D around you, cutscenes on a big screen with depth, menus and minigames on a screen in front of you
- Everything the PC version has: its launcher with settings and mods, co-op, VS and Adventure Online together with PC players, voice and text chat,
  photo mode, save states, speedrun timer, HD textures, and what you are playing on your Discord profile (off in the launcher: Discord Rich Presence)
- 120 pictures a second
- Uses the headset's eye tracking: the picture is sharpest where you look, sharper than the display itself can show, and less sharp towards the edges.
  In busy places the edges get coarser instead of the picture stuttering. The headset does this itself; the game never gets to see where you look
- The controllers shake with ground pounds, hard landings, big enemies and blows
- Views: with the game's camera, as a small level on a table in your own room, or out of Mario's eyes

### Install

1. In desktop mode on the headset, download `SM64DS-VR-aarch64.AppImage` from the [releases](https://github.com/mitch030504/sm64ds-ports/releases).
2. Right-click it, Properties, Permissions, and allow it to be executed. Then open it.
3. Say where your `.nds` file is. It then installs everything in `~/sm64ds-vr`: 800 MB, and about five minutes plus the download from tangos.dev (100 MB).
4. Let it put the game in your Steam library, and start it there: **SM64DS_PORT_VR**, or **Super Mario 64 DS VR** if developer mode is off.

After that the AppImage opens Tango's launcher straight away, as `SM64DSLauncher.exe` does on a PC. A newer AppImage brings the newer VR part; saves and
settings stay. In the launcher's settings, "make shortcuts" puts it in the menu and on the desktop, and lets it open mods (`.tang` files).

<details><summary>Without the AppImage, in a terminal or over SSH</summary>

```
curl -L https://github.com/mitch030504/sm64ds-ports/archive/refs/tags/v0.7.4.tar.gz | tar xz
cd sm64ds-ports-0.7.4
port/x86/launcher/install.sh ~/Downloads/your-game.nds
~/sm64ds-vr/src/port/x86/launcher/add-to-steam.sh
```

`port/x86/launcher/make-appimage.sh OUT.AppImage` makes the AppImage from this repository.
</details>

On the first start the launcher asks if it may send reports to Tango. Please choose **Don't send**: a fault in this version is most likely ours.

The launcher also fetches updates of the game. The headset then translates the new game (about four minutes). An update of Tango's can break the
VR part until this repository has been adapted to it. To update the VR part, say Update when the launcher offers it, or open the AppImage of a newer version.

To remove it, run `~/sm64ds-vr/src/port/x86/launcher/add-to-menu.sh remove` if you made shortcuts, then delete `~/sm64ds-vr` and the entry in Steam. Your saves are in `~/sm64ds-vr/kit/save`.

## Meta Quest 3 and 3S: not tried on one yet

There is an app for the Quest too, `SM64DS-VR-quest.apk` in the [releases](https://github.com/mitch030504/sm64ds-ports/releases). **Nobody has run it on a
real Quest.** It was made and tested in the Android that is built into the Steam Frame, set to behave like a Quest where that is possible. It may not start,
or run too slowly. If you have a Quest 3, please say in an [issue](https://github.com/mitch030504/sm64ds-ports/issues) what happens, with the `.log` files from the folder below.

It is the same game with the same launcher, online play and mods, and it also makes everything on the headset itself.

1. Switch on [developer mode](https://developers.meta.com/vr/documentation/android-apps/enable-developer-mode/) and connect the headset to a computer.
2. Install the app with SideQuest, or with `adb install SM64DS-VR-quest.apk`. If you have 0.3.0, uninstall that first: newer versions are signed with a new key, and Android refuses them as an update. Uninstalling also deletes the app's saves.
3. Start it once: it is under "Unknown sources". It fetches Tango's release (100 MB) and then says that it wants your `.nds` file.
4. Copy the file to the headset's folder `Android/data/io.github.mitch030504.sm64dsvr/files`, or use
   `adb push YOUR.nds /sdcard/Android/data/io.github.mitch030504.sm64dsvr/files/`. The app sees it by itself.
5. Wait while it makes the game: about eight minutes, once, and again after an update of the game. Keep the headset awake. It needs 1.5 GB of room.

Reports (F6) end up in that folder too. For your own mods: copy the file there, press "Add a mod file" and go to `home`, then `from the PC`. There is no eye tracking on these headsets, so the picture is always sharpest in
the middle. It cannot be in Meta's store: the store asks for an Android level at which an app may not run programs it made itself. Removing the app removes your saves with it.
It does not run in Venture, which cannot start other programs for an app. On a Steam Frame use the AppImage.

## Android phones and tablets

This is the flat game, not VR, with Tango's launcher and everything on the phone itself. It has run on three real phones and on virtual ones on a PC:

- Galaxy S25 Edge, Android 17: it builds the game in 3 to 4 minutes and fills its 120 Hz screen, a new picture at every refresh (0.3.0, measured in two levels), also after 8 minutes when it is warm. In the first minute after a start it can drop to 60 to 100 for some seconds; signing in, Adventure Online, VS and co-op on Tango's server work, VS and co-op against Tango's own Windows game. Online it drew 116 to 120 a second in 0.2.1 (30 up to 0.2.0). **0.1.1 and older crash at the first start on real phones with Android 11 or newer.**
- Oppo Find X9 Pro, Android 17: 120 pictures a second, a new one at every refresh, also after four minutes. The game takes about 15 % less of the processor than in 0.4.5.
- Galaxy A72 (4G, a mid-range phone of 2021): full game speed and 60 pictures a second with the settings the old speed test suggested, also after 8 minutes, with a test version shortly before 0.5.0. In the first minute it can be 30. Before 0.5.0 the 3D stayed black on it.
- Android 16 with a PC processor: everything in the list below.
- Android 10 with a PC processor: first start, building the game, launcher, a new file, sound and typing.
- Android 15 with the app for real phones (ARM), through a slow translation: the launcher starts and unpacks your `.nds` file. A level with touch and sound ran only in a test copy, because that translation cannot do something the game needs. Building the game was not tried there.

No phone with a Helio, Exynos or Unisoc chip was tried yet. Other phones: please say in an [issue](https://github.com/mitch030504/sm64ds-ports/issues) what happens, with your phone's name.

You need Android 10 or newer, a 64-bit ARM phone with Vulkan 1.1 (nearly every one since 2019), about 2.5 GB of free space, and your `.nds` file on the phone.

1. Download `SM64DS-android.apk` from the [releases](https://github.com/mitch030504/sm64ds-ports/releases) on the phone, open it and allow the installation.
2. The app fetches Tango's release (100 MB) and asks for your `.nds` file.
3. It builds the game for your phone. That took about 3 minutes on a Galaxy S25 Edge and takes longer on slower phones, once per version of the game. It says how many minutes are left. You can leave the app; it goes on.
4. When Tango's launcher asks if it may send reports, please choose **Don't send**: a fault in this version is most likely ours. Then press Play.

**Building on an SD card or USB drive.** If the phone has one, the app asks before the download where to build. The download and the build's temporary files then go to the drive, up to about 300 MB, and are removed when the game is ready. The phone needs about 150 MB less at its fullest. The finished game, Tango's files and your saves stay on the phone, because Android runs nothing from such a drive. Leave the drive in until the game is built; without it, **Try again** builds on the phone. You can change the choice under **≡** in the launcher.

An SD card needs no permission. For a USB drive, Android 11 or newer is needed, and the app asks for access to all files once you choose the drive; it uses only its own folder `sm64ds-build` there. Tried on virtual phones with Android 10 and 15, not yet with a real card or drive.

What works:

- The launcher: settings, mods from the catalogue and from a file, videos, changelog, updates of the game
- Every control by touch; a thumb can slide from one button to the next. The **≡** button at the top has the rest: photo mode, map, save states, keyboard. Under **Buttons, stick, camera speed** you move, resize and hide the buttons, set how fast a finger turns the camera, and choose whether the stick comes to your thumb or stays in its place. The d-pad shows by itself when you play online (up and down for a party, left for its panel); **On / off** there shows it always, for the zoom in photo mode for example
- Gamepad: the d-pad goes from button to button in the launcher, the left stick moves a pointer there. Hold **Back** (Select) for the menu, also in the game: its button **≡** goes away with the others until you touch the screen. A gamepad that can rumble does; the menu switches it off. Keyboard and mouse work too
- **≡** beside the launcher (at the bottom on a narrow screen): back up your saves to a .zip, restore them and undo that, and read the log. Progress in Adventure Online is not in the backup; Tango's server keeps it
- [First launch and performance](#first-launch-and-performance) explains the test on the first **Play**. In the game, **≡**, **3D resolution** changes the scale from 50% to 200% independently of text and counters. Lower it to reduce work for the graphics chip.
- **≡**, Graphics driver: another Vulkan driver than the phone's own, from a .zip as other emulators take it (Mesa Turnip for Adreno, PanVK for Mali). For when the picture is wrong; the phone's own is best on most phones and comes back by itself if the other one shows nothing. Tried with several builds of Mesa Turnip on a Galaxy S25 Edge and of PanVK on an Oppo Find X9 Pro: most work, none was faster than the phone's own
- Two screens (AYN Thor and the like): the DS's lower screen, with touch, on the second one: the map in a level with your lives and stars, the buttons of the menus. The title is the PC version's: its menu on the second screen, its logo on the first. By itself when there is one; **≡** beside the launcher switches it off, or puts lives and stars on the upper screen. A player tried it on a real AYN Thor. Not with the RG DS: it is too slow for the game
- Custom characters, speedrun files, HD textures, screenshots, dressing room, tablets, split screen
- VS, co-op and chat in a private room on Tango's server, together with Tango's own Windows game 1.3.9. Adventure Online and parties only on a private server

All of it was tried on the virtual phone; touch, the launcher, the menus and the backup also on the real one. Not tried: a real gamepad (a simulated one was), a party with a second player on the real phone, Android 11 to 14. Tango has switched voice chat off in the game. A room code with an M in it can hide the small map, as in Tango's PC game (M is its key for the map there, also while you type): the minimap setting brings it back. It cannot be in the Play Store, and removing the app removes your saves with it: back them up first.
`port/android/build/all.sh DIR` makes the app in `DIR` on a Linux PC.

## Linux desktop: new

The flat game in a window or fullscreen, with Tango's launcher, settings and mods, on any 64-bit PC (x86_64). It runs without Wine or Proton: the game is translated into a Linux program on your computer.

1. Download `SM64DS-linux-x86_64.AppImage` from the [releases](https://github.com/mitch030504/sm64ds-ports/releases), allow it to be executed (right-click, Properties, Permissions) and open it.
2. Choose your own European `.nds` file. It then gets Tango's release (100 MB) and prepares the game: about three minutes on a fast PC, longer on a slow one, once per version of the game.

Closing the setup window stops the build. Open the AppImage again to resume. After setup the same file opens the launcher straight away. In its settings, "make shortcuts" puts it in the menu and on the desktop. Nothing has to be installed, but the graphics driver needs Vulkan 1.1.
Everything stands in `~/.local/share/sm64ds-ports` (about 500 MB, your saves in `kit/save`); delete that folder to remove it.

For updates with **Gear Lever**, add the Linux or Steam Frame AppImage from a release that includes a matching `.zsync` file. Gear Lever detects the GitHub repository and includes prereleases when you check for updates. You only need to download the AppImage.

To move or keep your saves, use "back up or restore saves" in the launcher's settings: a backup is one .zip, which the Android version takes too, and a restore can be undone. It also takes a .zip of the Windows version's `save` folder, or just its `sm64ds.sav`. Progress in Adventure Online is not in it; Tango's server keeps it.

- Pictures are shown in step with the monitor, up to 240 different ones a second
- On the first start the launcher asks if it may send reports to Tango. Please choose **Don't send**: a fault in this version is most likely ours
- "add to Steam" in the launcher does not work here yet: add the AppImage in Steam as a non-Steam game

`port/linux/build.sh DIR VERSION` makes the AppImage in `DIR`.

## iPhone and iPad: testers wanted

**It runs on a real iPhone: an iPhone SE of 2016 with iOS 15.8, 2 GB of memory.** It made the game and Tango's launcher itself in 32 minutes. Bob-omb Battlefield runs at about 58 pictures a second there, and signing in and Adventure Online on Tango's server work. That was with 0.6.0 and older; [the performance test](#first-launch-and-performance) of 0.7.0 has not run on it.

**That phone is jailbroken. On a device that is not, nobody has told us yet whether the finished game starts.** Only parts of that way were tried, with a small test program in the game's place, in Apple's simulator and on a rented iPhone 13 (iOS 16 and 17).

As on Android, the app makes the game on the device itself, out of your own file. The app is not in the App Store, so you install it yourself.

### Which way to install

| Your device | How |
|---|---|
| **Not jailbroken**, iOS 15 or newer | [With SideStore](#with-sidestore). You need a computer once |
| **Jailbroken, with TrollStore**, iOS 15 or 16 up to 16.6.1 | [With TrollStore](#with-trollstore-on-a-jailbroken-device). No Apple Account and no 7 days |
| TrollStore, but no jailbreak | Take SideStore. TrollStore installs the app, but as far as we know iOS then refuses the game that the app makes |

There are many other ways to install an app. The [iOS CFW Guide](https://ios.cfw.guide/sideloading-apps/) explains several. They can put this app on your device, but to start the game it needs your signing certificate, and it can only fetch that from SideStore.

For each way you need about 1 GB of free space, Wi-Fi, and your own cartridge dump on the device (European version, a `.nds` file, for example in the Files app).

### With SideStore

SideStore changes now and then. If something looks different here, follow its own pages: [what you need](https://docs.sidestore.io/docs/installation/prerequisites) and [installing](https://docs.sidestore.io/docs/installation/install).

**Install SideStore, once**

1. **On the iPhone or iPad:** install [WireGuard](https://apps.apple.com/app/wireguard/id1441195209) from the App Store and add SideStore's settings file to it, as [SideStore's page](https://docs.sidestore.io/docs/installation/prerequisites) shows. This VPN only leads back to your own device. SideStore needs it on to install and renew apps; for playing you can turn it off. If you already have LocalDevVPN, use that.
2. **On a computer** (Windows, macOS or Linux): install [iloader](https://iloader.app). Windows also needs iTunes, Linux `usbmuxd`. Connect the device with a cable, trust the computer, sign in to iloader with your Apple Account, choose the device and then **Install SideStore (Stable)**.
3. **On the device**, in Settings: under General, VPN & Device Management, trust your Apple Account. On iOS 16 and newer also turn on **Developer Mode**, at the bottom of Privacy & Security. The device restarts.
4. Turn on the VPN and open SideStore. With WireGuard: in SideStore's Settings, User Customizations, turn on **EMProxy (WireGuard) Server**, tap Restart Now and open SideStore again.
5. Sign in to SideStore with the same Apple Account. Then, under **My Apps**, tap **7 DAYS** beside SideStore. Do this before you install anything else. If it asks about a new certificate, agree.

**Install the game**

1. On the device, download `SM64DS-iphone.ipa` from the [releases](https://github.com/mitch030504/sm64ds-ports/releases).
2. With the VPN on, open SideStore, **My Apps**, tap the plus sign and choose the file.
3. Open **SM64DS** and choose your `.nds` file. The app downloads Tango's PC version and makes the game and the launcher. Keep the app open and the device on a charger. This took 32 minutes on the iPhone SE; we expect 10 to 20 on an iPhone 13. Since 0.7.0 a short test of the compiler is added.
4. When it says that the game is made, tap **Get it from SideStore** and then **Export**. iOS only runs what is signed with your own certificate, also when it was made on the device. The certificate stays there.
5. Tango's launcher opens. The first time you press **PLAY**, the app tests which picture settings suit your device. That takes up to about two and a half minutes. Apply what it recommends, keep your own settings, or skip it.

**Keep it working**

- **Every 7 days:** with a free Apple Account an app stops opening after 7 days. Before that, open SideStore with the VPN on and renew it under My Apps. No computer is needed. If SideStore itself no longer opens, install it again with iloader, without deleting anything first.
- A free Apple Account allows three such apps at a time, and SideStore is one of them.
- **A new version:** download the new `.ipa` and install it in SideStore over the old one. **Do not delete the app first: that deletes your saves.** The iPhone app cannot update itself.

**If it does not work**

- *SideStore cannot sign in:* version 0.6.4 and older no longer can. Install the newest one with iloader.
- *SideStore cannot install or renew:* turn on the VPN, and be on Wi-Fi. After an update of iOS, SideStore may need a [new pairing file](https://docs.sidestore.io/docs/advanced/pairing-file).
- *"SideStore is not on this device":* the app was installed in another way. Install SideStore, and then this app with it.
- *"iOS does not take the game with this certificate":* renew the app in SideStore, then tap **Get it from SideStore** again.
- Anything else about SideStore: its [troubleshooting page](https://docs.sidestore.io/docs/troubleshooting).

### With TrollStore, on a jailbroken device

1. If you do not have TrollStore yet: the [iOS CFW Guide](https://ios.cfw.guide/installing-trollstore/) says which iOS versions it supports and how to install it. The same site has guides for jailbreaking. Do not update iOS for this: newer versions support neither.
2. Download `SM64DS-iphone.ipa` from the [releases](https://github.com/mitch030504/sm64ds-ports/releases) and open it with TrollStore.
3. Go on with step 3 of *Install the game* above. The app should not ask for a certificate, and nothing has to be renewed. The jailbreak has to be active when you play.

This is how our iPhone SE runs it (iOS 15.8.8, Dopamine), but there we signed the app ourselves before installing it. The file from the releases has not been tried with TrollStore.

### Playing

**You start in Tango's launcher**, as on the other devices: PLAY, settings, mods and signing in. Its moving pictures are left out. The three lines at the top of the game are our menu, with the keyboard, the camera, and moving, showing and hiding the buttons. The d-pad shows by itself when you play online. Your saves are in the Files app, in the app's folder `save`.

**Signing in**, for Adventure Online: tap **Sign in** in the launcher and choose where.

- **On this iPhone** opens the page in the iPhone's browser. On iOS 15, GitHub's page for two-factor authentication does not work there: use the other way.
- **On another device** shows a QR code. Open it with a phone or computer on the same Wi-Fi and sign in there. The browser then says that `127.0.0.1` cannot be reached. That is right: copy that whole address, paste it into the page of the QR code and send it. You have 5 minutes. If the page of the QR code does not open, check that the browser may reach devices on your local network, and that no VPN is on, SideStore's neither.

**Please tell in an [issue](https://github.com/mitch030504/sm64ds-ports/issues) how far you got**, also when it works: which device, which iOS, how long it took, and the file `last-game.log` from the app's folder in the Files app. Never send your certificate or your `.nds` file.

## Controls in VR

**Menus, the launcher and flat screens** are worked by pointing. A beam comes out of your hand; the other hand takes over when you pull its trigger.

**In a level** the buttons are those of a gamepad: left stick walks, right stick turns the camera, A jumps, B attacks. The launcher's Controls page changes them:
click a button there, point away from the screen and press the new one.

| | |
|---|---|
| Trigger | clicks where the hand points: the launcher, the pause menu, minigames, the keyboard |
| Right stick up/down | scrolls where the hand points |
| Left grip | shows and hides the keyboard: typing in the launcher, chat, photo mode, map, save states, party and more |
| Right grip | touches the screen in a level, where the trigger belongs to the game |
| Hold View | looks straight ahead again, at the right height |
| Hold View + right stick up/down | sets the height |

The bottom row of the keyboard changes how a level looks:

- **View**: game (the game's camera), table (small, in your room) or Mario (out of his eyes)
- **Turn**: smooth, or in steps of 30 or 45 degrees
- **Edges**: clear, or darker while things move fast. Helps if VR makes you ill
- **World**: how large everything is

The launcher stands on a screen of its own in the headset. A real keyboard and mouse work there too. Links, and the page to sign in, open in
the Frame's own browser with its own keyboard; close it to be back in the launcher. For a window as on a PC instead, set the launch options
of the Steam entry to `SM64DS_VR_FLAT=1 %command%`.

## Known limits in VR

- Not tried yet: voice chat with the headset's own microphone. Signing in was tried with a made-up account server, not with a real Tango account
- The launcher's **Render scale** counts for the flat 2D parts only, and in VR nothing above 4 is used, because more only costs pictures
- In very full places the roundest shapes far away are drawn with fewer triangles for a moment, to stay at 120 pictures a second
- When a level closes, a few pictures are shown twice
- F6 (**Report** on the keyboard in the headset) saves its report in `~/sm64ds-vr/reports` and does not send it to Tango. Add the file to an
  [issue](https://github.com/mitch030504/sm64ds-ports/issues) here if you like
- Mods that are Windows programs are translated too. The six tried so far load and run; one made for another version of the game does not, just as on Windows

## How it works

This is a fork of [tangosdev/sm64ds-pc-port](https://github.com/tangosdev/sm64ds-pc-port). What is new is in the folders below; everything else
is Tango's source, unchanged ([its README](README-PC.md)). These versions do not build from that source, because the public source has no online play or
launcher. They start from the finished PC release instead.

| | |
|---|---|
| `port/x86/` | for all: the translator, and what answers the game in place of Windows. Also the headset's side (`host.c`, `vr_game.c`) |
| `port/x86/launcher/` | Tango's launcher on Linux, and the installer and AppImage for the Steam Frame |
| `port/x86/quest/` | the Quest app |
| `port/wasm/host_*/` | drawing for both eyes, the headset, its controllers |
| `port/android/` | the phone app: screen, touch, sound, and what builds the game on the phone |
| `port/ios/` | the iPhone app: start page, touch, and the compiler and signing inside it |
| `port/linux/` | the desktop: its window, the starter, and what builds the AppImage. The rest it shares with the phone |

[GitHub Actions](https://github.com/mitch030504/sm64ds-ports/actions/workflows/ports.yml) runs quick tests on pushes to main and on pull requests. The ports workflow builds packages affected by the changed files. Release tags and manual runs build all five ports. The iPhone app also has a separate workflow for changes on main. Android and Quest test builds use test keys and cannot install over a released app.
On main, CI skips duplicate Mac work when the matching release tag points to the same commit and its workflow has succeeded or its Mac job is running or has succeeded. A queued Mac job gets up to a minute to start. On lookup failure or timeout, the main build proceeds. Run the packaging checks with `bash port/x86/ci/packaging.sh`.
`port/x86/ci/check.sh DIR` checks on your own PC in seconds that all C code compiles and links, without the game.

`port/x86/x86c.py` turns the machine code of `walk_window.exe` into C, function by function, and clang makes a program of that on the device.
`win*.c` answers the Windows functions it calls. `hooks.txt` names the few functions that are replaced to get the 3D scene. For VR, `vr_game.c` and
`port/wasm/host_frame/` draw that scene for both eyes with Vulkan and OpenXR; for phones, `draw_game.c` and `port/android/native/` draw it once.

Tests: `port/x86/difftest.py` compares the translation with the original machine code in an emulator. `port/wasm/host_frame/vr_test.c`,
`bleed.h`, `keys.c` and `port/x86/clip.c` have small tests of their own; the first line of each says how to run them.

## Credits and licence

MIT, see [LICENSE](LICENSE). The game's port is by [Tango](https://github.com/tangosdev/sm64ds-pc-port) and everyone in its credits. Parts of the Linux
host come from [h2ug's PS3 version](https://github.com/h2ug/sm64ds-ps3). [stb_image](https://github.com/nothings/stb) is by Sean Barrett (public domain
or MIT), the [OpenXR headers](https://github.com/KhronosGroup/OpenXR-SDK) are by the Khronos Group (Apache 2.0 or MIT). Written with Claude, Anthropic's
coding assistant. What the Quest and Android apps bring along, and its licences, is listed in `assets/LICENSES.txt` inside each of them; `port/x86/quest/build/all.sh` and
`port/android/build/all.sh` make them.

Super Mario 64 DS belongs to Nintendo. This project is not connected with Nintendo.
