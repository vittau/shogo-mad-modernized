// The weapon wheel: while its button is held the game slows down, blurred
// behind a ring of the weapons the player has, on foot or in the mech they're
// in. A stick or the mouse (Options > gamepad) points at one; letting go takes it. A quick
// press that points at nothing goes to the previous weapon.
#pragma once
#include "client_de.h"

class CRiotClientShell;

class CWeaponWheel {
public:
    void Open(CRiotClientShell *shell);
    void Close(bool choose);
    bool IsOpen() const { return m_shell != nullptr; }
    // Movement since the last call: the mouse's, or far past the edge for a stick.
    void Point(float dx, float dy);
    void Draw();

private:
    static const int kMaxSlots = 9;
    struct Slot {
        int command = 0;  // COMMAND_ID_WEAPON_...
        int weapon = -1;  // GUN_..., -1 for one the player hasn't got
        HSURFACE name[2] = {}, ammo = nullptr;  // the name's lines
        HSURFACE icon = nullptr;  // for a weapon the game has no picture of
    };
    CRiotClientShell *m_shell = nullptr;
    Slot m_slots[kMaxSlots];
    int m_count = 0;
    int m_playerMode = -1;  // what m_slots was made for
    float m_x = 0, m_y = 0;  // where it points, within a circle of 1
    float m_time = 0;        // seconds it's been open, from the first time it's drawn
    bool m_drawn = false;

    int pointed() const;  // the slot, -1 for none
    void makeSlots();
    void clearSlots();
};
