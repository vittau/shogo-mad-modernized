# Shogo: Mobile Armor Division — native for Mac and Linux

> **On a Steam Deck or a Linux PC?** This fork is where the Linux version is made. Get it
> from [Releases](https://github.com/vittau/shogo-mad-modernized/releases) and follow the
> [Linux guide](docs/linux.md). The rest of this page is about the Mac.

Play Monolith's 1998 anime mech shooter on a modern Mac. No Windows, no emulator, no
virtual machine: Shogo runs natively on Apple Silicon, with sharp high-resolution graphics,
full music and sound, and the original campaign from start to finish.

You bring your own copy of the game (from GOG or Steam); this project gives it a new engine to run on.

## What's new

### V1.1 — Enemy AI and visual fixes

Choose Classic, Balanced, or Custom in [Options > Enemy AI](#enemy-ai).
Balanced gives you more time to react and disables enemy critical hits. Custom lets you
tune each setting. This release also fixes destroyed objects reappearing and improves
the menu background on triple monitors.

### V1.0 — Triple monitors, muzzle flashes, and music

- **Triple-monitor mode** renders a continuous view across three matching displays
  using Metal. The side views follow the centre camera as you look up and down.
  Your weapon, crosshair, HUD, and menus stay on the centre screen.
- **Triple FOV slider** lets you adjust total horizontal coverage from 145° to 200°
  in 5° steps. Start at 170° and adjust the side views without changing your
  centre view. Shogo remembers your choice when you quit normally.
- **Muzzle flashes** follow the barrel through recoil. With dual pistols, the flash
  stays on the pistol that fired.
- **Music fixes** restore music in menus and loading screens, make those tracks
  follow the music volume setting, and raise the in-game score relative to sound effects.

To get started, open [Options > Display](#display) and select **Triple monitor** under
**Resolution**. The **Field of view** slider is directly below it.

![Triple monitor mode: a station interior spans all three displays in one continuous view](docs/images/triple-1.webp)

![Triple monitor mode: a city street with wide peripheral vision on both side monitors](docs/images/triple-2.webp)

![Triple monitor mode: an open desert canyon, edge to edge across three displays](docs/images/triple-3.webp)

![Shogo running natively on a Mac: first-person view down a corridor, with the health, armor and ammunition HUD](docs/images/gameplay.webp)

![The Shogo launcher: Play, Import from GOG, Import from Steam, Uninstall and Quit, beside the original box art](docs/images/launcher.webp)

## What you get

- **The whole single-player campaign.** All the levels, cutscenes, briefings, weapons and
  mechs, on foot and in the MCA.
- **Crisp, modern graphics.** Play at your Mac's native resolution in a window or full
  screen, with smooth textures and anti-aliased edges, or switch to Original for the
  authentic 1998 look.
- **The real soundtrack.** Shogo's interactive music, which shifts between calm and
  combat as the action heats up, plus all the sound effects in 3D.
- **The intro movies** — or skip them, your call.
- **Saving that just works.** Quick save and quick load, plus the full save/load menus.
- **Comfortable controls.** WASD and mouse look, always-run, a dedicated reload key, the
  mouse wheel as a bindable button, and every key rebindable.

## What you need

- A Mac with Apple Silicon (M1 or newer).
- Shogo from [GOG](https://www.gog.com/game/shogo_mobile_armor_division) or
  [Steam](https://store.steampowered.com/app/610860). You don't need a PC:
  - **GOG:** the Windows installer file (`setup_shogo_-_mobile_armor_division_….exe`),
    downloaded from your GOG library.
  - **Steam:** Steam on the Mac won't download Shogo, because it's a Windows game. Valve's
    command-line tool SteamCMD can, and you can install it with [Homebrew](https://brew.sh).
    The launcher shows the two commands to run in Terminal and has buttons to copy them.

**Mac only, on purpose.** This project is about making Shogo run as well as possible on
Apple Silicon Macs, so it uses Metal and other macOS features directly. Windows and Linux
versions aren't planned, and pull requests adding them won't be merged, but you're welcome
to fork the project and take it there yourself.

## Getting started

1. **Open `Shogo.app`.** The launcher appears. The V1.1 ZIP contains an ad hoc signed build
   without Apple notarization. macOS may ask you to confirm before opening it.
2. **Import your game.**
   - **GOG:** click **Import from GOG…** and pick the GOG installer (or just drag it onto
     the window). It takes a few seconds; the launcher reads the game straight out of the
     installer and checks every file, without running any Windows code.
   - **Steam:** point at **Import from Steam…** and the launcher shows three steps, with
     buttons that copy each Terminal command for you:
     1. Install SteamCMD with [Homebrew](https://brew.sh): `brew install --cask steamcmd`.
     2. Download Shogo with SteamCMD. Put your Steam username in the copied command; it
        asks for your password and Steam Guard code, and saves the game to
        `~/Downloads/Shogo Steam`.
     3. Click **Import from Steam…** and pick that folder (the one with `SHOGO.REZ` in it),
        or drag the folder onto the window. A Steam copy from a PC
        (`steamapps/common/Shogo`) works too.

     Once it's imported, you can delete the download.
3. **Press Play.** That's it.

Importing again later (say, after downloading the game again) keeps your saves and key bindings.

### Where your files are

| What | Where |
|---|---|
| The game (what the import copies) | `~/Games/Shogo` |
| Your saves and settings (key bindings, display options) | `~/Library/Application Support/Shogo Recomp/Game` |

**Uninstall…** in the launcher removes `~/Games/Shogo` and nothing else. Your saves and
settings stay where they are, ready for when you import the game again. To remove those
too, delete the `Shogo Recomp` folder yourself.

> Get `Shogo.app` from the [Releases](https://github.com/Solid07/shogo-mad-recomp/releases)
> page. Extract the ZIP and drag Shogo to Applications. To build it yourself, see
> [Building it](#building-it) below.

## Settings

### Enemy AI

Open **Options > Enemy AI** and use Left or Right to choose a mode. All five values
update as you cycle through the modes. Only Custom allows editing. Changes apply
during play and are saved when you quit normally. The menu keeps your Custom values
when you switch modes. These settings affect NPC attacks on the player.

| Mode | Reaction delay | Aim spread | Damage | Enemy critical hits |
|---|---|---|---|---|
| Classic | No added delay | 100% | 100% | On |
| Balanced (default) | 300–600 ms | 150% | 100% | Off |
| Custom | 0–1500 ms | 0–300% | 25–200% | On or off |

In **Custom**, set both reaction times to the same value for a fixed delay.
The delay applies when an enemy first sees you and after you break line of
sight for more than half a second. Higher spread makes enemies less accurate.
At 100%, the original difficulty and marksmanship settings determine their aim.
Select **Reset Custom** and press Enter to restore the Balanced values.

### Display

Graphics options are in the game under **Options > Display**:

| Setting | What it does |
|---|---|
| **Resolution: Original** | A small window at the game's original resolution, for the classic look |
| **Resolution: Enhanced / Enhanced 2x** | A bigger window (about half or most of your screen), drawn at full sharpness |
| **Resolution: Native** | Full screen at your display's full resolution |
| **Resolution: Triple monitor** | One Metal window across three matching displays |
| **Field of view** | How much you see from side to side, from 90° (the original, and the default) to 120° in 5° steps. The weapon, scopes and cutscenes stay as they are. On a triple monitor it's the total across the three screens, from 145° to 200°, 170° by default. |
| **Intro movies** | Play or skip the Monolith logo and intro on startup |

Changes apply immediately.

For **Triple monitor**, align three displays of the same size and scaling in one horizontal row
in System Settings > Displays. In Desktop & Dock > Mission Control, turn off
**Displays have separate Spaces**. If you changed that option, log out and back in.
In Shogo, move right from **Native** to **Triple monitor**, then down to **Field of view**.
Use Left and Right to adjust the side views. The centre view, aiming point, weapon,
menus and HUD stay fixed. The game remembers the setting when you quit normally.

Start at 170° for side monitors angled inward by 20°. Try 145° for three flat
displays. Higher values show more peripheral scenery and can make lines appear
to bend at the bezels if the monitors are angled less than the view assumes.
Select **Native** to return to a single display.

## Controls

Modern WASD-and-mouse controls out of the box; the original game's keys still work too.
Every key can be changed in the game's **Options** menu. Gamepads work as well: see
[their buttons](docs/linux.md#controls).

| Action | Key |
|---|---|
| Move / strafe | WASD |
| Look | Mouse |
| Fire | Left mouse button / Ctrl |
| Jump | Space |
| Crouch | C |
| Tractor beam | F |
| Pick a weapon | 1–0, or [ and ] for previous / next |
| Reload | R |
| Walk (you run by default) | Hold Shift |
| Quick save / quick load | F6 / F7 |
| Skip a movie | Escape |

## Linux and the Steam Deck

This fork is about bringing Shogo to Linux, the Steam Deck first. It's early: the
[Linux guide](docs/linux.md) says how to install and play it.

## What's not there yet

- **Multiplayer.** Single-player only for now.
- Saves from the original Windows game can't be loaded — start a fresh campaign.

Found a bug? Open an issue and say which level you were on and what happened.

## Building it

You'll need [Homebrew](https://brew.sh), Xcode's command-line tools, and one extra
download: Monolith's own released Shogo source code (`shogsrc22.zip`, on ModDB as
"Shogo Mobile Armor Division Source Code"). Monolith's licence lets Shogo owners use it
but not share it, so it isn't included here.

```bash
brew install cmake sdl3
```

Then, in this folder, unpack the source and build:

```bash
mkdir -p third_party/shogsrc22/installer
unzip shogo_sourcecode22.zip -d third_party/shogsrc22/installer
python3 -I tools/is3extract.py third_party/shogsrc22/installer/data.z third_party/shogsrc22/source
cmake -S . -B build
cmake --build build -j
```

The finished app is `build/Shogo.app`. Developer tools, tests and how the engine works are
covered in the [developer notes](docs/development.md).

## Credits and legal stuff

Main credit goes to https://github.com/eriken/shogo-mad-recomp

Linux version by vittau (leoa.jogador-19@icloud.com).

**THIS PORT IS NOT MADE BY OR SUPPORTED BY Monolith Productions, or any of its affiliates
and subsidiaries.**

This is a free fan project. The repository contains only its own code: no game files, art,
music or Monolith source. The game's data is read from your own copy at runtime and never
shipped with the app. The app includes a build of the game code from Monolith's released
Shogo source, under that source's licence; it's free and only works with the full game.
