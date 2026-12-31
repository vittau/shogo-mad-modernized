// Gamepads: the sticks move and look while playing, and the buttons do what
// they're bound to (Input, device "##gamepad"). The rest of the time both are
// the keys the game's menus know (arrows, Enter, Escape). Knows nothing of
// SDL: shogo_main reads the pads.
#ifndef SHOGO_ENGINE_GAMEPAD_H
#define SHOGO_ENGINE_GAMEPAD_H

#include <string>
#include <utility>
#include <vector>

namespace shogo {

enum PadButton {
    PadA, PadB, PadX, PadY,  // by place, as on an Xbox pad: A is the bottom one
    PadLB, PadRB, PadLT, PadRT,
    PadBack, PadStart, PadL3, PadR3,
    PadUp, PadDown, PadLeft, PadRight,
    PadL4, PadR4, PadL5, PadR5,  // on the back, where the pad has them and Steam passes them on
    PadButtonCount
};

// Their names in autoexec.cfg and the gamepad menu, as on a Steam Deck: "A",
// "L1", "D-pad Up". padButton is the reverse (any case), -1 if unknown.
const char *padButtonName(int button);
int padButton(const std::string &name);

struct PadState {
    bool button[PadButtonCount] = {};
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0;  // -1..1, + is right and down
};

enum class PadMode {
    Play,   // the game takes commands (in a world, no menu)
    Menus,  // menus, dialogs, movies and cutscenes
    Bind,   // a menu waits for a button to bind; Start calls it off
};

class Gamepad {
public:
    struct Output {
        std::vector<const char *> commands;      // the left stick's, by the config's action names
        std::vector<int> buttons;                // held as bound buttons (Play)
        std::vector<int> pressed;                // pressed just now (Bind)
        std::vector<std::pair<int, int>> keys;   // virtual-key code; 1 pressed, 2 repeated, 0 released
        float forward = 0, right = 0;            // the left stick's way, its length the speed (1 runs)
        float yaw = 0, pitch = 0;                // radians to turn this frame, + is right and down
    };
    // Once a frame. The dead zones, 0 to 0.8, are how far each stick
    // goes before it does anything in play.
    Output update(const PadState &pad, PadMode mode, double dt, float sensitivity = 1, float leftDead = 0, float rightDead = 0);

private:
    struct Key {
        int vk = 0;          // the key this button is holding down
        double repeat = 0;   // seconds to its next repeat
    };
    bool m_was[PadButtonCount] = {};
    bool m_bound[PadButtonCount] = {};  // pressed while playing: acts until let go
    Key m_key[PadButtonCount];
    bool m_walks = false;      // the left stick is pushed no further than a walk
    bool m_stickReady = true;  // for the menus: false until a stick pushed in play is let go
};

// The stick that chooses in the weapon wheel. One already in use as the wheel
// opens (walking, aiming) chooses nothing until it's moved from where it was,
// and after the wheel closes it does nothing until it's let go, so taking a
// weapon doesn't turn the camera.
class WheelStick {
public:
    // Once a frame, before Gamepad::update: centres the stick in `pad` while
    // it's taken. True when it points somewhere, with that in x and y.
    bool update(PadState &pad, bool left, bool open, double dt, float *x, float *y);

private:
    bool m_taken = false, m_moved = false, m_wasOpen = false;
    double m_used = 0;  // seconds it's been pushed
    float m_startX = 0, m_startY = 0;
};

}  // namespace shogo

#endif
