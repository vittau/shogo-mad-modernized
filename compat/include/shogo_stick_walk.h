// Walking with a gamepad's stick: which way it points and how far, from 0 to 1
// of the running speed. The engine sets both each frame (GameHost::gamepad), and
// also holds the movement commands nearest to them, which animations and the
// server go by. Zero when keys move the player.
#pragma once
#include <algorithm>
#include <cmath>

namespace shogo {
constexpr const char *kStickForward = "StickForward", *kStickRight = "StickRight";

struct StickWalk {
    float forward = 0, right = 0;  // the direction, of length 1
    float speed = 0;
};

template <class Client>
StickWalk stickWalk(Client *client)
{
    auto number = [&](const char *name) {
        auto *v = client->GetConsoleVar(const_cast<char *>(name));
        return v ? float(client->GetVarValueFloat(v)) : 0.0f;
    };
    StickWalk s;
    const float forward = number(kStickForward), right = number(kStickRight);
    const float length = std::hypot(forward, right);
    if (!(length > 0)) return s;
    s.forward = forward / length;
    s.right = right / length;
    s.speed = std::min(length, 1.0f);
    return s;
}
}
