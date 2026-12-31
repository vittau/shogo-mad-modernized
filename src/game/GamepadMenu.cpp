#include "cpp_client_de.h"
#include "shogo_gamepad_menu.h"
#include "TextHelper.h"
#include "ClientRes.h"
#include "RiotCommandIDs.h"
#include "RiotMenu.h"
#include "VKDefs.h"
#include <algorithm>
#include <cstdio>
#include <string>

namespace {

// Everything a key can do, by the name the configs have for it. The label is
// one of the game's own strings, or ours where it has none.
struct Action {
    int command;
    const char *name;
    int labelID;
    const char *label;
};
const Action kActions[] = {
    {COMMAND_ID_FIRING, "Fire", IDS_CONTROL_FIRE, nullptr},
    {COMMAND_ID_ZOOM, "Zoom", 0, "zoom"},
    {COMMAND_ID_WEAPONWHEEL, "WeaponWheel", 0, "weapon wheel"},
    {COMMAND_ID_NEXT_WEAPON, "NextWeapon", IDS_CONTROL_NEXTWEAPON, nullptr},
    {COMMAND_ID_PREV_WEAPON, "PrevWeapon", IDS_CONTROL_PREVIOUSWEAPON, nullptr},
    {COMMAND_ID_CROSSHAIRTOGGLE, "CursorTog", IDS_CONTROL_CROSSHAIRTOGGLE, nullptr},
    {COMMAND_ID_JUMP, "Jump", IDS_CONTROL_JUMP, nullptr},
    {COMMAND_ID_DOUBLEJUMP, "DoubleJump", IDS_CONTROL_DOUBLEJUMP, nullptr},
    {COMMAND_ID_DUCK, "Duck", IDS_CONTROL_DUCK, nullptr},
    {COMMAND_ID_VEHICLETOGGLE, "VehicleModeToggle", IDS_CONTROL_VEHICLEMODETOGGLE, nullptr},
    {COMMAND_ID_SPECIAL_MOVE, "TractorBeam", IDS_CONTROL_TRACTORBEAM, nullptr},
    {COMMAND_ID_CHASEVIEWTOGGLE, "ChaseView", IDS_CONTROL_CHASEVIEW, nullptr},
    {COMMAND_ID_SHOWORDINANCE, "ShowOrdinance", IDS_CONTROL_SHOWORDINANCE, nullptr},
    {COMMAND_ID_OBJECTIVES, "Objectives", 0, "objectives"},
    {COMMAND_ID_QUICKSAVE, "QuickSave", 0, "quick save"},
    {COMMAND_ID_QUICKLOAD, "QuickLoad", 0, "quick load (hold)"},
    {COMMAND_ID_RELOAD, "Reload", 0, "reload"},
    {COMMAND_ID_TURNAROUND, "TurnAround", IDS_CONTROL_TURNAROUND, nullptr},
    {COMMAND_ID_CENTERVIEW, "CenterView", IDS_CONTROL_CENTERVIEW, nullptr},
    {COMMAND_ID_WEAPON_1, "Weapon_1", 0, "weapon 1"},
    {COMMAND_ID_WEAPON_2, "Weapon_2", 0, "weapon 2"},
    {COMMAND_ID_WEAPON_3, "Weapon_3", 0, "weapon 3"},
    {COMMAND_ID_WEAPON_4, "Weapon_4", 0, "weapon 4"},
    {COMMAND_ID_WEAPON_5, "Weapon_5", 0, "weapon 5"},
    {COMMAND_ID_WEAPON_6, "Weapon_6", 0, "weapon 6"},
    {COMMAND_ID_WEAPON_7, "Weapon_7", 0, "weapon 7"},
    {COMMAND_ID_WEAPON_8, "Weapon_8", 0, "weapon 8"},
    {COMMAND_ID_WEAPON_10, "Weapon_0", 0, "melee weapon"},
    {COMMAND_ID_FORWARD, "Forward", IDS_CONTROL_FORWARD, nullptr},
    {COMMAND_ID_REVERSE, "Backward", IDS_CONTROL_BACKWARD, nullptr},
    {COMMAND_ID_STRAFE_LEFT, "StrafeLeft", IDS_CONTROL_STRAFELEFT, nullptr},
    {COMMAND_ID_STRAFE_RIGHT, "StrafeRight", IDS_CONTROL_STRAFERIGHT, nullptr},
    {COMMAND_ID_STRAFE, "Strafe", IDS_CONTROL_STRAFE, nullptr},
    {COMMAND_ID_RUN, "Speed", 0, "walk"},
    {COMMAND_ID_INCSCREENRECT, "IncScreenRect", 0, "larger view"},
    {COMMAND_ID_DECSCREENRECT, "DecScreenRect", 0, "smaller view"},
    {COMMAND_ID_FRAGCOUNT, "FragCount", IDS_CONTROL_FRAGCOUNT, nullptr},
    {COMMAND_ID_MESSAGE, "SendMessage", IDS_CONTROL_SAY, nullptr},
};
const int kActionCount = int(sizeof kActions / sizeof *kActions);

// The menu's rows.
enum { LookSpeed, LookStick, Invert, LeftDeadZone, RightDeadZone, WheelPointer, FirstAction, Defaults = FirstAction + kActionCount, Back, RowCount };

const int kSpacing = 3;

void run(CClientDE *client, const std::string &command) { client->RunConsoleString(const_cast<char *>(command.c_str())); }

int lookSpeed(CClientDE *client)  // in tenths
{
    HCONSOLEVAR v = client->GetConsoleVar(const_cast<char *>("GamepadSensitivity"));
    const float speed = v ? client->GetVarValueFloat(v) : 1;
    return speed > 0 ? std::clamp(int(speed * 10 + 0.5f), 2, 40) : 10;
}

// Settings with three choices, by their numbers (GameHost::gamepad).
const char *const kLookSticks[] = {"both", "horizontal", "vertical"};
const char *const kWheelPointers[] = {"right stick", "left stick", "mouse"};

int choice(CClientDE *client, const char *variable)
{
    HCONSOLEVAR v = client->GetConsoleVar(const_cast<char *>(variable));
    return v ? std::clamp(int(client->GetVarValueFloat(v)), 0, 2) : 0;
}

void changeChoice(CClientDE *client, const char *variable, int delta)
{
    run(client, std::string(variable) + " " + std::to_string((choice(client, variable) + delta + 3) % 3));
}

const char *deadZoneOf(int row) { return row == LeftDeadZone ? "GamepadDeadZoneLeft" : "GamepadDeadZoneRight"; }

int deadZone(CClientDE *client, int row)  // in percent
{
    HCONSOLEVAR v = client->GetConsoleVar(const_cast<char *>(deadZoneOf(row)));
    return v ? std::clamp(int(client->GetVarValueFloat(v) + 0.5f), 0, 50) : 0;
}

// The button bound to a command, "" if none.
std::string buttonFor(DeviceBinding *bindings, int command)
{
    for (DeviceBinding *b = bindings; b; b = b->pNext)
        for (GameAction *a = b->pActionHead; a; a = a->pNext)
            if (a->nActionCode == command) return b->strTriggerName;
    return "";
}

std::string rangebind(const std::string &button, const char *action)
{
    return "rangebind \"##gamepad\" \"" + button + "\" 0 0 \"" + action + "\"";
}

}  // namespace

void SetUpGamepad(CClientDE *client)
{
    if (!client) return;
    for (const Action &a : kActions) run(client, std::string("AddAction ") + a.name + " " + std::to_string(a.command));
    run(client, "GamepadSetUp");
}

void CGamepadMenu::HandleInput(int key)
{
    if (waiting || pause > 0) return;
    if (key == VK_DELETE && m_nSelection >= FirstAction && m_nSelection < Defaults) {
        bind("");
        PlayReturnSound();
    }
}

void CGamepadMenu::move(int by, bool wrap)
{
    if (waiting || pause > 0) return;
    const int to = m_nSelection + by;
    m_nSelection = wrap ? (to + RowCount) % RowCount : std::clamp(to, 0, RowCount - 1);
    keepSelectionShown();
    PlayDownSound();
}

void CGamepadMenu::change(int delta)
{
    if (waiting || pause > 0) return;
    if (m_nSelection == LookSpeed) {
        const int tenths = std::clamp(lookSpeed(m_pClientDE) + delta, 2, 40);
        run(m_pClientDE, "GamepadSensitivity " + std::to_string(tenths / 10) + "." + std::to_string(tenths % 10));
    } else if (m_nSelection == Invert) {
        // The game writes its own copy of this one back when it closes.
        auto &setting = m_pRiotMenu->GetSettings()->Control[RS_CTRL_JOYINVERTY];
        setting.nValue = !setting.nValue;
        run(m_pClientDE, setting.nValue ? "JoyInvertY 1" : "JoyInvertY 0");
    } else if (m_nSelection == WheelPointer) {
        changeChoice(m_pClientDE, "WheelPointer", delta);
    } else if (m_nSelection == LookStick) {
        changeChoice(m_pClientDE, "GamepadLook", delta);
    } else if (m_nSelection == LeftDeadZone || m_nSelection == RightDeadZone) {
        const int percent = std::clamp(deadZone(m_pClientDE, m_nSelection) + delta, 0, 50);
        run(m_pClientDE, std::string(deadZoneOf(m_nSelection)) + " " + std::to_string(percent));
    } else {
        return;
    }
    reload();
    if (delta > 0) PlayRightSound();
    else PlayLeftSound();
}

void CGamepadMenu::Return()
{
    if (waiting || pause > 0) return;
    if (m_nSelection == Back) {
        Esc();
        return;
    }
    if (m_nSelection == LookSpeed || m_nSelection == LeftDeadZone || m_nSelection == RightDeadZone) return;
    if (m_nSelection == LookStick || m_nSelection == Invert || m_nSelection == WheelPointer) {
        change(1);
        return;
    }
    if (m_nSelection == Defaults) {
        run(m_pClientDE, "GamepadDefaults");
        run(m_pClientDE, "GamepadSensitivity 1");
        run(m_pClientDE, "WheelPointer 0");
        run(m_pClientDE, "GamepadLook 0");
        for (int row : {LeftDeadZone, RightDeadZone}) run(m_pClientDE, std::string(deadZoneOf(row)) + " 0");
        m_pRiotMenu->GetSettings()->Control[RS_CTRL_JOYINVERTY].nValue = 0;
        run(m_pClientDE, "JoyInvertY 0");
    } else {
        waiting = m_pClientDE->StartDeviceTrack(DEVICETYPE_JOYSTICK, 8) == LT_OK;
    }
    reload();
    PlayReturnSound();
}

void CGamepadMenu::Esc()
{
    if (waiting) {  // never mind
        waiting = false;
        m_pClientDE->EndDeviceTrack();
        reload();
        PlayEscSound();
        return;
    }
    if (pause <= 0) CBaseMenu::Esc();
}

// Gives the selected action a button ("" for none), taking it from whatever
// action had it.
void CGamepadMenu::bind(const char *button)
{
    const Action &action = kActions[m_nSelection - FirstAction];
    DeviceBinding *bindings = m_pClientDE->GetDeviceBindings(DEVICETYPE_JOYSTICK);
    std::string old;
    while (!(old = buttonFor(bindings, action.command)).empty()) {
        run(m_pClientDE, rangebind(old, ""));
        if (bindings) m_pClientDE->FreeDeviceBindings(bindings);
        bindings = m_pClientDE->GetDeviceBindings(DEVICETYPE_JOYSTICK);
    }
    if (bindings) m_pClientDE->FreeDeviceBindings(bindings);
    if (*button) run(m_pClientDE, rangebind(button, action.name));
    reload();
}

void CGamepadMenu::reload()
{
    UnloadSurfaces();
    LoadSurfaces();
}

int CGamepadMenu::shownFrom(int top)
{
    int y = listTop(), last = top;
    for (int i = top; i < int(rows.size()); ++i) {
        y += rows[i].height;
        if (y > GetMenuAreaBottom()) break;
        last = i;
        y += kSpacing;
    }
    return last;
}

void CGamepadMenu::keepSelectionShown()
{
    m_nTopItem = std::min(m_nTopItem, m_nSelection);
    while (m_nTopItem < m_nSelection && shownFrom(m_nTopItem) < m_nSelection) ++m_nTopItem;
}

void CGamepadMenu::Draw(HSURFACE screen, int, int, int)
{
    if (!m_pClientDE || !m_pRiotMenu || !screen) return;
    if (pause > 0) pause -= m_pClientDE->GetFrameTime();

    auto draw = [&](HSURFACE s, int x, int y) {
        if (s) m_pClientDE->DrawSurfaceToSurfaceTransparent(screen, s, DNULL, x, y, DNULL);
    };
    draw(m_hMenuTitle, m_nMenuX, m_nMenuY);
    draw(hint, m_nMenuX + secondColumn(), m_nMenuY);
    int y = listTop();
    if (m_nTopItem > 0) draw(m_pRiotMenu->GetUpArrow(), m_nMenuX + 2, y - m_pRiotMenu->GetArrowHeight() - 3);
    const int last = shownFrom(m_nTopItem);
    for (int i = m_nTopItem; i <= last && i < int(rows.size()); ++i) {
        const int look = i == m_nSelection;
        draw(rows[i].name[look], m_nMenuX, y);
        draw(rows[i].value[look], m_nMenuX + secondColumn(), y);
        y += rows[i].height + kSpacing;
    }
    if (last < int(rows.size()) - 1) draw(m_pRiotMenu->GetDownArrow(), m_nMenuX + 2, y);

    if (waiting) {
        DeviceInput input[8];
        DDWORD n = 8;
        m_pClientDE->TrackDevice(input, &n);
        if (n > 0) {
            waiting = false;
            pause = 0.2f;
            m_pClientDE->EndDeviceTrack();
            bind(input[0].m_ControlName);
        }
    }
}

DBOOL CGamepadMenu::LoadSurfaces()
{
    if (!m_pClientDE || !m_pRiotMenu) return DFALSE;
    CBitmapFont *fonts[2] = {m_pRiotMenu->GetFont18n(), m_pRiotMenu->GetFont18s()};
    if (small()) fonts[0] = m_pRiotMenu->GetFont08n(), fonts[1] = m_pRiotMenu->GetFont08s();
    auto text = [&](HSURFACE (&out)[2], int id, const char *s) {
        for (int i = 0; i < 2; ++i)
            out[i] = s ? CTextHelper::CreateSurfaceFromString(m_pClientDE, fonts[i], const_cast<char *>(s))
                       : CTextHelper::CreateSurfaceFromString(m_pClientDE, fonts[i], id);
    };
    m_hMenuTitle = CTextHelper::CreateSurfaceFromString(m_pClientDE, fonts[0], "GAMEPAD");
    hint = CTextHelper::CreateSurfaceFromString(m_pClientDE, small() ? fonts[0] : m_pRiotMenu->GetFont12n(), "A changes, X clears");

    rows.assign(RowCount, Row());
    text(rows[LookSpeed].name, 0, "look speed");
    const int tenths = lookSpeed(m_pClientDE);
    text(rows[LookSpeed].value, 0, (std::to_string(tenths / 10) + "." + std::to_string(tenths % 10)).c_str());
    text(rows[LookStick].name, 0, "look stick");
    text(rows[LookStick].value, 0, kLookSticks[choice(m_pClientDE, "GamepadLook")]);
    text(rows[Invert].name, 0, "invert look");
    text(rows[Invert].value, m_pRiotMenu->GetSettings()->Control[RS_CTRL_JOYINVERTY].nValue ? IDS_YES : IDS_NO, nullptr);
    for (int row : {LeftDeadZone, RightDeadZone}) {
        text(rows[row].name, 0, row == LeftDeadZone ? "left dead zone" : "right dead zone");
        text(rows[row].value, 0, (std::to_string(deadZone(m_pClientDE, row)) + "%").c_str());
    }
    text(rows[WheelPointer].name, 0, "wheel pointer");
    text(rows[WheelPointer].value, 0, kWheelPointers[choice(m_pClientDE, "WheelPointer")]);
    DeviceBinding *bindings = m_pClientDE->GetDeviceBindings(DEVICETYPE_JOYSTICK);
    for (int i = 0; i < kActionCount; ++i) {
        Row &row = rows[FirstAction + i];
        text(row.name, kActions[i].labelID, kActions[i].label);
        const std::string button = buttonFor(bindings, kActions[i].command);
        if (waiting && FirstAction + i == m_nSelection) text(row.value, 0, "press a button");
        else if (button.empty()) text(row.value, IDS_CONTROL_UNASSIGNED, nullptr);
        else text(row.value, 0, button.c_str());
    }
    if (bindings) m_pClientDE->FreeDeviceBindings(bindings);
    text(rows[Defaults].name, 0, "restore defaults");
    text(rows[Back].name, IDS_BACK, nullptr);

    for (Row &row : rows) {
        if (!row.name[0] || !row.name[1]) {
            UnloadSurfaces();
            return DFALSE;
        }
        DDWORD width = 0, height = 0;
        m_pClientDE->GetSurfaceDims(row.name[0], &width, &height);
        row.height = int(height);
    }
    return CBaseMenu::LoadSurfaces();
}

void CGamepadMenu::PostCalculateMenuDims()
{
    // The list is longer than most screens: it starts at the top and scrolls.
    m_nMenuTitleSpacing = 12;
    m_nMenuY = GetMenuAreaTop();
    m_nMenuX = GetMenuAreaLeft() + (int(m_szMenuArea.cx) - secondColumn() * 2) / 2;
    keepSelectionShown();
}

void CGamepadMenu::UnloadSurfaces()
{
    if (!m_pClientDE) return;
    for (Row &row : rows)
        for (HSURFACE s : {row.name[0], row.name[1], row.value[0], row.value[1]})
            if (s) m_pClientDE->DeleteSurface(s);
    rows.clear();
    if (m_hMenuTitle) m_pClientDE->DeleteSurface(m_hMenuTitle);
    m_hMenuTitle = DNULL;
    if (hint) m_pClientDE->DeleteSurface(hint);
    hint = DNULL;
    CBaseMenu::UnloadSurfaces();
}
