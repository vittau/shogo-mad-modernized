# Shogo on Linux and the Steam Deck

This is an early version for 64-bit PCs (x86_64) with a Vulkan graphics driver. The
Steam Deck has everything it needs. You need your own copy of Shogo, from Steam or GOG.

Get it from the [Releases](https://github.com/vittau/shogo-mad-modernized/releases) page.
Something wrong? [Open an issue](https://github.com/vittau/shogo-mad-modernized/issues), or
write to leoa.jogador-19@icloud.com (vittau, who makes the Linux version). The original
project is Erik Wessel's, with additional development by Solid07.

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

If buttons do nothing in Gaming Mode, or something other than the list below, open the
game's controller settings in Steam and pick the **Gamepad with Joystick Trackpad** layout.
The others may send keys and mouse clicks instead of the gamepad's buttons. The back buttons
(L4, R4, L5, R5) do what you give them there.

## Controls

| Action | Gamepad | Keyboard and mouse |
|---|---|---|
| Move (walk: push the stick a little) | Left stick | WASD (walk: Shift) |
| Look | Right stick | Mouse |
| Fire | R2 | Left button |
| Zoom (weapons with a scope) | L2 | The weapon's number again |
| Weapon wheel | Hold L1 | |
| Previous / next weapon | D-pad up / down (previous: tap L1 too) | [ / ] |
| Jump | A | Space |
| Double jump (high, in a mech) | X | Z |
| Crouch | B | C |
| Vehicle mode (in a mech) | Y | V |
| Tractor beam | R1 | F |
| Crosshair | L3 | X |
| Quick save | D-pad left | F6 |
| Quick load | D-pad right, held for half a second | F7 |
| Weapons and ammunition | | I |
| Outside view | R3 | B |
| Objectives | View | F1 |
| Menu, skip a movie | Menu | Escape |

L1, R1, L2 and R2 are LB, RB, LT and RT on an Xbox pad; View and Menu are its Back and
Start.

The further the left stick is pushed, the faster you go, evenly up to a run at nine tenths of
the way.

**Options > gamepad** changes any of these but the sticks and Menu. It also has the look
speed, inverted looking, and whether the right stick looks both ways, only sideways or
only up and down. **Left dead zone** and **right dead zone** are how far each stick goes
before it does anything, 0% to begin with, so that Steam Input's own settings are all that
counts on the Deck. With another gamepad, raise them if you walk or turn with the sticks let
go. Choose an action with A, then press its new button; X leaves it without
one. Actions with no button to begin with are there too: each weapon, reload, turning
around...

In menus, the D-pad or left stick moves, A chooses and B goes back.

### The weapon wheel

While its button is held, the game slows to a tenth of its speed and a wheel shows the
weapons you have, on foot or for your mech. Point at one and let go to take it; let go
without pointing to keep yours. **Options > gamepad > wheel pointer** chooses what points:
the right stick, the left stick or the mouse. Only that one does, so a gyroscope doesn't
disturb a stick's choice.

### Aiming with the Steam Deck's gyroscope

The game takes the mouse and the gamepad at the same time. In the game's controller
settings in Steam, keep a gamepad layout and set the gyroscope's behaviour to a mouse. **Options > gamepad > look stick** can leave one way of
looking to the gyroscope; the stick still has all of the weapon wheel.

For fine aiming, put **Options > mouse > sensitivity** at its lowest and raise the
gyroscope's in Steam: each step of the mouse then turns the view by less. Where Steam asks
for the dots in a full turn (360°), it's 5027 at the lowest and 1359 at the usual setting.

## Where things are

| What | Where |
|---|---|
| The imported game | `~/Games/Shogo` |
| Saves and settings (`autoexec.cfg`) | `~/.local/share/shogo-recomp/Game` |
| What the last game printed, for bug reports | `~/.local/share/shogo-recomp/shogo.log` |
