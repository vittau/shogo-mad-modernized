#include "engine/game_host.h"

#include "engine/interfaces.h"
#include "engine/effects.h"
#include "engine/sound.h"
#include "engine/server.h"
#include "engine/model.h"
#include "engine/messages.h"
#include "engine/stub_support.h"

#include "shogo_stick_walk.h"

#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <cstring>

namespace shogo {

namespace {
void *load(const char *path, std::string *err)
{
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h && err) *err = std::string("dlopen ") + path + " failed: " + dlerror();
    return h;
}

template <class T> T sym(void *lib, const char *name, std::string *err)
{
    void *p = dlsym(lib, name);
    if (!p && err) *err = std::string("missing export ") + name;
    return reinterpret_cast<T>(p);
}

std::unique_ptr<PEResources> loadDll(const ResourceFS &fs, const char *name)
{
    auto image = fs.read(name);
    if (!image) {
        fprintf(stderr, "%s not found in the resource archives\n", name);
        return nullptr;
    }
    std::string why;
    auto res = PEResources::parse(std::move(*image), &why);
    if (!res) fprintf(stderr, "%s: %s\n", name, why.c_str());
    return res;
}
}  // namespace

bool GameHost::mountGameData(std::string *err)
{
    if (!resources.addArchive("SHOGO.REZ", err)) return false;
    resources.addArchive("ShogoP.rez");  // optional patch archive
    if (!resources.addArchive("SOUND.REZ")) fprintf(stderr, "SOUND.REZ not found: no sound effects\n");
    mixer().setResources(&resources);
    clientStrings = std::make_unique<EngineStrings>(loadDll(resources, "CRES.DLL"), "client");
    serverStrings = std::make_unique<EngineStrings>(loadDll(resources, "SRES.DLL"), "server");
    return true;
}

bool GameHost::loadServer(const char *path, std::string *err)
{
    serverModule = load(path, err);
    if (!serverModule) return false;
    serverDE = shogo_create_stub_server();
    installServerStrings(serverDE, serverStrings.get());
    installInterfaces(serverDE);
    installModelAPI(serverDE);
    installSoundAPI(serverDE, [] { return Server::instance ? Server::instance->client.object : nullptr; });
    using SetupFn = ClassDef **(*)(int *, ServerDE *, int *);
    auto setup = sym<SetupFn>(serverModule, "ObjectDLLSetup", err);
    auto getFns = sym<void (*)(CreateServerShellFn *, DeleteServerShellFn *)>(serverModule, "GetServerShellFunctions", err);
    if (!setup || !getFns) return false;
    int nDefs = 0, version = 0;
    ClassDef **defs = setup(&nDefs, serverDE, &version);
    session.server.fs = &resources;
    setModelFS(&resources);
    session.server.vars = &session.vars;
    session.server.strings = serverStrings.get();
    session.server.install(serverDE, defs, nDefs);
    CreateServerShellFn create = nullptr;
    DeleteServerShellFn destroy = nullptr;
    getFns(&create, &destroy);
    serverShell = create(serverDE);
    session.server.shell = serverShell;
    return serverShell != nullptr;
}

bool GameHost::startClient(const char *path, int width, int height, std::string *err)
{
    void *lib = load(path, err);
    if (!lib) return false;
    clientDE = shogo_create_stub_client();
    client.resources = &resources;
    client.strings = clientStrings.get();
    installClientAPI(clientDE, &client, width, height);
    session.installClient(clientDE, &client);
    installInterfaces(clientDE);
    installModelAPI(clientDE);
    installSoundAPI(clientDE);
    installEffectsAPI(clientDE);
    installMessageAPI(clientDE, clientStrings.get(), serverDE, serverStrings.get());
    if (!session.readConfigFile("autoexec.cfg")) fprintf(stderr, "[input] autoexec.cfg not found: no key bindings\n");
    else printf("[input] autoexec.cfg: %zu bindings\n", session.input.bindingCount());
    session.runCommandLine(commandLine);
    // Previous builds saved Triple 280 as 5 and Triple 170 as 6.
    if (const auto *mode = session.vars.find("DisplayMode"); mode && (mode->number == 5 || mode->number == 6))
        session.vars.set("DisplayMode", "4");
    if (onConfigured) onConfigured();

    auto setInstance = sym<void (*)(void *)>(lib, "SetInstanceHandle", err);
    auto getFns = sym<void (*)(CreateClientShellFn *, DeleteClientShellFn *)>(lib, "GetClientShellFunctions", err);
    if (!setInstance || !getFns) return false;
    setInstance(nullptr);
    CreateClientShellFn create = nullptr;
    DeleteClientShellFn destroy = nullptr;
    getFns(&create, &destroy);
    clientShell = create(clientDE);
    session.shell = clientShell;
    if (!clientShell) {
        if (err) *err = "CreateClientShell returned null";
        return false;
    }

    RMode mode = {};
    clientDE->GetRenderMode(&mode);
    DGUID guid = {};
    DRESULT r = clientShell->OnEngineInitialized(clientShell, &mode, &guid);
    if (r != LT_OK || client.quitRequested) {
        if (err) *err = client.quitMessage.empty() ? "OnEngineInitialized failed" : client.quitMessage;
        return false;
    }
    return true;
}

void GameHost::frame(double dt)
{
    if (session.wheelOpen()) dt *= session.wheelSpeed;
    client.frameTime = dt;
    client.time += dt;
    session.update(dt);
    clientShell->PreUpdate(clientShell);
    clientShell->Update(clientShell);
    clientShell->PostUpdate(clientShell);
    const auto *enabled = session.vars.find("MusicEnable");
    const auto *disabled = session.vars.find("DisableMusic");
    mixer().setMusicEnabled((!enabled || enabled->number != 0) && (!disabled || disabled->number == 0));
}

void GameHost::stopClient()
{
    if (!clientShell || clientStopped) return;
    clientStopped = true;
    if (clientShell->OnEngineTerm) clientShell->OnEngineTerm(clientShell);
}

// F12: appends where the player and camera are to positions.txt in the game
// folder, so a screenshot's place in the level can be found again (the probe's
// --teleport and --mouse arguments that get back there are on the line too).
static void logPosition(GameSession &g)
{
    Server *s = Server::instance;
    const DVector &c = g.lastCameraPos, &f = g.lastCameraForward;
    const float yaw = std::atan2(f.x, f.z) * 180.0f / 3.14159265f;  // 0 = +z
    const float pitch = std::asin(std::clamp(f.y, -1.0f, 1.0f)) * 180.0f / 3.14159265f;
    DVector p = c;
    if (s && s->client.object) p = s->client.object->pos;
    char when[32] = "";
    time_t now = time(nullptr);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
    std::string world = s ? s->worldName : "?";
    if (world.size() > 4 && strcasecmp(world.c_str() + world.size() - 4, ".dat") == 0) world.resize(world.size() - 4);
    char line[512];
    snprintf(line, sizeof line,
             "%s %s player (%.1f, %.1f, %.1f) camera (%.1f, %.1f, %.1f) yaw %.1f pitch %.1f"
             "  probe: +runworld %s --teleport %.0f,%.0f,%.0f@N --mouse %.0f,%.0f@N-N\n",
             when, world.c_str(), p.x, p.y, p.z, c.x, c.y, c.z, yaw, pitch, world.c_str(), p.x, p.y, p.z, yaw * 690.0f / 180.0f, pitch * 690.0f / 180.0f);
    if (FILE *out = fopen("positions.txt", "a")) {
        fputs(line, out);
        fclose(out);
    }
    fputs(line, stderr);
}

void GameHost::keyDown(int vk, int rep)
{
    if (vk == 0x7B) {  // VK_F12: the game binds nothing to it
        if (rep <= 1) logPosition(session);
        return;
    }
    if (rep <= 1) session.input.keyDown(scanCodeFromVK(vk));
    if (getenv("SHOGO_TRACE_INPUT"))
        printf("[input] key vk 0x%02X -> scan %d, forward=%d enabled=%d\n", vk, scanCodeFromVK(vk), session.input.isCommandOn(0),
               session.input.enabled);
    clientShell->OnKeyDown(clientShell, vk, rep);
}
void GameHost::keyUp(int vk)
{
    if (vk == 0x7B) return;  // F12 (logPosition)
    session.input.keyUp(scanCodeFromVK(vk));
    clientShell->OnKeyUp(clientShell, vk);
}

void GameHost::mouseMotion(float dx, float dy) { session.input.mouseMotion(dx, dy); }
void GameHost::mouseButton(int button, bool down) { session.input.mouseButton(button, down); }
void GameHost::mouseWheel(float notches) { session.input.mouseWheel(notches); }
void GameHost::gamepad(const PadState &now, double dt)
{
    Input &input = session.input;
    auto number = [&](const char *name, float otherwise) {
        const auto *v = session.vars.find(name);
        return v ? v->number : otherwise;
    };
    const float sensitivity = number("GamepadSensitivity", 1);
    const PadMode mode = input.tracking() ? PadMode::Bind : wantsMouseCapture() ? PadMode::Play : PadMode::Menus;
    PadState pad = now;
    float wheelX = 0, wheelY = 0;
    const int pointer = int(number("WheelPointer", 0));
    const bool pointing = m_wheelStick.update(pad, pointer == 1, session.wheelOpen() && pointer != 2, dt, &wheelX, &wheelY);
    // Looking with the stick can be one way only, the other being the
    // gyroscope's. The weapon wheel still has all of it.
    const int look = int(number("GamepadLook", 0));
    if (look == 1) pad.rightY = 0;
    if (look == 2) pad.rightX = 0;
    auto dead = [&](const char *name) { return std::clamp(number(name, 0), 0.0f, 80.0f) / 100; };
    const Gamepad::Output out = m_pad.update(pad, mode, dt, sensitivity > 0 ? sensitivity : 1, dead("GamepadDeadZoneLeft"),
                                             dead("GamepadDeadZoneRight"));
    // Only the menus see these keys: they aren't held for commands bound to
    // them, nor taken for the key a menu is waiting for.
    for (const auto &[vk, down] : out.keys) {
        if (down) clientShell->OnKeyDown(clientShell, vk, down);
        else clientShell->OnKeyUp(clientShell, vk);
    }
    for (int button : out.pressed) {
        if (input.trackingPad()) input.padPressed(button);
        else if (input.tracking()) clientShell->OnKeyDown(clientShell, 0x1B, 1);  // a menu waiting for a key: never mind
    }
    input.padHeld(out.buttons, out.commands, dt);
    // Keys that move, or walk, have it their way: a stick a little off its
    // centre doesn't slow them to a walk.
    bool keys = false;
    for (const char *name : {"Forward", "Backward", "StrafeLeft", "StrafeRight", "Speed"}) keys |= input.isBoundOn(input.actionId(name));
    if (keys) input.padHeld(out.buttons, {}, 0);
    auto tell = [&](const char *name, float value) {
        ConsoleVars::Var *v = session.vars.find(name);
        if (!v) v = session.vars.set(name, "0");
        v->number = value;
        v->saved = false;
    };
    tell(kStickForward, keys ? 0 : out.forward);
    tell(kStickRight, keys ? 0 : out.right);
    const int wheel = input.actionId("WeaponWheel");
    if (session.wheelOpen() && input.isCommandOn(wheel)) {
        // Only what the player chose to point with does. A stick goes far
        // enough to count at once, however little a mouse moves in a frame;
        // the mouse, if it's the pad's gyroscope, is never quite still.
        if (pointing) input.look(wheelX * 20, wheelY * 20);
        if (pointer != 2 && !out.buttons.empty()) input.dropMouseMotion();
        return;
    }
    // The game turns the mouse's and the stick's way of looking over together.
    const bool invert = number("JoyInvertY", 0) != 0, mouseInvert = number("MouseInvertY", 0) != 0;
    input.look(out.yaw, invert == mouseInvert ? out.pitch : -out.pitch);
}
bool GameHost::wantsMouseCapture() const { return session.server.worldRunning && session.input.enabled; }

}  // namespace shogo
