# Changes

Each release's section here becomes its release notes on GitHub, so write it for
players. The Release workflow refuses to publish a version that has no section.

## linux-beta-6

- **Lifts that hold still at the top.** Since beta 3, the lifts that go back by themselves
  kept sinking and rising under you for as long as you stood on them. They wait for you to
  step off now. It showed most on the two small ones in the fortress, on the way to
  Gabriel.

## linux-beta-5

- **Ryo waits for his door.** In the last room, his mech ran straight through its closed
  door and was on top of you when the cutscene ended. The door opens now, and he comes out
  once it's up. Load a save from before this level: one made in it keeps the old door.
- **Doors, glass, signs and crates that did nothing.** A dozen levels have two with the same
  name, and the second was only scenery: you could walk or shoot through it, and it never
  opened or broke.

## linux-beta-4

- **The museum's tunnel stays flooded after loading, too.** Beta 3's fix only held until you
  loaded a save made with the fan already off. Such saves are fine now; nothing to redo.

## linux-beta-3

Two fixes for places where beta 2 could leave you stuck. Saves and settings carry on.

- **Lifts go when you're on them.** Stepping on a lift a little early and standing there
  waiting, it never left; and calling it from the button and then stepping on could turn it
  straight back. It showed most with Kura, who has to come along.
- **The museum's tunnel stays flooded.** In the History of Warfare museum, switching off the
  big fan took the water with it, and there was no swimming up to the level above.

## linux-beta-2

Fixes for what a playthrough on the Steam Deck ran into. Saves and settings carry on.

- **Menus pause the game.** The level went on behind the menu, the mission log, dialogs
  and the Pause key, and you could come back to find yourself dead.
- **No more blast of sound on leaving a menu.** Its clicks were held back while the game was
  paused, and all played at once.
- **Walk as fast as you push.** The left stick goes smoothly from a creep to a run, in any
  direction rather than eight. The run starts at nine tenths of the way, so holding it is
  no work.
- **The cat comes to the squeaky toy.** Shots passed through it (and through bodies on the
  ground), so "Stray Cat" couldn't be finished.
- **Fast lifts carry you.** They went up through whoever stood on them, as in the
  Communications Facility.
- **Ladders are climbable.** Looking only a little upwards, you hung at the bottom or crept
  up, the slower the higher the frame rate, and slid back from the top.
- **The bridge cutscene in Maritropa plays once.** It started over for as long as your mech
  stood where it had begun.
- **Dead zones.** **Options > gamepad** has one for each stick, in steps of 1%. They start
  at 0, for setting them in Steam Input instead; the fixed 20% there used to be is gone. If
  you walk or turn with the sticks let go, raise them.

## linux-beta-1

The first Linux version, for the Steam Deck above all. It's a beta: it has been played on
one Steam Deck (nothing else yet), and not through the whole campaign. Single-player only.

- **Mechs crush what they step on.** Walking or driving a mech over people and small
  parked cars destroys them again. They used to come through it unharmed.
- **Linux and the Steam Deck.** A first version for 64-bit PCs, drawing with Vulkan. The
  launcher finds the game in your Steam library, or GOG's installer in Downloads. See
  the [Linux guide](docs/linux.md).
- **Gamepads.** Play and use the menus with a gamepad, on the Mac too. The buttons are
  listed in the [Linux guide](docs/linux.md#controls), and **Options > gamepad** changes
  them.
- **Weapon wheel.** Hold L1 on a gamepad to choose a weapon from a wheel while the game
  runs in slow motion behind it.
- **Smoother HUD, menus and text.** They're enlarged evenly to the screen's resolution
  instead of in blocks of uneven size. `+SmoothHUD 0` brings the blocks back.
- **Field of view.** **Options > Display > field of view** goes from the original 90° to
  120°. The weapon keeps its size, and scopes and cutscenes look the same.
- **Music in the fortress.** The level asks for a music folder under a name the game
  doesn't have, so it was silent.
- In a yes/no question, Enter is yes and Escape is no, as well as Y and N.

## 1.1

- Choose **Classic**, **Balanced**, or **Custom** in **Options > Enemy AI**. Balanced
  is the default. It adds a 300–600 ms reaction delay, increases aim spread by 50%,
  and disables enemy critical hits while preserving base damage.
- Adjust reaction times, aim spread, damage, and critical hits in Custom. Presets
  show their values in darker text and keep your Custom settings when you switch.
- Destroyed ammo crates and other breakable objects stay gone after loading a save.
- Triple-monitor menus show the full logo and keep the original main menu text size.

## 0.3.1

- **Uninstall asks in the launcher.** Uninstall no longer opens a separate dialog box. The
  first press asks you to press Enter (or click) again to confirm. Esc, choosing another
  row, or waiting a few seconds calls it off.

## 0.3.0

- **The game moves to `~/Games/Shogo`.** The imported game now sits in `~/Games/Shogo`.
  Your saves and settings stay where they were, in
  `~/Library/Application Support/Shogo Recomp/Game`. The first time you open the new
  version, the launcher moves an existing import there for you.
- **Uninstall.** A new **Uninstall…** button in the launcher removes the game from
  `~/Games/Shogo` after asking first. Your saves and settings are kept, so they're
  there again when you re-import.

## 0.2.2

- **App icon.** Shogo now has its own icon, so Finder, Spotlight and launchers like
  Raycast no longer show a blank one. It's original art, not the game's. While you
  play, the Dock still shows the game's own icon.

## 0.2.1

- **Opens without a warning.** The app is now signed by its developer and notarized
  by Apple, so macOS no longer says it "couldn't verify" Shogo the first time you
  open it.

## 0.2.0

- **Import from Steam.** Steam's copy of Shogo is Windows-only, so the launcher
  shows how to download it with SteamCMD (installed with Homebrew), with buttons
  that copy each Terminal command. Then pick the downloaded folder to import it.
- **Pick or drop either copy.** Import from GOG asks for the GOG installer, and
  Import from Steam asks for the game folder. You can also drag either onto the
  launcher.
- **WASD by default.** New players start with WASD movement and mouse look.
  Importing again keeps your own key bindings and saves.
- **Multiplayer says it isn't ready yet**, instead of opening menus that can't
  connect.

## 0.1.0

- **First release.** Shogo's whole single-player campaign runs natively on Apple
  Silicon. That includes the levels, cutscenes, music and sound, the intro movies,
  and saving. The game runs at your Mac's native resolution, or in the Original look.
- **Import from GOG.** The launcher reads the game straight out of GOG's installer,
  without running any Windows code.
