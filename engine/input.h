// Game input: the actions and bindings the config files set up (AddAction,
// rangebind, scale), key and mouse state, and the queries the game makes
// (IsCommandOn, GetAxisOffsets). A gamepad's buttons are bound like keys, on
// the device "##gamepad" ("R2", "D-pad Up").
//
// Keys are tracked by DirectInput scan code, which is what the config files
// bind ("##57" is the space bar).
#ifndef SHOGO_ENGINE_INPUT_H
#define SHOGO_ENGINE_INPUT_H

#include "engine/gamepad.h"

#include <map>
#include <string>
#include <vector>

namespace shogo {

class Input {
public:
    enum Device { Keyboard, Mouse, Pad };

    // A console command for the input system. Returns false if it isn't one.
    // Ours: GamepadDefaults binds the gamepad's usual buttons; GamepadSetUp does
    // if none are bound, or only the usual ones of an earlier version.
    bool command(const std::vector<std::string> &args);

    void keyDown(int dik)
    {
        if (dik <= 0 || dik >= 256) return;
        m_keys[dik] = true;
        if (m_trackKeyboard) m_tracked.push_back({Keyboard, dik});
    }
    void keyUp(int dik) { if (dik > 0 && dik < 256) m_keys[dik] = false; }
    void mouseButton(int button, bool down)
    {
        if (button < 0 || button >= 8) return;
        m_buttons[button] = down;
        if (down && m_trackMouse) m_tracked.push_back({Mouse, button});
    }
    void mouseMotion(float dx, float dy) { m_delta[0] += dx; m_delta[1] += dy; }
    // A gamepad: the buttons (PadButton) it holds down now and the commands
    // its left stick gives, by the config's names for them; a button pressed
    // while one is tracked; and looking around (radians; not scaled like the
    // mouse).
    void padHeld(const std::vector<int> &buttons, const std::vector<const char *> &stick, double dt = 0);
    void padPressed(int button)
    {
        if (m_trackPad) m_tracked.push_back({Pad, button});
    }
    void dropMouseMotion() { m_delta[0] = m_delta[1] = 0; }
    void look(float yaw, float pitch) { m_look[0] += yaw; m_look[1] += pitch; }
    // Wheel movement in notches (+ away from the player). It moves the Z axis
    // (120 per notch, like DirectInput) and presses the wheel buttons
    // (kWheelUp / kWheelDown), one frame per notch: see step().
    void mouseWheel(float notches);
    // Once a frame, before the game reads commands: a wheel button pressed
    // last frame is released, else the next waiting notch presses it.
    void step();
    static constexpr int kWheelUp = 6, kWheelDown = 7;  // mouse button codes

    bool enabled = true;  // SetInputState
    bool isCommandOn(int action) const;
    bool isBoundOn(int action) const;  // by a key or button, not the stick
    // Fills offsets[3] with the mouse movement since the last call, scaled.
    void axisOffsets(float *offsets);
    void clear();

    int actionId(const std::string &name) const;
    // The actions and bindings as config lines (AddAction, rangebind, scale),
    // for autoexec.cfg.
    std::string configLines() const;
    size_t bindingCount() const { return m_bindings.size(); }

    // All commands that are on now (for OnCommandOn/Off edges).
    std::vector<int> activeCommands() const;

    // Key names as DirectInput gives them ("Space", "Up", "A"), by scan code;
    // "" if unknown. keyCode is the reverse (any case), 0 if unknown.
    static std::string keyName(int dik);
    static int keyCode(const std::string &name);
    // A mouse object's name: "X Axis", "Y Axis", "Z Axis", "Left Button",
    // "Right Button", "Middle Button", "Button 3"..., "Wheel Up", "Wheel Down"
    static std::string mouseObjectName(bool axis, int code);

    // What's bound to each key or mouse object, for GetDeviceBindings.
    struct Trigger {
        bool axis = false;
        int code = 0;
        std::string name;  // keyName / mouseObjectName
        float scale = 1;
        std::vector<std::pair<int, std::string>> actions;  // id, name
    };
    std::vector<Trigger> triggers(Device device) const;

    // Device tracking (StartDeviceTrack...): key and button presses are
    // queued until taken.
    struct Tracked {
        Device device = Keyboard;
        int code = 0;  // scan code, mouse button or PadButton
    };
    void startTrack(bool keyboard, bool mouse, bool pad)
    {
        m_trackKeyboard = keyboard;
        m_trackMouse = mouse;
        m_trackPad = pad;
        m_tracked.clear();
    }
    void endTrack() { startTrack(false, false, false); }
    bool tracking() const { return m_trackKeyboard || m_trackMouse || m_trackPad; }
    bool trackingPad() const { return m_trackPad; }
    bool trackingMouse() const { return m_trackMouse; }
    std::vector<Tracked> takeTracked() { return std::move(m_tracked); }

private:
    struct Binding {
        Device device = Keyboard;
        bool axis = false;
        int code = 0;     // scan code, mouse button or axis 0..2, PadButton
        int action = 0;
        std::string object;  // as written in the config (for scale lines)
    };
    bool pressed(const Binding &b) const;
    void padDefaults(bool onlyIfUntouched);
    static constexpr double kHoldToLoad = 0.5;  // seconds, for a gamepad's quick load
    static bool parseObject(Device dev, const std::string &obj, bool *axis, int *code);
    void setScale(Device dev, const std::string &obj, float scale);

    std::map<std::string, int> m_actions;  // lower-case name -> id
    std::map<std::string, std::string> m_actionNames;  // lower-case name -> as written
    std::map<int, std::string> m_scaleObjects;  // mouse axis -> object name as written
    // Bindings for devices we don't read yet (joysticks), kept to write back.
    std::vector<std::vector<std::string>> m_otherLines;
    std::vector<Binding> m_bindings;
    std::map<int, float> m_axisScale;      // mouse axis -> scale
    bool m_keys[256] = {};
    bool m_trackKeyboard = false, m_trackMouse = false, m_trackPad = false;
    std::vector<Tracked> m_tracked;
    bool m_buttons[8] = {};
    float m_delta[3] = {};
    std::vector<int> m_padButtons;  // a gamepad's buttons held down
    double m_padTime[PadButtonCount] = {};  // seconds each has been held
    std::vector<int> m_padStick;    // actions its left stick gives
    float m_look[2] = {};
    float m_wheel = 0;          // part of a notch not yet counted
    int m_wheelWaiting[2] = {};  // notches up, down
};

// Windows virtual-key code -> DirectInput scan code (0 if unknown).
int scanCodeFromVK(int vk);

}  // namespace shogo

#endif
