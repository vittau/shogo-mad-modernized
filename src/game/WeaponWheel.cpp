#include "shogo_weapon_wheel.h"
#include "RiotClientShell.h"
#include "ClientRes.h"
#include "TextHelper.h"
#include "WeaponStringDefs.h"
#include "MeleeIcons.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

const float kSpeed = 0.1f;       // the game's, while the wheel is open
const float kQuickPress = 0.25f;  // seconds
const float kPi = 3.14159265f;

// Clockwise from the top, as the number keys have them, always in the same
// place whether or not the player has them; the blade comes last. The Squeaky
// Toy, of use in one mission only, is left out.
const int kCommands[] = {COMMAND_ID_WEAPON_1, COMMAND_ID_WEAPON_2, COMMAND_ID_WEAPON_3, COMMAND_ID_WEAPON_4, COMMAND_ID_WEAPON_5,
                         COMMAND_ID_WEAPON_6, COMMAND_ID_WEAPON_7, COMMAND_ID_WEAPON_8, COMMAND_ID_WEAPON_10};

void run(CClientDE *client, const char *command) { client->RunConsoleString(const_cast<char *>(command)); }

struct Color {
    float r, g, b, a;
};

// Part of a ring, its angles clockwise from the top, blending from one colour
// at the inner edge to another at the outer (the engine's RingPart).
void drawRing(CClientDE *client, float cx, float cy, float inner, float outer, float from, float to, float gap, Color inside, Color outside)
{
    char command[320];
    snprintf(command, sizeof command, "DrawRing %.3f %.3f %.3f %.3f %.5f %.5f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f", cx, cy, inner,
             outer, from, to, gap, inside.r, inside.g, inside.b, inside.a, outside.r, outside.g, outside.b, outside.a);
    run(client, command);
}

HSURFACE makeMeleeIcon(CClientDE *client, int weapon)
{
    for (const MeleeIcon &icon : kMeleeIcons) {
        if (icon.weapon != weapon) continue;
        HSURFACE s = client->CreateSurface(kMeleeIconWidth, kMeleeIconHeight);
        for (int i = 0; s && i < kMeleeIconWidth * kMeleeIconHeight; ++i) {
            const unsigned p = icon.pixels[i];
            client->SetPixel(s, i % kMeleeIconWidth, i / kMeleeIconWidth, SETRGB((p >> 16) & 255, (p >> 8) & 255, p & 255));
        }
        return s;
    }
    return nullptr;
}

}  // namespace

void CWeaponWheel::Open(CRiotClientShell *shell)
{
    if (m_shell || shell->IsPlayerDead() || shell->IsSpectatorMode() || shell->IsVehicleMode() || shell->IsMultiplayerGame() ||
        shell->GetPlayerMode() == PM_MODE_KID)
        return;
    m_shell = shell;
    m_x = m_y = m_time = 0;
    m_drawn = false;
    makeSlots();
    run(shell->GetClientDE(), ("WeaponWheelSpeed " + std::to_string(kSpeed)).c_str());
}

void CWeaponWheel::Close(bool choose)
{
    if (!m_shell) return;
    CRiotClientShell *shell = m_shell;
    const int slot = pointed();
    const Slot chosen = slot >= 0 ? m_slots[slot] : Slot();
    clearSlots();
    m_shell = nullptr;
    run(shell->GetClientDE(), "WeaponWheelSpeed 0");
    if (!choose) return;
    CWeaponModel *model = shell->GetWeaponModel();
    if (slot < 0 && m_time < kQuickPress) model->ChangeToPrevWeapon();
    // The weapon in hand chosen again would zoom.
    else if (chosen.weapon >= 0 && chosen.weapon != model->GetId()) model->ChangeWeapon((DBYTE)chosen.command);
}

void CWeaponWheel::Point(float dx, float dy)
{
    if (!m_drawn) return;  // still looking around as it opened
    m_x += dx * 4;
    m_y += dy * 4;
    const float length = std::hypot(m_x, m_y);
    if (length > 1) m_x /= length, m_y /= length;
}

int CWeaponWheel::pointed() const
{
    if (std::hypot(m_x, m_y) < 0.5f) return -1;
    const float turn = std::atan2(m_x, -m_y) / (2 * kPi);  // clockwise from the top
    const int slot = int(std::floor(turn * float(m_count) + 0.5f));
    return (slot + m_count) % m_count;
}

void CWeaponWheel::makeSlots()
{
    clearSlots();
    CClientDE *client = m_shell->GetClientDE();
    m_playerMode = m_shell->GetPlayerMode();
    DDWORD width = 0, height = 0;
    client->GetSurfaceDims(client->GetScreenSurface(), &width, &height);
    const int size = std::max(int(height) / 38, 8);
    HSTRING fontName = client->FormatString(IDS_INGAMEFONT);
    HDEFONT font = client->CreateFont(client->GetStringData(fontName), size / 2, size, DFALSE, DFALSE, DTRUE);
    client->FreeString(fontName);
    const HDECOLOR white = client->SetupColor1(1, 1, 1, DFALSE);
    auto text = [&](const std::string &s) { return CTextHelper::CreateSurfaceFromString(client, font, const_cast<char *>(s.c_str()), white); };
    for (int command : kCommands) {
        const int weapon = GetWeaponId(command, (DDWORD)m_playerMode);
        if (weapon == GUN_SQUEAKYTOY_ID) continue;
        Slot &slot = m_slots[m_count++];
        slot.command = command;
        if (weapon < 0 || !m_shell->GetInventory()->CanDrawGun((DBYTE)(weapon))) continue;
        slot.weapon = weapon;
        slot.icon = makeMeleeIcon(client, weapon);
        // Two lines, broken at the space nearest the middle.
        const std::string name = GetWeaponString(RiotWeaponId(weapon));
        size_t at = std::string::npos;
        for (size_t s = name.find(' '); s != std::string::npos; s = name.find(' ', s + 1))
            if (at == std::string::npos || std::abs(int(2 * s) - int(name.size())) < std::abs(int(2 * at) - int(name.size()))) at = s;
        slot.name[0] = text(name.substr(0, at));
        if (at != std::string::npos) slot.name[1] = text(name.substr(at + 1));
        if (UsesAmmo(RiotWeaponId(weapon))) slot.ammo = text(std::to_string(m_shell->GetPlayerStats()->GetAmmoCount((DBYTE)(weapon))));
    }
    client->DeleteFont(font);
}

void CWeaponWheel::clearSlots()
{
    for (Slot &slot : m_slots) {
        for (HSURFACE s : {slot.name[0], slot.name[1], slot.ammo, slot.icon})
            if (s) m_shell->GetClientDE()->DeleteSurface(s);
        slot = Slot();
    }
    m_count = 0;
}

void CWeaponWheel::Draw()
{
    CClientDE *client = m_shell->GetClientDE();
    if (m_drawn) m_time += client->GetFrameTime() / kSpeed;  // the frame it opened in ran at full speed
    m_drawn = true;
    if (m_playerMode != m_shell->GetPlayerMode()) makeSlots();

    HSURFACE screen = client->GetScreenSurface();
    DDWORD width = 0, height = 0;
    client->GetSurfaceDims(screen, &width, &height);
    run(client, "BlurScreen 0.6");

    const float cx = float(width) / 2, cy = float(height) / 2, outer = float(std::min(width, height)) * 0.46f, inner = outer * 0.36f;
    const float slice = 2 * kPi / float(m_count), gap = outer * 0.022f, rim = outer * 0.016f;
    const HDECOLOR key = client->SetupColor1(0, 0, 0, DFALSE), iconKey = client->SetupColor1(1, 0, 0, DFALSE);
    const HDECOLOR orange = client->SetupColor1(0.98f, 0.317647f, 0, DFALSE), white = client->SetupColor1(1, 1, 1, DFALSE);
    const HDECOLOR grey = client->SetupColor1(0.4f, 0.4f, 0.45f, DFALSE), shade = client->SetupColor1(0.01f, 0.01f, 0.03f, DFALSE);
    const int point = pointed();
    for (int i = 0; i < m_count; ++i) {
        const Slot &slot = m_slots[i];
        const float middle = slice * float(i), from = middle - slice / 2, to = middle + slice / 2;
        const bool have = slot.weapon >= 0, pointed = have && i == point;
        // Lit from the middle of the wheel.
        const Color lit = pointed ? Color{0.36f, 0.5f, 1, 0.92f} : have ? Color{0.17f, 0.25f, 0.56f, 0.86f} : Color{0.07f, 0.09f, 0.18f, 0.6f};
        const Color dark = pointed ? Color{0.07f, 0.13f, 0.5f, 0.92f} : have ? Color{0.015f, 0.025f, 0.11f, 0.86f} : Color{0.01f, 0.01f, 0.04f, 0.6f};
        drawRing(client, cx, cy, inner, outer, from, to, gap, lit, dark);
        if (!have) continue;
        const Color edge = pointed ? Color{1, 0.38f, 0.05f, 1} : Color{0.25f, 0.38f, 0.9f, 1};
        drawRing(client, cx, cy, outer - rim, outer, from, to, gap, edge, edge);

        // The picture, the name, the ammunition, one under the other.
        const bool usable = !slot.ammo || m_shell->GetPlayerStats()->GetAmmoCount((DBYTE)(slot.weapon)) > 0;
        const HDECOLOR color = !usable ? grey : pointed || slot.weapon == m_shell->GetWeaponModel()->GetId() ? white : orange;
        struct Line { HSURFACE s; int w, h; } lines[4];
        int count = 0, total = 0;
        auto add = [&](HSURFACE s, float scale) {
            if (!s) return;
            DDWORD w = 0, h = 0;
            client->GetSurfaceDims(s, &w, &h);
            lines[count++] = {s, int(float(w) * scale), int(float(h) * scale)};
            total += lines[count - 1].h;
        };
        HSURFACE icon = slot.icon ? slot.icon : m_shell->GetInventory()->GetGunIcon((DBYTE)(slot.weapon));
        add(icon, float(height) / 400);
        add(slot.name[0], 1);
        add(slot.name[1], 1);
        add(slot.ammo, 1);
        const float radius = (inner + outer) / 2 * 1.04f;
        const int x = int(cx + std::sin(middle) * radius);
        int y = int(cy - std::cos(middle) * radius) - total / 2;
        for (int n = 0; n < count; ++n) {
            const Line &l = lines[n];
            DRect to{x - l.w / 2, y, x - l.w / 2 + l.w, y + l.h};
            if (l.s == icon) client->ScaleSurfaceToSurfaceTransparent(screen, l.s, &to, DNULL, iconKey);
            else {
                client->DrawSurfaceSolidColor(screen, l.s, DNULL, to.left + 1, to.top + 1, key, shade);
                client->DrawSurfaceSolidColor(screen, l.s, DNULL, to.left, to.top, key, l.s == slot.ammo && usable ? white : color);
            }
            y += l.h;
        }
    }
}
