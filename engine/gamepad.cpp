#include "engine/gamepad.h"

#include <algorithm>
#include <cmath>
#include <strings.h>

namespace shogo {

namespace {

const float kLetGo = 0.2f;             // short of this the wheel's stick has been let go
const float kFullWalk = 0.9f;         // the left stick runs from here on: holding it all the way is work
const float kWalk = 0.7f;             // short of this share of the running speed, it's a walk
const float kYaw = 3.6f, kPitch = 2.2f;  // radians per second, stick all the way
const double kFirstRepeat = 0.4, kNextRepeat = 0.09;

enum {
    VkReturn = 0x0D, VkEscape = 0x1B, VkPageUp = 0x21, VkPageDown = 0x22, VkLeft = 0x25, VkUp = 0x26, VkRight = 0x27, VkDown = 0x28,
    VkDelete = 0x2E, VkF1 = 0x70,
    VkGamepadB = 0xC4,  // Windows' code for it: the game takes it as Escape where there's something to go back from
};

struct Button {
    const char *name;
    int menuKey;  // in menus, dialogs and movies
};
const Button kButtons[PadButtonCount] = {
    {"A", VkReturn},
    {"B", VkGamepadB},
    {"X", VkDelete},  // clears a binding
    {"Y", 0},
    {"L1", VkPageUp},
    {"R1", VkPageDown},
    {"L2", 0},
    {"R2", 0},
    {"View", VkF1},  // closes the mission log
    {"Menu", VkEscape},  // while playing too: it can't be bound
    {"L3", 0},
    {"R3", 0},
    {"D-pad Up", VkUp},
    {"D-pad Down", VkDown},
    {"D-pad Left", VkLeft},
    {"D-pad Right", VkRight},
    {"L4", 0},
    {"R4", 0},
    {"L5", 0},
    {"R5", 0},
};

}  // namespace

const char *padButtonName(int button) { return button >= 0 && button < PadButtonCount ? kButtons[button].name : ""; }

int padButton(const std::string &name)
{
    for (int i = 0; i < PadButtonCount; ++i)
        if (strcasecmp(kButtons[i].name, name.c_str()) == 0) return i;
    return -1;
}

// How far a stick is pushed beyond its dead zone: 0 at its edge, 1 at `full`.
static float pushed(float x, float y, float dead, float full)
{
    return std::clamp((std::hypot(x, y) - dead) / (full - dead), 0.0f, 1.0f);
}

Gamepad::Output Gamepad::update(const PadState &pad, PadMode mode, double dt, float sensitivity, float leftDead, float rightDead)
{
    const bool playing = mode == PadMode::Play;
    Output out;
    bool down[PadButtonCount];
    std::copy(pad.button, pad.button + PadButtonCount, down);

    const float left = std::hypot(pad.leftX, pad.leftY);
    const float walk = pushed(pad.leftX, pad.leftY, leftDead, kFullWalk);
    const float x = left > 0 ? pad.leftX / left : 0, y = left > 0 ? pad.leftY / left : 0;
    if (mode != PadMode::Menus) m_stickReady = false;
    else if (left < 0.3f) m_stickReady = true;
    if (mode == PadMode::Menus) {
        // The left stick is the menus' arrows too, one way at a time.
        if (m_stickReady && left > 0.5f) {
            if (std::fabs(y) >= std::fabs(x)) down[y < 0 ? PadUp : PadDown] = true;
            else down[x < 0 ? PadLeft : PadRight] = true;
        }
    } else if (playing && walk > 0) {
        out.forward = -y * walk;
        out.right = x * walk;
        // And the nearest of the eight ways the game's keys have, for all that
        // goes by them.
        const float kSide = 0.38f;  // sin 22.5
        if (y < -kSide) out.commands.push_back("Forward");
        if (y > kSide) out.commands.push_back("Backward");
        if (x < -kSide) out.commands.push_back("StrafeLeft");
        if (x > kSide) out.commands.push_back("StrafeRight");
        m_walks = walk < (m_walks ? kWalk + 0.05f : kWalk);
        if (m_walks) out.commands.push_back("Speed");  // the port's walk key
    }
    if (playing) {
        const float right = std::hypot(pad.rightX, pad.rightY);
        const float push = pushed(pad.rightX, pad.rightY, rightDead, 1);
        if (push > 0) {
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
            m_bound[i] = false;
        }
        if (pressed) {
            // What a button does is settled when it's pressed: the A that
            // chose "resume" doesn't jump, however long it's held.
            if (mode == PadMode::Bind && i != PadStart) out.pressed.push_back(i);
            m_bound[i] = playing && i != PadStart;
            const int vk = i == PadStart || mode == PadMode::Menus ? kButtons[i].menuKey : 0;
            if (vk) {
                key.vk = vk;
                key.repeat = kFirstRepeat;
                out.keys.push_back({vk, 1});
            }
        } else if (key.vk >= VkPageUp && key.vk <= VkDown && mode == PadMode::Menus) {
            key.repeat -= dt;
            if (key.repeat <= 0) {
                key.repeat = kNextRepeat;
                out.keys.push_back({key.vk, 2});
            }
        }
        if (playing && m_bound[i]) out.buttons.push_back(i);
        m_was[i] = down[i];
    }
    return out;
}

bool WheelStick::update(PadState &pad, bool left, bool open, double dt, float *x, float *y)
{
    float &px = left ? pad.leftX : pad.rightX, &py = left ? pad.leftY : pad.rightY;
    *x = px;
    *y = py;
    if (open && !m_wasOpen) {
        m_taken = true;
        m_moved = false;
        // Pushed along with the button, it's choosing already.
        const bool inUse = m_used > 0.2;
        m_startX = inUse ? px : 0;
        m_startY = inUse ? py : 0;
    }
    m_used = std::hypot(px, py) < kLetGo ? 0 : m_used + dt;
    m_wasOpen = open;
    if (!open && std::hypot(px, py) < kLetGo) m_taken = false;
    if (m_taken) px = py = 0;
    if (!open) return false;
    m_moved |= std::hypot(*x - m_startX, *y - m_startY) > 0.4f;
    return m_moved && std::hypot(*x, *y) > 0.5f;
}

}  // namespace shogo
