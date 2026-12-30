# Shogo on Linux and the Steam Deck

This is an early version for 64-bit PCs (x86_64) with a Vulkan graphics driver. The
Steam Deck has everything it needs. You need your own copy of Shogo, from Steam or GOG.

**THIS PORT IS NOT MADE BY OR SUPPORTED BY Monolith Productions, or any of its affiliates
and subsidiaries.**

## Install it on a Steam Deck

1. Switch to Desktop Mode (hold the power button, then **Switch to Desktop**).
2. Extract `Shogo-linux-….tar.gz` somewhere it can stay, like your home folder.
3. Get the game's files ready:
   - **GOG:** download the Windows installer (`setup_shogo_-_mobile_armor_division_*.exe`)
     into Downloads. Don't run it.
   - **Steam:** install Shogo: Mobile Armor Division in Steam as usual.
4. Open the `Shogo` folder and start `shogo`. Choose **Import from GOG** or **Import from
   Steam**. It takes a few seconds, then **Play** is ready.
5. To play in Gaming Mode, right-click `shogo` and choose **Add to Steam**. It's then in
   your library under **Non-Steam**.

If the buttons do nothing in Gaming Mode, open the game's controller settings in Steam and
pick the **Gamepad with Joystick Trackpad** layout.

## Controls

| Action | Gamepad | Keyboard and mouse |
|---|---|---|
| Move (walk: push the stick a little) | Left stick | WASD (walk: Shift) |
| Look | Right stick | Mouse |
| Fire | RT | Left button |
| Previous / next weapon | LB / RB | [ / ] |
| Jump | A | Space |
| High jump (in a mech) | LT | Z |
| Crouch | B | C |
| Reload | X | R |
| Vehicle mode (in a mech) | Y | V |
| Tractor beam | D-pad up | F |
| Outside view | D-pad down | B |
| Quick save | D-pad left | F6 |
| Ammunition | D-pad right | I |
| Look straight ahead | R3 | |
| Objectives | View (Back) | F1 |
| Menu, skip a movie | Menu (Start) | Escape |

In menus, the D-pad or left stick moves, A chooses and B goes back. **Options > Mouse >
invert** turns the right stick upside down too. For a faster or slower right stick, add a
line like `"GamepadSensitivity" "1.5"` to `autoexec.cfg` (below).

## Where things are

| What | Where |
|---|---|
| The imported game | `~/Games/Shogo` |
| Saves and settings (`autoexec.cfg`) | `~/.local/share/shogo-recomp/Game` |
| What the last game printed, for bug reports | `~/.local/share/shogo-recomp/shogo.log` |
