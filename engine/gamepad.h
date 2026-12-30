// Gamepads: turns sticks and buttons into the game's commands (Forward,
// Fire...) and looking around while playing, and into the keys its menus know
// (arrows, Enter, Escape) the rest of the time. Knows nothing of SDL:
// shogo_main reads the pads.
#ifndef SHOGO_ENGINE_GAMEPAD_H
#define SHOGO_ENGINE_GAMEPAD_H

#include <utility>
#include <vector>

namespace shogo {

enum PadButton {
    PadA, PadB, PadX, PadY,  // by place, as on an Xbox pad: A is the bottom one
    PadLB, PadRB, PadLT, PadRT,
    PadBack, PadStart, PadL3, PadR3,
    PadUp, PadDown, PadLeft, PadRight,
    PadButtonCount
};

struct PadState {
    bool button[PadButtonCount] = {};
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0;  // -1..1, + is right and down
};

class Gamepad {
public:
    struct Output {
        std::vector<const char *> commands;      // held now, by the config's action names
        std::vector<std::pair<int, int>> keys;   // virtual-key code; 1 pressed, 2 repeated, 0 released
        float yaw = 0, pitch = 0;                // radians to turn this frame, + is right and down
    };
    // Once a frame. `playing`: the game takes commands (in a world, no menu).
    Output update(const PadState &pad, bool playing, double dt, float sensitivity = 1);

private:
    struct Key {
        int vk = 0;          // the key this button is holding down
        double repeat = 0;   // seconds to its next repeat
    };
    bool m_was[PadButtonCount] = {};
    bool m_command[PadButtonCount] = {};  // pressed while playing: acts until let go
    Key m_key[PadButtonCount];
    bool m_stickReady = true;  // for the menus: false until a stick pushed in play is let go
};

}  // namespace shogo

#endif
