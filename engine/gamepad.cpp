#include "engine/gamepad.h"

#include <algorithm>
#include <cmath>

namespace shogo {

namespace {

const float kDeadZone = 0.2f;
const float kWalk = 0.7f;             // the left stick short of this walks
const float kYaw = 3.6f, kPitch = 2.2f;  // radians per second, stick all the way
const double kFirstRepeat = 0.4, kNextRepeat = 0.09;

enum { VkReturn = 0x0D, VkEscape = 0x1B, VkPageUp = 0x21, VkPageDown = 0x22, VkLeft = 0x25, VkUp = 0x26, VkRight = 0x27, VkDown = 0x28, VkF1 = 0x70 };

struct Mapping {
    const char *command;  // while playing
    int menuKey;          // in menus, dialogs and movies
    int playKey;          // a key the game itself reads while playing
};
const Mapping kMap[PadButtonCount] = {
    /* A */ {"Jump", VkReturn, 0},
    /* B */ {"Duck", VkEscape, 0},
    /* X */ {"Reload", 0, 0},
    /* Y */ {"VehicleModeToggle", 0, 0},
    /* LB */ {"PrevWeapon", VkPageUp, 0},
    /* RB */ {"NextWeapon", VkPageDown, 0},
    /* LT */ {"DoubleJump", 0, 0},
    /* RT */ {"Fire", 0, 0},
    /* Back */ {nullptr, VkF1, VkF1},  // the mission log: opens and closes it
    /* Start */ {nullptr, VkEscape, VkEscape},
    /* L3 */ {nullptr, 0, 0},
    /* R3 */ {"CenterView", 0, 0},
    /* Up */ {"TractorBeam", VkUp, 0},
    /* Down */ {"ChaseView", VkDown, 0},
    /* Left */ {"QuickSave", VkLeft, 0},
    /* Right */ {"ShowOrdinance", VkRight, 0},
};

}  // namespace

Gamepad::Output Gamepad::update(const PadState &pad, bool playing, double dt, float sensitivity)
{
    Output out;
    bool down[PadButtonCount];
    std::copy(pad.button, pad.button + PadButtonCount, down);

    const float left = std::hypot(pad.leftX, pad.leftY);
    float x = left > kDeadZone ? pad.leftX / left : 0, y = left > kDeadZone ? pad.leftY / left : 0;
    if (playing) m_stickReady = false;
    else if (left < 0.3f) m_stickReady = true;
    if (!playing) {
        // The left stick is the menus' arrows too, one way at a time.
        if (m_stickReady && left > 0.5f) {
            if (std::fabs(y) >= std::fabs(x)) down[y < 0 ? PadUp : PadDown] = true;
            else down[x < 0 ? PadLeft : PadRight] = true;
        }
    } else {
        // Eight directions, as the game's keys have them.
        const float kSide = 0.38f;  // sin 22.5
        if (y < -kSide) out.commands.push_back("Forward");
        if (y > kSide) out.commands.push_back("Backward");
        if (x < -kSide) out.commands.push_back("StrafeLeft");
        if (x > kSide) out.commands.push_back("StrafeRight");
        if (!out.commands.empty() && left < kWalk) out.commands.push_back("Speed");  // the port's walk key

        const float right = std::hypot(pad.rightX, pad.rightY);
        if (right > kDeadZone) {
            const float push = std::min((right - kDeadZone) / (1 - kDeadZone), 1.0f);
            const float speed = push * push * sensitivity * float(dt) / right;  // slow near the middle, for aiming
            out.yaw = pad.rightX * speed * kYaw;
            out.pitch = pad.rightY * speed * kPitch;
        }
    }

    for (int i = 0; i < PadButtonCount; ++i) {
        const bool pressed = down[i] && !m_was[i];
        Key &key = m_key[i];
        if (!down[i]) {
            if (key.vk) out.keys.push_back({key.vk, 0});
            key.vk = 0;
            m_command[i] = false;
        }
        if (pressed) {
            // What a button does is settled when it's pressed: the A that
            // chose "resume" doesn't jump, however long it's held.
            const int vk = playing ? kMap[i].playKey : kMap[i].menuKey;
            m_command[i] = playing && kMap[i].command;
            if (vk) {
                key.vk = vk;
                key.repeat = kFirstRepeat;
                out.keys.push_back({vk, 1});
            }
        } else if (key.vk >= VkPageUp && key.vk <= VkDown && !playing) {
            key.repeat -= dt;
            if (key.repeat <= 0) {
                key.repeat = kNextRepeat;
                out.keys.push_back({key.vk, 2});
            }
        }
        if (playing && m_command[i]) out.commands.push_back(kMap[i].command);
        m_was[i] = down[i];
    }
    return out;
}

}  // namespace shogo
