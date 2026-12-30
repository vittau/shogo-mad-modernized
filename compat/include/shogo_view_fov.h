#pragma once

#include <algorithm>
#include <cmath>

// The player's own field of view: the console variable "FieldOfView", degrees
// across the screen. The game goes on working with its 90 degrees (zooming,
// cutscenes, menus, saved games) and marks its camera while it shows what the
// player sees; only then does the engine draw the level wider. The weapon
// keeps the game's lens, and so its size.
namespace shogo {
// Private client flag on the game's camera.
constexpr unsigned kPlayerView = 1u << 18;

constexpr int kFovMin = 90;
constexpr int kFovMax = 120;
constexpr int kFovStep = 5;
constexpr int kFovStops = (kFovMax - kFovMin) / kFovStep + 1;

inline int fieldOfView(float value)
{
    if (!(value >= kFovMin && value <= kFovMax)) return kFovMin;
    return kFovMin + int((value - kFovMin) / kFovStep + 0.5f) * kFovStep;
}

// The game's angle (radians) as the player wants it. Zooming in goes back to
// the game's own angle little by little, so a scope brings things just as
// close. Vehicle mode, wider to begin with, stops at 130 degrees.
inline float widenView(float fov, int degrees)
{
    constexpr float degree = 3.14159265f / 180.0f;
    constexpr float zoomed = 10 * degree, normal = 90 * degree, widest = 130 * degree;
    if (degrees <= kFovMin || fov <= zoomed) return fov;
    const float share = std::min((fov - zoomed) / (normal - zoomed), 1.0f);
    const float scale = 1 + (std::tan(degrees * 0.5f * degree) - 1) * share;
    return std::max(fov, std::min(2 * std::atan(scale * std::tan(fov * 0.5f)), widest));
}
}
