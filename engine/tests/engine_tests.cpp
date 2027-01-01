// Unit tests for engine pieces that don't need a window: string formatting,
// HSTRING reference counting, and (when SHOGO_DATA points at the game folder)
// the REZ and PE resource readers.
#include "engine/rez_file.h"
#include "engine/strings.h"
#include "engine/surfaces.h"
#include "engine/fonts.h"
#include "engine/game_import.h"
#include "engine/image_read.h"
#include "engine/image_write.h"
#include "engine/inno_setup.h"
#include "engine/digest.h"
#include "engine/dtx.h"
#include "engine/render_world.h"
#include "engine/triple_display.h"
#include "shogo_enemy_ai.h"
#include "engine/world_dat.h"
#include "engine/api_common.h"
#include "engine/math3d.h"
#include "engine/messages.h"
#include "engine/collision.h"
#include "engine/movement.h"
#include "engine/model.h"
#include "engine/effects.h"
#include "engine/sound.h"
#include "engine/smacker.h"
#include "engine/music.h"
#include "engine/dls.h"
#include "engine/objects.h"
#include "engine/server.h"
#include "engine/input.h"
#include "engine/gamepad.h"
#include "engine/stub_support.h"
#include "engine/savegame.h"
#include "shogo_win32.h"

#include <algorithm>
#include <unistd.h>
#include <fstream>
#include <filesystem>
#include <cmath>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static int g_failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

static std::string fmt(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    std::string s = shogo::formatMessage(f, ap);
    va_end(ap);
    return s;
}

static void testFormatMessage()
{
    CHECK(fmt("restart %1!s!", "Ambush") == "restart Ambush");
    CHECK(fmt("%1 killed %2", "Sanjuro", "Kura") == "Sanjuro killed Kura");  // default !s!
    CHECK(fmt("%2!s! has %1!d! frags", 12, "Kura") == "Kura has 12 frags");  // args read in index order
    CHECK(fmt("%1!5.1f!%%", 99.25) == " 99.2%" || fmt("%1!5.1f!%%", 99.25) == " 99.3%");
    CHECK(fmt("a%nb%tc") == "a\r\nb\tc");
    CHECK(fmt("stop%0 here") == "stop");
    CHECK(fmt("100%% done%.") == "100% done.");
    CHECK(fmt("%1!d!/%1!d!", 3) == "3/3");  // same insert used twice
    CHECK(fmt("plain text") == "plain text");
}

static void testRefCounting()
{
    shogo::EngineStrings strings(nullptr, "test");
    HSTRING a = strings.create("Hello");
    CHECK(strcmp(strings.data(a), "Hello") == 0);
    HSTRING b = strings.copy(a);
    CHECK(a == b);
    CHECK(strings.liveCount() == 1);
    strings.free(a);
    CHECK(strings.liveCount() == 1);  // still referenced by b
    CHECK(strcmp(strings.data(b), "Hello") == 0);
    HSTRING c = strings.create("HELLO");
    CHECK(!strings.equal(b, c, false));
    CHECK(strings.equal(b, c, true));
    strings.free(b);
    strings.free(c);
    CHECK(strings.liveCount() == 0);
    CHECK(strings.data(nullptr) == nullptr);
}

// Every level parses, and its polygons lie on their planes (a strong check on the format reading).
static void testWorlds(const shogo::ResourceFS &fs)
{
    auto worlds = fs.list("WORLDS", ".DAT");
    CHECK(worlds.size() == 61);
    size_t polys = 0, offPlane = 0, starts = 0, startsInside = 0, farOutside = 0;
    size_t models = 0, modelsLit = 0, lightmaps = 0, lmVerts = 0, lmVertsInside = 0;
    for (const auto &name : worlds) {
        std::string err;
        auto w = shogo::WorldData::parse(*fs.read(name), &err);
        CHECK(w != nullptr);
        if (!w) {
            fprintf(stderr, "  %s: %s\n", name.c_str(), err.c_str());
            continue;
        }
        CHECK(!w->objects.empty() && !w->models.empty());
        // Where models share a name, each has an object of its own.
        std::map<const shogo::WorldBsp *, bool> shared;
        for (const auto &m : w->models)
            if (!m.name.empty() && w->model(m.name) != &m) shared[&m] = shared[w->model(m.name)] = false;
        for (const auto &o : w->objects)
            if (auto it = shared.find(w->modelOf(o)); it != shared.end()) it->second = true;
        for (const auto &[m, owned] : shared) {
            if (!owned) fprintf(stderr, "  %s: a model %s without an object\n", name.c_str(), m->name.c_str());
            CHECK(owned);
        }
        // The BSP: a player start is in open space, far away is not.
        for (const auto &o : w->objects) {
            if (o.className != "GameStartPoint") continue;
            const auto *pos = o.find("Pos");
            if (!pos) continue;
            ++starts;
            const auto &bsp = w->models[0];
            if (bsp.pointInside({pos->vec[0], pos->vec[1] + 16, pos->vec[2]})) ++startsInside;
            else fprintf(stderr, "  %s: start point not inside\n", name.c_str());
            // Far below the level is outside, except in three multiplayer maps whose
            // trees leave the space around the hull open (MCA_Avernus, MCA_MadSkills,
            // OF_Midnight: they were built leaky; the floor under the start is still solid).
            shogo::Vec3 c{(bsp.boxMin.x + bsp.boxMax.x) / 2, bsp.boxMin.y - 1000, (bsp.boxMin.z + bsp.boxMax.z) / 2};
            if (!bsp.pointInside(c)) ++farOutside;
            else if (name.find("MULTI") == std::string::npos) fprintf(stderr, "  %s: point below the level inside\n", name.c_str());
            break;
        }
        // Lightmaps: every block's lighting data decodes, and a lightmap's
        // samples (20 units apart from its origin) cover its polygon.
        for (const auto &m : w->models) {
            ++models;
            modelsLit += m.hasLightmaps;
            for (const auto &p : m.polys) {
                if (p.lightmap.empty()) continue;
                ++lightmaps;
                const auto &s = m.surfaces[p.surface];
                for (const auto &v : p.verts) {
                    shogo::Vec3 r = m.points[v.point] - p.lmOrigin;
                    float lu = (r.x * s.lmP.x + r.y * s.lmP.y + r.z * s.lmP.z) / shogo::kLightmapSpacing;
                    float lv = (r.x * s.lmQ.x + r.y * s.lmQ.y + r.z * s.lmQ.z) / shogo::kLightmapSpacing;
                    ++lmVerts;
                    lmVertsInside += lu >= -0.01f && lv >= -0.01f && lu <= p.lmW - 1 + 0.01f && lv <= p.lmH - 1 + 0.01f;
                }
            }
        }
        for (const auto &m : w->models)
            for (const auto &p : m.polys) {
                const auto &pl = m.planes[m.surfaces[p.surface].plane];
                ++polys;
                for (const auto &v : p.verts) {
                    const auto &q = m.points[v.point];
                    if (std::fabs(pl.normal.x * q.x + pl.normal.y * q.y + pl.normal.z * q.z - pl.dist) > 1.0f) {
                        ++offPlane;
                        break;
                    }
                }
            }
    }
    CHECK(polys > 300000 && offPlane * 200 < polys);  // < 0.5%: the source geometry has a few warped polygons
    printf("  %zu worlds, %zu polygons, %zu off-plane\n", worlds.size(), polys, offPlane);
    CHECK(starts > 30 && startsInside == starts && farOutside + 3 == starts);
    printf("  lightmaps: %zu of %zu blocks decode, %zu lightmaps, %zu of %zu vertices inside theirs\n", modelsLit, models,
           lightmaps, lmVertsInside, lmVerts);
    CHECK(modelsLit == models && lightmaps > 50000 && lmVertsInside * 100 > lmVerts * 99);
    printf("  BSP: %zu of %zu start points inside, far points outside in %zu\n", startsInside, starts, farOutside);

    // Light at a point on a polygon: a lightmap's origin reads its first sample;
    // a vertex-lit polygon at a corner reads close to that corner's light.
    {
        auto q = shogo::WorldData::parse(*fs.read("WORLDS/02_QUARTERS.DAT"), nullptr);
        CHECK(q != nullptr);
        if (q) {
            const auto &m = q->models[0];
            bool lmChecked = false, vertexChecked = false;
            for (size_t i = 0; i < m.polys.size() && !(lmChecked && vertexChecked); ++i) {
                const auto &p = m.polys[i];
                const auto &s = m.surfaces[p.surface];
                if (s.flags & 0x20) continue;
                if (!lmChecked && !p.lightmap.empty()) {
                    uint16_t c = p.lightmap[0];
                    shogo::Vec3 l = m.lightAt(i, p.lmOrigin);
                    CHECK(std::fabs(l.x - ((c >> 11) & 31) / 31.0f) < 0.01f && std::fabs(l.y - ((c >> 5) & 63) / 63.0f) < 0.01f &&
                          std::fabs(l.z - (c & 31) / 31.0f) < 0.01f);
                    lmChecked = true;
                } else if (!vertexChecked && p.lightmap.empty() && !(s.flags & 0x80)) {
                    const auto &v = p.verts[0];
                    shogo::Vec3 l = m.lightAt(i, m.points[v.point]);
                    // The other corners pull a little: within 0.25 of the corner's own light.
                    CHECK(std::fabs(l.x - v.r / 255.0f) < 0.25f && std::fabs(l.y - v.g / 255.0f) < 0.25f &&
                          std::fabs(l.z - v.b / 255.0f) < 0.25f);
                    vertexChecked = true;
                }
            }
            CHECK(lmChecked && vertexChecked);
        }
    }

    // Polygon handles: collision triangles name their polygon, and the polygon's
    // texture carries a surface type (DTX header word at offset 20).
    {
        auto q = shogo::WorldData::parse(*fs.read("WORLDS/02_QUARTERS.DAT"), nullptr);
        CHECK(q != nullptr);
        if (q) {
            shogo::CollisionModel cm;
            cm.build(q->models[0], 0);
            size_t good = 0;
            for (const auto &t : cm.tris()) {
                uint32_t model = t.hpoly >> 24, idx = t.hpoly & 0xFFFFFF;
                if (model != 0 || idx >= q->models[0].polys.size()) continue;
                const auto &surf = q->models[0].surfaces[q->models[0].polys[idx].surface];
                if (dot(q->models[0].planes[surf.plane].normal, t.n) > 0.99f) ++good;
            }
            CHECK(!cm.tris().empty() && good == cm.tris().size());
        }
        auto surfaceType = [&](const char *tex) {
            auto d = fs.read(tex);
            uint32_t v = 0;
            if (d && d->size() >= 24) memcpy(&v, &(*d)[20], 4);
            return v;
        };
        CHECK(surfaceType("Textures\\Sky\\Nebula.dtx") == 110);                          // ST_SKY
        CHECK(surfaceType("Textures\\Layouts\\1)Leviathan_OnFoot\\Bed2.dtx") == 80);   // ST_CLOTH
        CHECK(surfaceType("Textures\\Glass\\Glass2c.dtx") == 40);                         // ST_GLASS
    }

    // Textures decode, and the renderer draws something at the first level's start point.
    auto dtx = fs.read("TEXTURES/SKY.DTX");
    CHECK(dtx && shogo::decodeDTX(*dtx));
    auto ambush = shogo::WorldData::parse(*fs.read("WORLDS/01_AMBUSH.DAT"), nullptr);
    if (!ambush) return;
    shogo::WorldRenderer renderer;
    renderer.load(*ambush, fs);
    CHECK(renderer.stats().missingTextures == 0);
    shogo::Camera cam;
    CHECK(renderer.startPoint(cam));
    shogo::Surface frame(320, 240);
    renderer.render(frame, cam);
    size_t lit = 0;
    for (uint32_t px : frame.pixels) lit += px != 0;
    CHECK(lit > frame.pixels.size() * 9 / 10);
}

static shogo::SweepTri quad(shogo::Vec3 a, shogo::Vec3 b, shogo::Vec3 c, shogo::Vec3 n, int half)
{
    // Half 0: a b c; half 1: a c (a + c - b).
    shogo::SweepTri t;
    shogo::Vec3 d = a + c - b;
    t.tri = half == 0 ? shogo::Tri{a, b, c, n, 1} : shogo::Tri{a, c, d, n, 1};
    return t;
}

static void testCollision()
{
    using shogo::Vec3;
    std::vector<shogo::SweepTri> tris;
    // A floor at y = 0 from -1000 to 1000, and a wall at x = 100 facing -x.
    for (int h = 0; h < 2; ++h) tris.push_back(quad({-1000, 0, -1000}, {-1000, 0, 1000}, {1000, 0, 1000}, {0, 1, 0}, h));
    for (int h = 0; h < 2; ++h) tris.push_back(quad({100, -100, -1000}, {100, 500, -1000}, {100, 500, 1000}, {-1, 0, 0}, h));
    Vec3 radii{10, 20, 10};

    // Resting on the floor and walking (with a little gravity): moves along the floor.
    std::vector<shogo::SweepHit> hits;
    Vec3 end = shogo::collideAndSlide(tris, radii, {0, 20, 0}, {30, -1, 5}, &hits);
    CHECK(std::fabs(end.x - 30) < 0.1f && std::fabs(end.z - 5) < 0.1f);
    CHECK(end.y > 19.9f && end.y < 20.01f);

    // Falling onto the floor stops at it (a hair above: the slide keeps a
    // 0.005 gap in ellipsoid space, 0.1 units for a radius of 20).
    end = shogo::collideAndSlide(tris, radii, {0, 50, 0}, {0, -100, 0}, nullptr);
    CHECK(end.y > 19.9f && end.y < 20.15f);

    // Into the wall: stops one radius short of it.
    end = shogo::collideAndSlide(tris, radii, {0, 20, 0}, {200, 0, 0}, nullptr);
    CHECK(end.x > 89.9f && end.x < 90.0f);

    // Diagonally into the wall: slides along it.
    end = shogo::collideAndSlide(tris, radii, {80, 20, 0}, {50, 0, 50}, nullptr);
    CHECK(end.x < 90.0f && std::fabs(end.z - 50) < 0.5f);

    // A steep face (normal y 0.14): sliding creeps up it, unless walls are flattened.
    std::vector<shogo::SweepTri> steep;
    for (int h = 0; h < 2; ++h) steep.push_back(tris[h]);
    shogo::Vec3 sn = shogo::normalized({-1, 0.14f, 0});
    for (int h = 0; h < 2; ++h)
        steep.push_back(quad({100, -100, -1000}, {100 + 600 * 0.14f, 500, -1000}, {100 + 600 * 0.14f, 500, 1000}, sn, h));
    end = shogo::collideAndSlide(steep, radii, {80, 20, 0}, {50, 0, 50}, nullptr);
    CHECK(end.y > 20.5f);
    end = shogo::collideAndSlide(steep, radii, {80, 20, 0}, {50, 0, 50}, nullptr, 0.5f);
    CHECK(end.y < 20.2f && std::fabs(end.z - 50) < 1.0f);

    // A plain sweep reports the hit and its normal.
    shogo::SweepHit hit = shogo::sweepEllipsoid(tris, radii, {0, 20, 0}, {200, 0, 0});
    CHECK(hit.hit && std::fabs(hit.distance - 90) < 0.1f && hit.normal.x < -0.99f);

    // Walking (the player on foot: radii 22 45 22, steps up to 24) into a
    // step of height h at x = 100, a frame at a time, the velocity stopped by
    // what's hit as the engine does. Returns the highest and the last place.
    auto walk = [](float h, float speed, Vec3 *top) {
        std::vector<shogo::SweepTri> st;
        for (int k = 0; k < 2; ++k) {
            st.push_back(quad({-1000, 0, -1000}, {-1000, 0, 1000}, {100, 0, 1000}, {0, 1, 0}, k));
            st.push_back(quad({100, h, -1000}, {100, h, 1000}, {1000, h, 1000}, {0, 1, 0}, k));
            st.push_back(quad({100, 0, -1000}, {100, h, -1000}, {100, h, 1000}, {-1, 0, 0}, k));
        }
        Vec3 r{22, 45, 22}, pos{40, 45.05f, 0}, vel{0, 0, 0};
        *top = pos;
        for (int f = 0; f < 60; ++f) {
            vel.x = std::min(vel.x + 100.0f, speed);  // accelerating up to speed, units/s at 30 fps
            vel.y -= 33.0f;                           // gravity
            std::vector<shogo::SweepHit> hits;
            pos = shogo::walkMove(st, r, pos, vel * (1.0f / 30), 24.0f, hits);
            for (const shogo::SweepHit &sh : hits) {
                float into = shogo::dot(vel, sh.normal);
                if (into < 0) vel = vel - sh.normal * into;
            }
            if (pos.y > top->y) *top = pos;
        }
        return pos;
    };
    Vec3 top;
    // Up a 16 step from a walk and from a run: onto it, without hopping up
    // off its lip, and keeping the speed.
    for (float speed : {200.0f, 400.0f}) {
        end = walk(16, speed, &top);
        CHECK(end.x > 100 + 22 && std::fabs(end.y - 61) < 0.3f);
        CHECK(top.y < 61.5f);
    }
    // A 32 ledge is too high: stopped at its foot.
    end = walk(32, 400, &top);
    CHECK(end.x < 100 && top.y < 45.5f);
}

static float g_touchForce;
static int g_touches;

// The force an object is told it was touched with (MID_TOUCHNOTIFY).
static void testTouchForce()
{
    using shogo::EngineObject;
    shogo::Server s;
    ClassDef cls{};
    cls.m_EngineMessageFn = [](LPBASECLASS, DDWORD msg, void *, DFLOAT force) -> DDWORD {
        if (msg == MID_TOUCHNOTIFY) {
            ++g_touches;
            g_touchForce = std::max(g_touchForce, float(force));
        }
        return 0;
    };
    int game = 0;  // only has to be there: the class above never looks at it
    auto make = [&](DVector pos, DVector dims, float mass, DDWORD flags) {
        EngineObject *o = shogo::objects().create(false);
        o->type = OT_MODEL;
        o->pos = pos;
        o->dims = dims;
        o->mass = mass;
        o->flags = flags;
        o->cls = &cls;
        o->game = reinterpret_cast<LPBASECLASS>(&game);
        return o;
    };
    // The biggest force `victim` is told while `mover` moves by `by` at `velocity`.
    auto force = [&](EngineObject *victim, EngineObject *mover, DVector by, DVector velocity) {
        victim->flags |= FLAG_TOUCH_NOTIFY;
        mover->flags &= ~FLAG_TOUCH_NOTIFY;
        mover->velocity = velocity;
        g_touchForce = 0;
        g_touches = 0;
        shogo::moveObject(s, mover, DVector(mover->pos.x + by.x, mover->pos.y + by.y, mover->pos.z + by.z), false);
        CHECK(g_touches > 0);
        return g_touchForce;
    };
    s.world = std::make_unique<shogo::WorldData>();
    const DVector mechDims(22, 40, 22), soldierDims(5, 9, 5), at(0, 9, 0), mechAt(0, 40, 30);
    const DDWORD walker = FLAG_SOLID | FLAG_STAIRSTEP, small = walker | FLAG_CLIENTNONSOLID;

    // A mech walking over a soldier: its mass times its speed, however long the frame.
    for (float step : {-5.0f, -12.0f, -30.0f}) {
        EngineObject *soldier = make(at, soldierDims, 2000, small), *mech = make(mechAt, mechDims, 10000, walker);
        CHECK(std::fabs(force(soldier, mech, DVector(0, 0, step), DVector(0, 0, -380)) - 3800000.0f) < 1.0f);
        shogo::objects().clear();
    }
    // Standing against him, or settling onto the ground beside him: nothing.
    for (float fall : {0.0f, -16.0f}) {
        EngineObject *soldier = make(at, soldierDims, 2000, small), *mech = make(DVector(0, 40, 27.5f), mechDims, 10000, walker);
        CHECK(force(soldier, mech, DVector(0, fall / 60, 0), DVector(0, fall, 0)) == 0.0f);
        shogo::objects().clear();
    }
    // Into something solid on the client too (a tank), or into the player, whose
    // object carries the flag: nothing.
    for (bool player : {false, true}) {
        EngineObject *other = make(at, soldierDims, 2000, player ? small : walker), *mech = make(mechAt, mechDims, 10000, walker);
        s.client.object = player ? other : nullptr;
        CHECK(force(other, mech, DVector(0, 0, -12), DVector(0, 0, -380)) == 0.0f);
        s.client.object = nullptr;
        shogo::objects().clear();
    }
}

// A lift as fast as 10_Comm2's under a player, and under one who stands still.
static void testLift()
{
    using shogo::EngineObject;
    shogo::Server s;
    s.world = std::make_unique<shogo::WorldData>();
    // A platform 200 across and 8 thick, its top at 0.
    shogo::WorldBsp slab;
    slab.name = "lift";
    const float r = 100, t = -8;
    slab.points = {{-r, t, -r}, {r, t, -r}, {r, 0, -r}, {-r, 0, -r}, {-r, t, r}, {r, t, r}, {r, 0, r}, {-r, 0, r}};
    const int faces[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3}, {1, 2, 6, 5}, {3, 7, 6, 2}, {0, 1, 5, 4}};
    const shogo::Vec3 normals[6] = {{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
    for (int f = 0; f < 6; ++f) {
        shogo::WorldPlane plane{};
        plane.normal = normals[f];
        slab.planes.push_back(plane);
        shogo::WorldSurface surface{};
        surface.plane = uint32_t(f);
        surface.flags = 1;  // solid
        slab.surfaces.push_back(surface);
        shogo::WorldPoly poly{};
        poly.surface = uint32_t(f);
        for (int i : faces[f]) {
            shogo::WorldPolyVertex v{};
            v.point = uint32_t(i);
            poly.verts.push_back(v);
        }
        slab.polys.push_back(poly);
    }
    s.world->models.resize(1);
    s.world->models.push_back(slab);
    s.collisionModels.resize(2);
    s.collisionModels[1].build(slab, 1);
    EngineObject *lift = shogo::objects().create(false);
    lift->type = OT_WORLDMODEL;
    lift->bsp = 1;
    lift->flags = FLAG_SOLID | FLAG_BOXPHYSICS | FLAG_GOTHRUWORLD;
    EngineObject *player = shogo::objects().create(false);
    player->type = OT_MODEL;
    player->flags = FLAG_SOLID | FLAG_STAIRSTEP | FLAG_GRAVITY;
    player->dims = DVector(22, 45, 22);
    player->pos = DVector(0, 45.1f, 0);
    for (float step : {4.0f, 9.4f, 18.8f, 40.0f}) {  // up to 40 units a frame
        for (int i = 0; i < 10; ++i)
            shogo::moveObject(s, lift, DVector(0, lift->pos.y + step, 0), false);
        CHECK(player->pos.y - 45 > lift->pos.y - 0.01f && player->pos.y - 45 < lift->pos.y + 1);
    }
    shogo::objects().clear();
}

// Staying where it is, an object touches what's there once.
static void testRestingTouches()
{
    using shogo::EngineObject;
    shogo::Server s;
    s.world = std::make_unique<shogo::WorldData>();
    ClassDef cls{};
    cls.m_EngineMessageFn = [](LPBASECLASS, DDWORD msg, void *, DFLOAT) -> DDWORD {
        g_touches += msg == MID_TOUCHNOTIFY;
        return 0;
    };
    int game = 0;
    EngineObject *trigger = shogo::objects().create(false), *player = shogo::objects().create(false);
    trigger->cls = &cls;
    trigger->game = reinterpret_cast<LPBASECLASS>(&game);
    trigger->flags = FLAG_TOUCH_NOTIFY | FLAG_GOTHRUWORLD;
    trigger->dims = DVector(16, 64, 256);
    player->type = OT_MODEL;
    player->flags = FLAG_SOLID | FLAG_STAIRSTEP;
    player->dims = DVector(22, 40, 22);
    g_touches = 0;
    auto move = [&](float x) { shogo::moveObject(s, player, DVector(x, 0, 0), false); };
    for (int i = 0; i < 100; ++i) move(0);
    CHECK(g_touches == 1);
    move(5);
    CHECK(g_touches == 2);
    for (int i = 0; i < 100; ++i) move(5);
    CHECK(g_touches == 3);
    move(100);
    for (int i = 0; i < 100; ++i) move(100);
    CHECK(g_touches == 3);
    shogo::objects().clear();
}

// A volume the game turned off (flags cleared) isn't there, so what shares its
// space is found instead (32_Museum's water, with the fan's current off).
static void testVolumesOff()
{
    using shogo::EngineObject;
    shogo::Server s;
    s.world = std::make_unique<shogo::WorldData>();
    shogo::WorldBsp box;
    box.points = {{-50, -50, -50}, {50, 50, 50}};
    s.world->models = {shogo::WorldBsp{}, box, box};
    EngineObject *volumes[2];
    for (int i = 0; i < 2; ++i) {
        volumes[i] = shogo::objects().create(false);
        volumes[i]->type = OT_CONTAINER;
        volumes[i]->flags = FLAG_TOUCH_NOTIFY | FLAG_GOTHRUWORLD;
        volumes[i]->bsp = i + 1;
    }
    EngineObject *found[2];
    CHECK(shogo::pointContainers(s, DVector(0, 0, 0), found, 2) == 2);
    for (EngineObject *off : volumes) {
        const DDWORD flags = off->flags;
        for (unsigned left : {0u, unsigned(FLAG_RAYHIT)}) {  // as turned off, and after loading a save
            off->flags = left;
            CHECK(shogo::pointContainers(s, DVector(0, 0, 0), found, 1) == 1 && found[0] != off);
        }
        off->flags = flags;
    }
    CHECK(shogo::pointContainers(s, DVector(0, 200, 0), found, 2) == 0);
    shogo::objects().clear();
}

// Objects whose models share a name each get their own, the nearest
// (36_Kato_Center's door1 and Door1).
static void testModelsSharingName()
{
    shogo::WorldData w;
    shogo::WorldBsp door;
    door.name = "door1";
    door.translation = {0, -160, -288};
    w.models = {shogo::WorldBsp{}, door, door};
    w.models[2].name = "Door1";
    w.models[2].translation = {2528, -992, 1856};
    auto object = [](const char *name, float x, float y, float z) {
        shogo::WorldObject o;
        shogo::WorldProp n, p;
        n.name = "Name";
        n.type = shogo::WorldProp::String;
        n.string = name;
        p.name = "Pos";
        p.type = shogo::WorldProp::Vector;
        p.vec[0] = x, p.vec[1] = y, p.vec[2] = z;
        o.props = {n, p};
        return o;
    };
    CHECK(w.modelOf(object("door1", 0, -160, -288)) == &w.models[1]);
    CHECK(w.modelOf(object("Door1", 2528, -1024, 1856)) == &w.models[2]);
    CHECK(w.modelOf(object("door1", 2528, -1024, 1856)) == &w.models[2]);
    CHECK(w.modelOf(object("door2", 0, 0, 0)) == nullptr);
}

// A shot finds what isn't solid but asks to be hit (17_Lost_Cat's cat).
static void testRayHit()
{
    using shogo::EngineObject;
    shogo::Server s;
    s.world = std::make_unique<shogo::WorldData>();
    EngineObject *cat = shogo::objects().create(false);
    cat->type = OT_MODEL;
    cat->pos = DVector(100, 0, 0);
    cat->dims = DVector(20, 25, 10);
    IntersectQuery q;
    memset(&q, 0, sizeof q);
    q.m_To = DVector(500, 0, 0);
    q.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
    IntersectInfo info;
    CHECK(!shogo::intersectSegment(s, &q, &info, false));
    cat->flags = FLAG_RAYHIT;
    CHECK(shogo::intersectSegment(s, &q, &info, false) && info.m_hObject == shogo::toHObject(cat));
    CHECK(shogo::intersectSegment(s, &q, &info, true));
    shogo::objects().clear();
}

// SS_PAUSED: the world's time stands still, and goes on where it was.
static void testPause()
{
    shogo::Server s;
    s.world = std::make_unique<shogo::WorldData>();
    s.worldRunning = true;
    shogo::EngineObject *o = shogo::objects().create(false);
    o->type = OT_MODEL;
    o->flags = FLAG_GOTHRUWORLD;
    o->velocity = DVector(100, 0, 0);
    s.update(0.1);
    CHECK(std::fabs(s.time - 0.1) < 1e-9 && std::fabs(o->pos.x - 10) < 0.01f);
    s.paused = true;
    for (int i = 0; i < 50; ++i) s.update(0.1);
    CHECK(std::fabs(s.time - 0.1) < 1e-9 && std::fabs(o->pos.x - 10) < 0.01f);
    s.paused = false;
    s.update(0.1);
    CHECK(std::fabs(s.time - 0.2) < 1e-9 && std::fabs(o->pos.x - 20) < 0.01f);
    shogo::objects().clear();
}

static void testModelAnimation()
{
    shogo::ModelInfo info;
    shogo::ModelAnim walk;
    walk.name = "WALK";
    walk.length = 1000;
    walk.dims = DVector(10, 30, 10);
    walk.keys = {{0, "start"}, {500, "step left"}, {1000, ""}};
    info.anims.push_back(walk);
    CHECK(info.find("walk") == 0 && info.find("RUN") == -1);

    shogo::EngineObject o;
    o.type = OT_MODEL;
    o.flags = FLAG_MODELKEYS;
    o.filename = "test.abc";
    o.modelFile = o.filename;
    o.modelLoaded = true;
    o.model = &info;
    o.anim = 0;
    std::vector<std::string> keys;
    auto onKey = [&](shogo::EngineObject *, ArgList *a) {
        std::string k;
        for (int i = 0; i < a->argc; ++i) k += (i ? " " : "") + std::string(a->argv[i]);
        keys.push_back(k);
    };
    shogo::animateObject(&o, 0.4f, onKey);  // fires the key at 0
    CHECK(keys.size() == 1 && keys[0] == "start");
    shogo::animateObject(&o, 0.2f, onKey);  // passes 500
    CHECK(keys.size() == 2 && keys[1] == "step left");
    shogo::animateObject(&o, 0.5f, onKey);  // loops: 1100 -> 100, fires 0 again
    CHECK(keys.size() == 3 && keys[2] == "start" && std::fabs(o.animTime - 100) < 1);
    o.animLoop = false;
    shogo::animateObject(&o, 2.0f, onKey);
    CHECK(o.animDone && o.animTime == 1000);
    o.flags = 0;  // keys reach the callback either way; the server checks FLAG_MODELKEYS itself
    o.animDone = false;
    o.animTime = 0;
    o.animStarted = false;
    keys.clear();
    shogo::animateObject(&o, 0.6f, onKey);
    CHECK(keys.size() == 2);
}

static void testPose()
{
    // Root at (0, 10, 0); a child 5 along +x, its parent turned 90 degrees
    // about y between keyframes. One vertex on each node.
    shogo::ModelInfo m;
    m.nodes = {{"root", -1, {}}, {"arm", 0, {}}};
    m.verts = {{{0, 0, 1}, {0, 0, 1}, 0}, {{1, 0, 0}, {1, 0, 0}, 1}};
    shogo::ModelAnim a;
    a.name = "turn";
    a.length = 1000;
    a.keys = {{0, ""}, {1000, ""}};
    DRotation turn = shogo::quatAxisAngle(DVector(0, 1, 0), 3.14159265f / 2);
    a.tracks = {{{{0, 10, 0}, shogo::quatIdentity()}, {{0, 10, 0}, turn}},
                {{{5, 0, 0}, shogo::quatIdentity()}, {{5, 0, 0}, shogo::quatIdentity()}}};
    m.anims.push_back(a);
    std::vector<shogo::NodeTransform> nodes;
    std::vector<shogo::Vec3> pos, nrm;
    auto near = [](shogo::Vec3 v, float x, float y, float z) {
        return std::fabs(v.x - x) < 1e-3f && std::fabs(v.y - y) < 1e-3f && std::fabs(v.z - z) < 1e-3f;
    };
    shogo::poseModel(m, 0, 0, &nodes, &pos, &nrm);
    // Output is mirrored in z (the files are in a mirrored space).
    CHECK(near(pos[0], 0, 10, -1) && near(nrm[0], 0, 0, -1));
    CHECK(near(pos[1], 6, 10, 0) && near(nodes[1].pos, 5, 10, 0));
    shogo::poseModel(m, 0, 1000, &nodes, &pos, nullptr);
    // A 90 degree turn about y takes +x to -z (file space); mirrored: +z.
    CHECK(near(nodes[1].pos, 0, 10, 5));
    CHECK(near(pos[1], 0, 10, 6));
    shogo::poseModel(m, 0, 500, &nodes, nullptr, nullptr);  // halfway: 45 degrees
    CHECK(near(nodes[1].pos, 5 * 0.70710678f, 10, 5 * 0.70710678f));
}

static void testModels(const shogo::ResourceFS &fs)
{
    std::vector<std::string> files = fs.list("MODELS", ".ABC");
    int parsed = 0;
    for (const std::string &f : files) {
        auto data = fs.read(f);
        if (data && shogo::parseModel(*data, nullptr)) ++parsed;
    }
    printf("  models: %d of %zu parsed\n", parsed, files.size());
    CHECK(files.size() > 500 && parsed >= (int)files.size() - 2);
    auto data = fs.read("Models/Player/sanjuro.abc");
    CHECK(data.has_value());
    if (!data) return;
    auto m = shogo::parseModel(*data, nullptr);
    CHECK(m && m->anims.size() == 64);
    if (!m) return;
    CHECK(m->find("STATIC_MODEL") == 0 && m->find("rr") > 0);
    CHECK(m->anims[0].dims.x == 20 && m->anims[0].dims.y == 41 && m->anims[0].dims.z == 20);
    CHECK(m->nodes.size() == 27 && m->verts.size() == 390 && m->tris.size() == 662);
    // Standing, the posed model is about as tall as its dims, feet near -dims.y.
    std::vector<shogo::Vec3> pos;
    shogo::poseModel(*m, m->find("IR1"), 0, nullptr, &pos, nullptr);
    float lo = 1e9f, hi = -1e9f;
    for (const shogo::Vec3 &p : pos) {
        lo = std::min(lo, p.y);
        hi = std::max(hi, p.y);
    }
    CHECK(lo < -35 && lo > -48 && hi > 30 && hi < 50);
    auto turret = fs.read("Models/Enemies/OnFoot/Ruin150_turret.abc");
    auto t = turret ? shogo::parseModel(*turret, nullptr) : nullptr;
    CHECK(t && t->commandString == "0.5 1.0 1.0 3.0");
    auto cat = fs.read("Models/Props/cat.abc");  // vertex-animated tail
    auto c = cat ? shogo::parseModel(*cat, nullptr) : nullptr;
    CHECK(c && c->nodes.size() == 4 && c->nodes[3].mdVerts.size() == 50 && !c->anims.empty() &&
          c->anims[0].vertexKeys[3].size() == c->anims[0].keys.size() * 50 * 3);
    // A vertex-animated node's keyframes come first, then its vertices for
    // every keyframe: read interleaved, the rotations after the first key are
    // garbage (the Quarters hologram map then never showed).
    auto map = fs.read("Models/Props/kato_map.abc");
    auto km = map ? shogo::parseModel(*map, nullptr) : nullptr;
    CHECK(km && km->nodes.size() == 2 && km->nodes[1].mdVerts.size() == 88 && !km->anims.empty());
    if (km && !km->anims.empty() && km->anims[0].tracks.size() == 2) {
        bool unit = true;
        for (const shogo::NodeKey &k : km->anims[0].tracks[1]) {
            const DRotation &q = k.rot;
            float len = q.m_Vec.x * q.m_Vec.x + q.m_Vec.y * q.m_Vec.y + q.m_Vec.z * q.m_Vec.z + q.m_Spin * q.m_Spin;
            unit = unit && std::fabs(len - 1) < 1e-3f && std::fabs(k.pos.x) < 1e-3f;
        }
        CHECK(unit);
    }

    // FLAG_ANIMTRANSITION: the Admiral's two idles stand differently, so
    // switching between them jumps (the Dock briefing's "twitch"). A blend
    // starts on the old pose, ends on the new one, and halfway is in between.
    auto adm = fs.read("Models/Characters/Admiral.abc");
    auto am = adm ? shogo::parseModel(*adm, nullptr) : nullptr;
    int ir1 = am ? am->find("IR1") : -1, ir2 = am ? am->find("IR2") : -1;
    CHECK(ir1 >= 0 && ir2 >= 0);
    if (ir1 >= 0 && ir2 >= 0) {
        float end1 = (float)am->anims[(size_t)ir1].length;
        std::vector<shogo::Vec3> p1, p2, b0, b1, bh;
        shogo::poseModel(*am, ir1, end1, nullptr, &p1, nullptr);
        shogo::poseModel(*am, ir2, 0, nullptr, &p2, nullptr);
        shogo::PoseBlend from{ir1, end1, 1.0f};
        shogo::poseModel(*am, ir2, 0, nullptr, &b1, nullptr, &from);
        from.weight = 0.5f;
        shogo::poseModel(*am, ir2, 0, nullptr, &bh, nullptr, &from);
        from.weight = 0;
        shogo::poseModel(*am, ir2, 0, nullptr, &b0, nullptr, &from);
        float jump = 0, startOff = 0, endOff = 0, halfToOld = 0, halfToNew = 0;
        auto dist = [](const shogo::Vec3 &a, const shogo::Vec3 &b) {
            shogo::Vec3 d = a - b;
            return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        };
        for (size_t v = 0; v < p1.size(); ++v) {
            jump = std::max(jump, dist(p1[v], p2[v]));
            startOff = std::max(startOff, dist(b1[v], p1[v]));
            endOff = std::max(endOff, dist(b0[v], p2[v]));
            halfToOld = std::max(halfToOld, dist(bh[v], p1[v]));
            halfToNew = std::max(halfToNew, dist(bh[v], p2[v]));
        }
        printf("  Admiral IR1 -> IR2: vertices jump up to %.1f units\n", jump);
        CHECK(jump > 5 && startOff < 0.01f && endOff < 0.01f && halfToOld < jump * 0.75f && halfToNew < jump * 0.75f);
    }
}

// A wall facing the camera, lit 0.25 by its baked light; a light just in front
// of its middle brightens the middle and not the corners.
// World models are drawn where their objects put them: hidden ones vanish,
// moved ones move, an unmoved placement looks the same as none.
static void testWorldModelPlacement(const shogo::ResourceFS &fs)
{
    using shogo::WorldRenderer;
    auto data = fs.read("WORLDS/08_AIRSHAFTS.DAT");
    if (!data) return;
    auto world = shogo::WorldData::parse(*data, nullptr);
    CHECK(world);
    if (!world) return;
    const shogo::WorldBsp *fan = world->model("fan1");
    CHECK(fan && !fan->points.empty());
    if (!fan || fan->points.empty()) return;
    const int index = int(fan - world->models.data());
    shogo::Vec3 c{0, 0, 0};
    for (const shogo::Vec3 &p : fan->points) c = c + p;
    c = {c.x / fan->points.size(), c.y / fan->points.size(), c.z / fan->points.size()};

    WorldRenderer r;
    r.load(*world, fs);
    auto shot = [&](const shogo::Camera &cam, std::vector<WorldRenderer::ModelPlacement> pl) {
        r.setModelPlacements(std::move(pl));
        shogo::Surface s(160, 120);
        r.render(s, cam);
        return s.pixels;
    };
    auto placed = [&](bool visible, float angle) {
        WorldRenderer::ModelPlacement p;
        p.model = index;
        p.visible = visible;
        p.basePos = p.pos = c;
        const float co = std::cos(angle), si = std::sin(angle);
        const float m[9] = {co, -si, 0, si, co, 0, 0, 0, 1};  // about z
        std::copy(m, m + 9, p.rot);
        return std::vector<WorldRenderer::ModelPlacement>{p};
    };
    // Look at the fan from whichever side shows it.
    const shogo::Vec3 dirs[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    bool seen = false;
    for (const shogo::Vec3 &d : dirs) {
        shogo::Camera cam;
        cam.hasBasis = true;
        cam.pos = {c.x - d.x * 120, c.y - d.y * 120, c.z - d.z * 120};
        cam.forward = d;
        cam.up = std::fabs(d.y) > 0.5f ? shogo::Vec3{0, 0, 1} : shogo::Vec3{0, 1, 0};
        cam.right = {cam.up.y * d.z - cam.up.z * d.y, cam.up.z * d.x - cam.up.x * d.z, cam.up.x * d.y - cam.up.y * d.x};
        auto none = shot(cam, {});
        if (shot(cam, placed(false, 0)) == none) continue;
        seen = true;
        CHECK(shot(cam, placed(true, 0)) == none);
        CHECK(shot(cam, placed(true, 0.7f)) != none);
        // A removed object must disappear both during play and on save load.
        r.load(*world, fs, true);
        auto restored = shot(cam, {});
        CHECK(shot(cam, placed(true, 0)) != restored);
        CHECK(shot(cam, {}) == restored);
        CHECK(shot(cam, placed(false, 0)) == restored);
        r.load(*world, fs);
        CHECK(shot(cam, {}) == none);
        break;
    }
    CHECK(seen);
}

static void testDynamicLights()
{
    using shogo::WorldRenderer;
    auto wall = [] {
        WorldRenderer::DrawPoly dp;
        dp.lit = true;
        dp.normal = {0, 0, -1};
        dp.sphereCenter = {0, 0, 100};
        dp.sphereRadius = 300;
        const float c[4][2] = {{-200, 200}, {200, 200}, {200, -200}, {-200, -200}};
        for (auto &k : c) {
            WorldRenderer::DrawVert v;
            v.p = {k[0], k[1], 100};
            v.u = v.v = 0;
            v.r = v.g = v.b = 0.25f;
            dp.verts.push_back(v);
        }
        return dp;
    };
    auto shot = [&](std::vector<WorldRenderer::Light> lights, float scale, float add) {
        WorldRenderer r;
        shogo::Surface dst(64, 64);
        r.setLights(std::move(lights));
        r.setLightScale(scale, scale, scale);
        r.setScreenAdd(add, add, add);
        r.addDynamic(wall(), false);
        shogo::Camera cam;
        r.render(dst, cam);
        return std::make_pair(dst.row(32)[32] & 0xFF, dst.row(12)[2] & 0xFF);  // off the diagonal seam
    };
    auto [mid0, corner0] = shot({}, 1, 0);
    CHECK(mid0 == 63 && corner0 == 63);  // 0.25 of white
    WorldRenderer::Light L;
    L.pos = {0, 0, 90};
    L.radius = 50;
    auto [mid1, corner1] = shot({L}, 1, 0);
    CHECK(mid1 > 200 && corner1 == 63);
    L.pos = {0, 0, 110};  // behind the wall
    L.skipBackfacing = true;
    auto [mid2, corner2] = shot({L}, 1, 0);
    CHECK(mid2 == 63);
    auto [mid3, corner3] = shot({}, 0.5f, 0);
    CHECK(mid3 == 31 && corner3 == 31);
    auto [mid4, corner4] = shot({}, 1, 0.5f);
    CHECK(mid4 == 63 + 127 && corner4 == 63 + 127);
    (void)corner2;
    printf("  lights: %u/%u lit %u/%u back %u scaled %u/%u tint %u/%u\n", mid0, corner0, mid1, corner1, mid2, mid3, corner3, mid4, corner4);
}

// A WAV in memory: PCM with the given channels/bits and raw sample bytes.
static std::vector<uint8_t> makeWav(int channels, int bits, int rate, const std::vector<uint8_t> &pcm)
{
    std::vector<uint8_t> w;
    auto put = [&](const void *p, size_t n) { w.insert(w.end(), (const uint8_t *)p, (const uint8_t *)p + n); };
    auto u32 = [&](uint32_t v) { put(&v, 4); };
    auto u16 = [&](uint16_t v) { put(&v, 2); };
    put("RIFF", 4);
    u32(uint32_t(36 + pcm.size()));
    put("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(uint16_t(channels));
    u32(uint32_t(rate));
    u32(uint32_t(rate * channels * bits / 8));
    u16(uint16_t(channels * bits / 8));
    u16(uint16_t(bits));
    put("data", 4);
    u32(uint32_t(pcm.size()));
    put(pcm.data(), pcm.size());
    return w;
}

static void testSound()
{
    // 8-bit mono: 128 is silence.
    auto s8 = shogo::parseWav(makeWav(1, 8, 11025, {128, 255, 0}));
    CHECK(s8 && s8->rate == 11025 && s8->samples.size() == 3 && s8->samples[0] == 0 && s8->samples[1] > 32000 &&
          s8->samples[2] == -32768);
    // 16-bit stereo mixes down to mono.
    int16_t st[4] = {1000, 3000, -2000, 0};
    std::vector<uint8_t> pcm((uint8_t *)st, (uint8_t *)st + sizeof st);
    auto s16 = shogo::parseWav(makeWav(2, 16, 22050, pcm));
    CHECK(s16 && s16->samples.size() == 2 && s16->samples[0] == 2000 && s16->samples[1] == -1000);
    CHECK(!shogo::parseWav({'R', 'I', 'F', 'F'}));

}

static void testSoundMixer(const shogo::ResourceFS &fs)
{
    shogo::Mixer m;
    m.setResources(&fs);
    const char *name = "Sounds\\Weapons\\Colt45\\fire.wav";
    const shogo::SoundData *d = m.load(name);
    CHECK(d && d->rate == 22050 && d->duration() > 0.1f);
    if (!d) return;
    m.setListener({0, 0, 0}, {1, 0, 0});

    auto energy = [&](float &l, float &r) {
        std::vector<int16_t> buf(4410 * 2);
        m.mix(buf.data(), 4410);
        double el = 0, er = 0;
        for (size_t i = 0; i < buf.size(); i += 2) {
            el += std::fabs(buf[i]);
            er += std::fabs(buf[i + 1]);
        }
        l = float(el);
        r = float(er);
    };
    PlaySoundInfo info;
    PLAYSOUNDINFO_INIT(info);
    strcpy(info.m_szSoundName, name);

    // Local: both ears alike.
    float l, r;
    uint32_t id = m.play(info, nullptr, false);
    CHECK(id != 0 && m.voiceCount() == 1);
    energy(l, r);
    CHECK(l > 0 && std::fabs(l - r) < 1);
    m.clear();

    // 3D to the right, inside the inner radius: louder on the right.
    info.m_dwFlags = PLAYSOUND_3D;
    info.m_fInnerRadius = 100;
    info.m_fOuterRadius = 400;
    info.m_vPosition = DVector(50, 0, 0);
    m.play(info, nullptr, false);
    float l3, r3;
    energy(l3, r3);
    CHECK(r3 > l3 * 2 && r3 > 0);
    m.clear();

    // Beyond the outer radius: silent.
    info.m_vPosition = DVector(0, 0, 500);
    m.play(info, nullptr, false);
    energy(l, r);
    CHECK(l == 0 && r == 0);
    m.clear();

    // Halfway between the radii: about half as loud as inside.
    info.m_dwFlags = PLAYSOUND_AMBIENT;
    info.m_vPosition = DVector(0, 0, 50);
    m.play(info, nullptr, false);
    float lin, rin;
    energy(lin, rin);
    m.clear();
    info.m_vPosition = DVector(0, 0, 250);
    m.play(info, nullptr, false);
    float lmid, rmid;
    energy(lmid, rmid);
    CHECK(lmid > lin * 0.4f && lmid < lin * 0.6f);
    m.clear();

    // Fire-and-forget sounds go away when done; handle sounds wait for kill().
    info.m_dwFlags = PLAYSOUND_LOCAL;
    uint32_t a = m.play(info, nullptr, false);
    info.m_dwFlags = PLAYSOUND_LOCAL | PLAYSOUND_GETHANDLE;
    uint32_t b = m.play(info, nullptr, false);
    info.m_dwFlags = PLAYSOUND_LOCAL | PLAYSOUND_LOOP | PLAYSOUND_GETHANDLE;
    uint32_t c = m.play(info, nullptr, false);
    int frames = int(d->duration() * shogo::Mixer::kRate) + 4410;
    std::vector<int16_t> buf(size_t(frames) * 2);
    m.mix(buf.data(), frames);
    CHECK(m.isDone(a) && m.isDone(b) && !m.isDone(c));
    CHECK(m.voiceCount() == 2);  // b (done, held) and c (looping)
    m.kill(b);
    m.kill(c);
    CHECK(m.voiceCount() == 0);

    // The voice limit counts only sounds that can be heard: held loops out
    // of earshot (07_Avernus1 has ~45) don't keep a voice line from playing.
    info.m_dwFlags = PLAYSOUND_AMBIENT | PLAYSOUND_LOOP | PLAYSOUND_GETHANDLE;
    info.m_vPosition = DVector(0, 0, 5000);
    std::vector<uint32_t> held;
    for (int i = 0; i < 60; ++i) held.push_back(m.play(info, nullptr, false));
    CHECK(held.back() != 0);
    info.m_dwFlags = PLAYSOUND_LOCAL;
    CHECK(m.play(info, nullptr, false) != 0);
    // Heard ones still fill it: 48 held loops in earshot leave no voice free.
    m.clear();
    info.m_dwFlags = PLAYSOUND_AMBIENT | PLAYSOUND_LOOP | PLAYSOUND_GETHANDLE;
    info.m_vPosition = DVector(0, 0, 50);
    for (int i = 0; i < 48; ++i) m.play(info, nullptr, false);
    info.m_dwFlags = PLAYSOUND_LOCAL;
    CHECK(m.play(info, nullptr, false) == 0);
    m.clear();

    // The menu pauses effects and plays a loop through the music slider.
    info.m_dwFlags = PLAYSOUND_LOCAL | PLAYSOUND_LOOP | PLAYSOUND_GETHANDLE;
    const auto effect = m.play(info, nullptr, false);
    m.pause(true);
    energy(l, r);
    CHECK(l == 0 && r == 0);
    // Its own sounds play right away: held too, they all went off together
    // as the menu closed.
    info.m_dwFlags = PLAYSOUND_LOCAL;
    m.play(info, nullptr, false);
    energy(l, r);
    CHECK(l > 0 && r > 0);
    m.pause(false);
    energy(l, r);
    CHECK(l > 0 && r > 0);
    m.kill(effect);
    m.clear();
    m.pause(true);
    m.setVolume(0);
    auto &score = shogo::music();
    const int savedVolume = score.volume();
    info.m_dwFlags = PLAYSOUND_LOCAL | PLAYSOUND_LOOP | PLAYSOUND_GETHANDLE;
    for (int loop = 1; loop <= 6; ++loop) {
        snprintf(info.m_szSoundName, sizeof(info.m_szSoundName), "Sounds/Interface/loop%d.wav", loop);
        const auto handle = m.play(info, nullptr, false);
        CHECK(handle != 0);
        score.setVolume(100);
        m.setMusicEnabled(true);
        energy(l, r);
        CHECK(l > 0 && r > 0);
        score.setVolume(0);
        energy(l, r);
        CHECK(l == 0 && r == 0);
        score.setVolume(100);
        m.setMusicEnabled(false);
        energy(l, r);
        CHECK(l == 0 && r == 0);
        m.kill(handle);
    }
    score.setVolume(savedVolume);
}

static void testParticles()
{
    ClientDE *c = shogo_create_stub_client();
    shogo::installEffectsAPI(c);
    shogo::EngineObject o;
    o.type = OT_PARTICLESYSTEM;
    o.id = 0x7FFF0001;
    HLOCALOBJ h = shogo::toHLocal(&o);
    char tex[] = "SpecialFX\\ParticleTextures\\smoke.dtx";
    CHECK(c->SetupParticleSystem(h, tex, -100.0f, 0, 500.0f / 640.0f) == LT_OK);

    DVector pos(1, 2, 3), vel(10, 0, 0), color(255, 128, 0);
    DEParticle *a = c->AddParticle(h, &pos, &vel, &color, 0.25f);
    DEParticle *b = c->AddParticle(h, &pos, &vel, &color, 2.0f);
    CHECK(a && b && a->m_pNext == b && b->m_pNext == nullptr);
    DVector lo(-1, -1, -1), hi(1, 1, 1);
    c->AddParticles(h, 3, &lo, &hi, &lo, &hi, &color, &color, 1.0f, 1.0f);
    CHECK(shogo::particleCount(&o) == 5);
    DEParticle *head = nullptr, *tail = nullptr;
    CHECK(c->GetParticles(h, &head, &tail) && head == a && tail && tail->m_pNext == nullptr);
    DVector p;
    c->GetParticlePos(h, a, &p);
    CHECK(p.x == 1 && p.y == 2 && p.z == 3);

    // Gravity pulls velocity down, particles move, short-lived ones die.
    shogo::updateEffects(0.5f);
    CHECK(shogo::particleCount(&o) == 4);
    CHECK(c->GetParticles(h, &head, &tail) && head == b);
    CHECK(std::fabs(b->m_Velocity.y + 50) < 0.01f);
    c->GetParticlePos(h, b, &p);
    CHECK(std::fabs(p.x - 6) < 0.01f && p.y < 2);
    c->RemoveParticle(h, b);
    CHECK(shogo::particleCount(&o) == 3);
    shogo::updateEffects(2.0f);  // the rest live 1 s
    CHECK(shogo::particleCount(&o) == 0);
    CHECK(c->GetParticles(h, &head, &tail) && head == nullptr && tail == nullptr);

    // Line systems.
    shogo::EngineObject lineObj;
    lineObj.type = OT_LINESYSTEM;
    lineObj.id = 0x7FFF0002;
    HLOCALOBJ hl = shogo::toHLocal(&lineObj);
    DELine line{};
    line.m_Points[1].m_Pos = DVector(0, 10, 0);
    line.m_Points[0].a = 1;
    HDELINE l1 = c->AddLine(hl, &line);
    line.m_Points[0].r = 0.5f;
    HDELINE l2 = c->AddLine(hl, &line);
    CHECK(c->GetNextLine(hl, nullptr) == l1 && c->GetNextLine(hl, l1) == l2 && c->GetNextLine(hl, l2) == nullptr);
    DELine got{};
    c->GetLineInfo(l2, &got);
    CHECK(got.m_Points[0].r == 0.5f && got.m_Points[1].m_Pos.y == 10);
    c->RemoveLine(hl, l1);
    CHECK(c->GetNextLine(hl, nullptr) == l2);

    shogo::effectsObjectRemoved(&o);
    shogo::effectsObjectRemoved(&lineObj);
    CHECK(c->GetNextLine(hl, nullptr) == nullptr);
}

static void testSprites(const shogo::ResourceFS &fs)
{
    // A hand-built .SPR: 2 frames at 10 fps, translucent.
    std::vector<uint8_t> spr;
    auto u32 = [&](uint32_t v) { spr.insert(spr.end(), (uint8_t *)&v, (uint8_t *)&v + 4); };
    auto str = [&](const char *t) {
        uint16_t n = (uint16_t)strlen(t);
        spr.insert(spr.end(), (uint8_t *)&n, (uint8_t *)&n + 2);
        spr.insert(spr.end(), t, t + n);
    };
    u32(2); u32(10); u32(0); u32(1); u32(0);
    str("a.dtx");
    str("b.dtx");
    auto s = shogo::parseSprite(spr);
    CHECK(s && s->frames.size() == 2 && s->fps == 10 && s->translucent && !s->transparent && s->frames[1] == "b.dtx");
    spr.pop_back();
    CHECK(!shogo::parseSprite(spr));  // truncated

    // Every sprite in the game parses, and its frames exist.
    // Two shipped files are broken (Pachinko.spr is empty, BullgutMuzzleFlash1.spr
    // has no frames), and 61 frames name textures the game doesn't have.
    size_t n = 0, bad = 0, frames = 0, missing = 0;
    for (const std::string &name : fs.list("sprites", ".spr")) {
        auto d = fs.read(name);
        auto sp = d ? shogo::parseSprite(*d) : nullptr;
        if (!sp) {
            ++bad;
            continue;
        }
        ++n;
        for (const std::string &f : sp->frames) {
            ++frames;
            if (!fs.exists(f)) ++missing;
        }
    }
    CHECK(n > 200 && bad <= 2);
    const shogo::SpriteInfo *pulse = shogo::loadSprite(fs, "Sprites\\PulseRifle.spr");
    CHECK(pulse && pulse->frames.size() == 8 && pulse->fps == 24);
    printf("  sprites: %zu parse (%zu broken), %zu frames (%zu missing)\n", n, bad, frames, missing);

    // Effect textures carry a 4-bit alpha mask: a bullet hole is round.
    auto d = fs.read("SpriteTextures\\Weapons\\Impacts\\BHolMet1.dtx");
    auto t = d ? shogo::decodeDTX(*d) : std::nullopt;
    CHECK(t && t->alpha.size() == t->mips.size());
    if (t && !t->alpha.empty()) {
        CHECK(t->alpha[0][0] == 0);                        // corner
        CHECK(t->alpha[0][16 * 32 + 16] == 255);           // middle
        CHECK(t->alpha[1].size() == 16 * 16);
    }
    size_t withAlpha = 0, total = 0;
    for (const std::string &name : fs.list("", ".dtx")) {
        auto td = fs.read(name);
        auto tt = td ? shogo::decodeDTX(*td) : std::nullopt;
        if (!tt) continue;
        ++total;
        if (!tt->alpha.empty()) ++withAlpha;
    }
    printf("  textures: %zu of %zu have an alpha mask\n", withAlpha, total);
}

// The logo movie: every frame decodes, the picture isn't empty, and the
// soundtrack lasts as long as the pictures and joins up across frames.
static void testMovies(const std::string &dir)
{
    shogo::SmackerVideo v;
    std::string err;
    if (!v.open(dir + "/logo.smk", &err)) {
        printf("  logo.smk: %s, skipped\n", err.c_str());
        return;
    }
    CHECK(v.width() == 320 && v.height() == 240 && v.frameCount() == 366);
    CHECK(std::fabs(v.frameDuration() - 1.0 / 15) < 1e-3);
    CHECK(v.audioRate() == 22050 && v.audioChannels() == 2);
    size_t samples = 0, lit = 0;
    double jump = 0, step = 0;
    size_t jumps = 0, steps = 0;
    int16_t prev = 0;
    while (v.nextFrame()) {
        const std::vector<int16_t> &a = v.audio();
        if (a.size() >= 4) {
            if (samples) jump += std::abs(a[0] - prev), ++jumps;
            for (size_t i = 2; i < a.size(); i += 2) step += std::abs(a[i] - a[i - 2]), ++steps;
            prev = a[a.size() - 2];
        }
        samples += a.size() / 2;
        if (v.frameIndex() == 150)
            for (uint8_t c : v.image()) lit += (v.palette()[c] & 0xFF) > 0x40;
    }
    CHECK(v.frameIndex() == 365);
    CHECK(std::fabs(double(samples) / 22050 - 366.0 / 15) < 0.5);
    CHECK(lit > 5000);
    // A wrong first sample per chunk would show up as jumps far above a normal step.
    CHECK(jumps > 100 && jump / double(jumps) < 2 * step / double(steps));
    printf("  logo.smk: %zu audio frames, %zu lit pixels in frame 150\n", samples, lit);

    // The soundtrack stream: 22 kHz in, 44.1 kHz out, then drained.
    shogo::Mixer m;
    std::vector<int16_t> tone(2205 * 2, 8000);
    m.streamPush(tone.data(), 2205, 22050);
    std::vector<int16_t> out(4410 * 2);
    m.mix(out.data(), 4410);
    CHECK(out[100] > 7000 && out[101] > 7000 && m.streamQueued() == 0);
    m.mix(out.data(), 100);
    CHECK(out[50] == 0);
}

// RedRiot's music: the DLS bank, a style and a section, then a few seconds played.
static void testMusic(const std::string &dir)
{
    shogo::MusicPlayer m;
    if (!m.setDirectory((dir + "/Music/RedRiot").c_str())) {
        printf("  Music/RedRiot not found, skipped\n");
        return;
    }
    CHECK(m.initInstruments("redriot.dls", "redinit.sty"));
    const shogo::DlsCollection *dls = m.instruments();
    CHECK(dls && dls->instruments.size() == 13 && dls->waves.size() == 27);
    if (dls) {
        const shogo::DlsInstrument *strings = dls->find(0, 3);
        CHECK(strings && strings->name == "Batman Strings" && strings->regions.size() == 1 && strings->regions[0].looped);
    }
    const shogo::ImaSection *sec = m.findSection("a1.sec");
    CHECK(sec && sec->style == "RedRiot4" && sec->groove == 0x100 && sec->measures == 4 && sec->tempo == 105);
    CHECK(sec && sec->hasBand && sec->band.program[1] == 3);
    const shogo::ImaStyle *sty = sec ? m.findStyle(sec->style) : nullptr;
    CHECK(sty && sty->patterns.size() == 4);
    if (sty) {
        std::mt19937 rng(1);
        const shogo::ImaPattern *p = sty->patternFor(0x100, rng);
        CHECK(p && p->name == "a1" && p->length == 3072 && p->notes.size() == 24);
    }
    CHECK(m.addToPlayList("list", "a1.sec") && m.addToPlayList("list", "c1.sec"));
    // A cut-off name (the levels' AmbientList strings end mid-name) is left
    // out, and the list is still set up.
    CHECK(m.addToPlayList("list", "a3.se"));
    CHECK(m.playList("list", "sta.sec", false, MUSIC_IMMEDIATE));
    CHECK(m.currentSection() == "sta.sec");
    // sta + a1 + c1: 12 measures at 105 bpm.
    std::vector<float> buf(4410 * 2);
    double energy = 0;
    int blocks = 0;
    while (!m.currentSection().empty() && blocks < 400) {
        std::fill(buf.begin(), buf.end(), 0.0f);
        m.render(buf.data(), 4410);
        for (float f : buf) energy += double(f) * f;
        ++blocks;
    }
    CHECK(blocks > 0 && std::abs(blocks * 0.1 - 12 * 4 * 60.0 / 105) < 0.25);
    CHECK(energy / (blocks * 4410.0 * 2) > 1e-4);
    printf("  music: RedRiot sta, a1, c1 in %.1f s, rms %.3f\n", blocks * 0.1, std::sqrt(energy / (blocks * 4410.0 * 2)));
}

static void testGameData(const std::string &dir)
{
    testMovies(dir);
    testMusic(dir);
    shogo::ResourceFS fs;
    std::string err;
    CHECK(fs.addArchive(dir + "/SHOGO.REZ", &err));
    CHECK(fs.exists("worlds\\01_ambush.dat"));  // case/separator-insensitive lookup
    for (const char *name : {"interface/Font28n.pcx", "INTERFACE/MENU/HALF.PCX"}) {
        auto pcx = fs.read(name);
        CHECK(pcx.has_value());
        if (pcx) {
            auto img = shogo::decodePCX(*pcx);
            CHECK(img && img->width > 0 && img->height > 0);
        }
    }
    testWorlds(fs);
    testWorldModelPlacement(fs);
    testModels(fs);
    testSprites(fs);
    {
        shogo::ResourceFS sfs;
        if (sfs.addArchive(dir + "/SOUND.REZ")) {
            testSoundMixer(sfs);
            size_t n = 0, ok = 0;
            for (const std::string &name : sfs.list("", ".wav")) {
                auto d = sfs.read(name);
                ++n;
                if (d && shogo::parseWav(*d)) ++ok;
            }
            CHECK(n > 2000 && ok == n);
            printf("  sounds: %zu of %zu decode\n", ok, n);
        }
    }
    auto cres = fs.read("CRES.DLL");
    CHECK(cres.has_value());
    if (!cres) return;
    auto res = shogo::PEResources::parse(std::move(*cres), &err);
    CHECK(res != nullptr);
    if (!res) return;
    CHECK(res->stringCount() > 1000);
    CHECK(res->named("TEXT", "credits").has_value());
    printf("  CRES.DLL: %zu strings, credits text %zu bytes\n", res->stringCount(),
           res->named("TEXT", "CREDITS") ? res->named("TEXT", "CREDITS")->size() : 0);
}


// A 3x2 8-bit PCX built by hand: RLE run + literal bytes, palette at the end.
// System fonts draw visible pixels in the requested colour (Core Text once
// drew every glyph in black into the coverage mask, so no text appeared).
static void testFontDraw()
{
    auto font = shogo::Font::create("Arial", 16, 22, false, false, false);
    CHECK(font != nullptr);
    if (!font) return;
    shogo::Surface s(200, 40);
    font->draw(s, "Hello", 0, 0, 0x00FF8000, nullptr);
    size_t lit = 0;
    for (uint32_t p : s.pixels) lit += p == 0x00FF8000;
    CHECK(lit > 50);
}

// What writePNG writes, decodeImageRGBA reads; and icons, by their bitmap's mask.
static void testImageFiles()
{
    const std::string path = (std::filesystem::temp_directory_path() / ("shogo_image_" + std::to_string(getpid()) + ".png")).string();
    shogo::Surface s(37, 21);
    for (int y = 0; y < s.height; ++y)
        for (int x = 0; x < s.width; ++x) s.row(y)[x] = uint32_t(x * 7) << 16 | uint32_t(y * 12) << 8 | uint32_t(x ^ y);
    CHECK(shogo::writePNG(s, path));
    std::ifstream in(path, std::ios::binary);
    std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), {}), rgba;
    std::filesystem::remove(path);
    int w = 0, h = 0;
    CHECK(shogo::decodeImageRGBA(file, w, h, rgba) && w == 37 && h == 21);
    size_t wrong = 0;
    for (size_t i = 0; i < s.pixels.size() && i * 4 + 3 < rgba.size(); ++i)
        wrong += (uint32_t(rgba[i * 4]) << 16 | uint32_t(rgba[i * 4 + 1]) << 8 | rgba[i * 4 + 2]) != s.pixels[i] || rgba[i * 4 + 3] != 255;
    CHECK(rgba.size() == s.pixels.size() * 4 && wrong == 0);

    // A 16 x 16, 24-bit icon, orange, its top row see-through.
    std::vector<uint8_t> ico = {0, 0, 1, 0, 1, 0, 16, 16, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 22, 0, 0, 0};
    std::vector<uint8_t> dib = {40, 0, 0, 0, 16, 0, 0, 0, 32, 0, 0, 0, 1, 0, 24, 0};
    dib.resize(40, 0);
    for (int i = 0; i < 16 * 16; ++i) dib.insert(dib.end(), {0x00, 0x80, 0xFF});
    for (int y = 0; y < 16; ++y) dib.insert(dib.end(), {uint8_t(y == 15 ? 0xFF : 0), uint8_t(y == 15 ? 0xFF : 0), 0, 0});
    ico[14] = uint8_t(dib.size()), ico[15] = uint8_t(dib.size() >> 8);
    ico.insert(ico.end(), dib.begin(), dib.end());
    CHECK(shogo::decodeImageRGBA(ico, w, h, rgba) && w == 16 && h == 16);
    if (rgba.size() == 16 * 16 * 4) {
#ifndef __APPLE__  // ImageIO doesn't apply this one's mask
        CHECK(rgba[3] == 0);  // the top row
#endif
        const uint8_t *p = &rgba[16 * 4 * 5];
        CHECK(p[0] == 0xFF && p[1] == 0x80 && p[2] == 0x00 && p[3] == 255);
    }
}

// The game's file names find the player's files whatever their case.
static void testPlayerFileCase()
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("shogo_case_" + std::to_string(getpid()));
    fs::create_directories(dir / "Save");
    std::ofstream(dir / "Save" / "Quick.sav") << "x";
    setenv("SHOGO_PLAYER_DIR", dir.c_str(), 1);
    char p[1024];
    for (const char *name : {"Save\\Quick.sav", "save\\quick.sav", "SAVE/QUICK.SAV"}) {
        shogo_native_path(name, p, sizeof p);
        CHECK(fs::exists(p));
    }
    shogo_native_path("save\\new.sav", p, sizeof p);  // new: in the folder there is
    std::ofstream(p) << "y";
    CHECK(fs::exists(dir / "Save" / "new.sav"));
    unsetenv("SHOGO_PLAYER_DIR");
    fs::remove_all(dir);
}

// The RFCs' own examples, whole and in pieces.
static void testDigests()
{
    auto hex = [](const uint8_t *d, int n) {
        std::string s;
        char b[3];
        for (int i = 0; i < n; ++i) snprintf(b, sizeof b, "%02x", d[i]), s += b;
        return s;
    };
    auto check = [&](auto make, const std::string &text, const char *want) {
        for (size_t piece : {size_t(1), size_t(7), size_t(1000)}) {
            auto h = make();
            for (size_t i = 0; i < text.size(); i += piece) h.update(text.data() + i, std::min(piece, text.size() - i));
            uint8_t d[32];
            h.final(d);
            CHECK(hex(d, h.kSize) == want);
        }
    };
    auto md5 = [] { return shogo::Md5(); };
    auto sha1 = [] { return shogo::Sha1(); };
    const std::string digits = "12345678901234567890123456789012345678901234567890123456789012345678901234567890";
    check(md5, "", "d41d8cd98f00b204e9800998ecf8427e");
    check(md5, "abc", "900150983cd24fb0d6963f7d28e17f72");
    check(md5, digits, "57edf4a22be3c955ac49da2e2107b67a");
    check(sha1, "abc", "a9993e364706816aba3e25717850c26c9cd0d89d");
    check(sha1, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    check(sha1, std::string(1000000, 'a'), "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
}

static void testPCX()
{
    std::vector<uint8_t> d(128, 0);
    d[0] = 0x0A; d[1] = 5; d[2] = 1; d[3] = 8;
    d[8] = 2;   // xmax
    d[10] = 1;  // ymax
    d[65] = 1;  // planes
    d[66] = 4;  // bytes per line (even, > width)
    const uint8_t rows[] = {0xC3, 1, 2,      // row 0: 1 1 1, pad 2
                            0xC1, 0xC5, 0xC2, 2, 0};  // row 1: 0xC5 (needs RLE escape), 2 2, pad 0
    d.insert(d.end(), std::begin(rows), std::end(rows));
    d.push_back(0x0C);
    std::vector<uint8_t> pal(768, 0);
    pal[3] = 0xFF;                       // index 1 = red
    pal[6] = 0x00; pal[7] = 0xFF;        // index 2 = green
    pal[0xC5 * 3 + 2] = 0xFF;            // index 0xC5 = blue
    d.insert(d.end(), pal.begin(), pal.end());
    auto s = shogo::decodePCX(d);
    CHECK(s && s->width == 3 && s->height == 2);
    if (!s) return;
    CHECK(s->row(0)[0] == 0xFF0000 && s->row(0)[2] == 0xFF0000);
    CHECK(s->row(1)[0] == 0x0000FF && s->row(1)[1] == 0x00FF00 && s->row(1)[2] == 0x00FF00);
}

static void testBlits()
{
    shogo::Surface src(4, 4), dst(8, 8);
    shogo::fillRect(src, nullptr, 0x123456);
    src.row(1)[1] = 0x000000;  // key-colored pixel
    // Clipped at the top-left corner.
    shogo::blit(dst, src, nullptr, -2, -2, shogo::BlitParams{});
    CHECK(dst.row(0)[0] == 0x123456 && dst.row(1)[1] == 0x123456 && dst.row(2)[2] == 0);
    // Transparent: key matches at RGB565 precision (0x030303 ~ black).
    shogo::Surface d2(4, 4);
    shogo::fillRect(d2, nullptr, 0xABCDEF);
    shogo::blit(d2, src, nullptr, 0, 0, shogo::BlitParams{shogo::BlitMode::Transparent, 0x030303, 0});
    CHECK(d2.row(1)[1] == 0xABCDEF && d2.row(0)[0] == 0x123456);
    // Source rect excludes right/bottom.
    shogo::Surface d3(4, 4);
    DRect r{0, 0, 2, 1};
    shogo::blit(d3, src, &r, 1, 1, shogo::BlitParams{});
    CHECK(d3.row(1)[1] == 0x123456 && d3.row(1)[2] == 0x123456 && d3.row(1)[3] == 0 && d3.row(2)[1] == 0);
    // Scale 2x2 -> 4x4.
    shogo::Surface small(2, 2), big(4, 4);
    small.row(0)[0] = 1; small.row(0)[1] = 2; small.row(1)[0] = 3; small.row(1)[1] = 4;
    shogo::scaleBlit(big, small, nullptr, nullptr, shogo::BlitParams{});
    CHECK(big.row(0)[1] == 1 && big.row(0)[2] == 2 && big.row(3)[0] == 3 && big.row(3)[3] == 4);
    // Border of black around a 2x1 block.
    shogo::Surface b(6, 5);
    b.row(2)[2] = b.row(2)[3] = 0xFFFFFF;
    DRect br = shogo::borderSize(b, 0);
    CHECK(br.left == 2 && br.top == 2 && br.right == 2 && br.bottom == 2);
}

static void testParse()
{
    char cmd[] = "WorldName \"Drop Point\" 3;AmbientLight 1 2 3";
    char buf[256];
    char *args[64];
    int n = 0;
    char *next = nullptr;
    CHECK(shogo::parseCommand(cmd, &next, buf, args, &n) == 1);
    CHECK(n == 3 && !strcmp(args[0], "WorldName") && !strcmp(args[1], "Drop Point") && !strcmp(args[2], "3"));
    CHECK(shogo::parseCommand(next, &next, buf, args, &n) == 0);
    CHECK(n == 4 && !strcmp(args[0], "AmbientLight") && !strcmp(args[3], "3"));
}

static void testConsoleVars()
{
    shogo::ConsoleVars vars;
    vars.run("+runworld \"Worlds\\01_Ambush\"; Gamma 1.5");
    CHECK(vars.find("RUNWORLD") && vars.find("runworld")->value == "Worlds\\01_Ambush");
    CHECK(vars.find("gamma") && std::fabs(vars.find("gamma")->number - 1.5f) < 1e-6f);
    CHECK(!vars.find("missing"));

    vars.run("ModelAdd 0.5 0 1");
    CHECK(vars.find("modeladd") && vars.find("modeladd")->args.size() == 3 && vars.find("modeladd")->args[0] == "0.5");
    vars.run("ModelAdd 1");
    CHECK(vars.find("modeladd")->args.empty());
}

// Bindings written by Input::configLines read back to the same bindings.
static void testInputConfigLines()
{
    shogo::ConsoleVars vars;
    shogo::Input input;
    vars.commands = [&](const std::vector<std::string> &a) { return input.command(a); };
    vars.run("AddAction Fire 1; AddAction Jump 2; AddAction Axis1 -1");
    vars.run("enabledevice \"##keyboard\"; rangebind \"##keyboard\" \"##57\" 0 0 \"Jump\" 0 0 \"Fire\"");
    vars.run("rangebind \"##mouse\" \"Button 0\" 0 0 \"Fire\"; rangebind \"##mouse\" \"X Axis\" 0 0 \"Axis1\"");
    vars.run("scale \"##mouse\" \"X Axis\" 0.004625; rangebind \"##joystick 1\" \"Button 2\" 0 0 \"Jump\"");
    vars.run("rangebind \"##keyboard\" \"1\" 0 0 \"Fire\"; rangebind \"##keyboard\" \"1\" 0 0 \"Jump\"; rangebind \"\" \"2\" 0 0 \"Jump\"");
    std::string lines = input.configLines();
    // Key names are bound (and written) by scan code; the last rangebind wins.
    CHECK(lines.find("rangebind \"##keyboard\" \"##2\" 0.000000 0.000000 \"Jump\"\n") != std::string::npos);
    CHECK(lines.find("rangebind \"\"") == std::string::npos);
    CHECK(lines.find("AddAction Fire 1\n") != std::string::npos);
    CHECK(lines.find("rangebind \"##keyboard\" \"##57\" 0.000000 0.000000 \"Jump\" 0.000000 0.000000 \"Fire\"") != std::string::npos);
    CHECK(lines.find("scale \"##mouse\" \"X Axis\" 0.004625") != std::string::npos);
    CHECK(lines.find("rangebind \"##joystick 1\" \"Button 2\"") != std::string::npos);

    shogo::ConsoleVars vars2;
    shogo::Input input2;
    vars2.commands = [&](const std::vector<std::string> &a) { return input2.command(a); };
    size_t at = 0;
    while (at < lines.size()) {
        size_t end = lines.find('\n', at);
        vars2.run(lines.substr(at, end - at));
        at = end + 1;
    }
    CHECK(input2.configLines() == lines);
    CHECK(input2.bindingCount() == input.bindingCount() && input.bindingCount() == 5);

    // What the controls menus see.
    CHECK(shogo::Input::keyName(57) == "Space" && shogo::Input::keyCode("space") == 57 && shogo::Input::keyCode("Nope") == 0);
    std::vector<shogo::Input::Trigger> keys = input.triggers(shogo::Input::Keyboard);
    CHECK(keys.size() == 2 && keys[0].name == "Space" && keys[0].actions.size() == 2 && keys[0].actions[0].second == "Jump");
    std::vector<shogo::Input::Trigger> mouse = input.triggers(shogo::Input::Mouse);
    CHECK(mouse.size() == 2 && mouse[0].name == "Left Button" && mouse[1].name == "X Axis" && std::fabs(mouse[1].scale - 0.004625f) < 1e-6f);

    // Rebinding by name, as the keyboard menu does.
    vars.run("rangebind \"##keyboard\" \"Space\" 0 0 \"\"; rangebind \"##keyboard\" \"Up\" 0 0 \"Jump\"");
    keys = input.triggers(shogo::Input::Keyboard);
    CHECK(keys.size() == 2 && keys[1].name == "Up" && keys[1].code == 0xC8);

    // Mouse buttons by name, as the keyboard menu binds them.
    vars.run("rangebind \"##mouse\" \"Right Button\" 0 0 \"Jump\"");
    mouse = input.triggers(shogo::Input::Mouse);
    CHECK(mouse.size() == 3 && mouse[2].name == "Right Button" && !mouse[2].axis && mouse[2].code == 1);

    // Tracking: key and button presses only while tracking.
    input.keyDown(0x1E);
    input.startTrack(true, false, false);
    input.keyDown(0x1E);
    input.mouseButton(1, true);
    std::vector<shogo::Input::Tracked> t = input.takeTracked();
    CHECK(t.size() == 1 && t[0].device == shogo::Input::Keyboard && t[0].code == 0x1E);
    input.endTrack();
    input.keyDown(0x1F);
    CHECK(input.takeTracked().empty());

    // The wheel as two buttons: each notch presses one for a frame, with a
    // frame up between notches; the menu can bind them by name.
    vars.run("rangebind \"##mouse\" \"Wheel Up\" 0 0 \"Fire\"; rangebind \"##mouse\" \"Wheel Down\" 0 0 \"Jump\"");
    input.keyUp(0x1E);
    input.keyUp(0x1F);
    input.mouseButton(1, false);
    input.mouseWheel(2);
    input.mouseWheel(-0.6f);  // a trackpad's fractions add up
    input.mouseWheel(-0.6f);
    std::string seq;
    for (int f = 0; f < 5; ++f) {
        input.step();
        seq += input.isCommandOn(1) ? 'F' : '.';
        seq += input.isCommandOn(2) ? 'J' : '.';
    }
    CHECK(seq == "FJ..F.....");
    input.startTrack(false, true, false);
    input.mouseWheel(-1);
    t = input.takeTracked();
    CHECK(t.size() == 1 && t[0].device == shogo::Input::Mouse && t[0].code == shogo::Input::kWheelDown &&
          shogo::Input::mouseObjectName(false, t[0].code) == "Wheel Down");
    input.endTrack();
}

// A gamepad: commands while playing, keys in menus, and no button doing both.
static void testGamepad()
{
    using namespace shogo;
    Gamepad pad;
    PadState s;
    auto has = [](const Gamepad::Output &o, const char *name) {
        return std::any_of(o.commands.begin(), o.commands.end(), [&](const char *c) { return !strcmp(c, name); });
    };
    using Buttons = std::vector<int>;
    using Keys = std::vector<std::pair<int, int>>;
    // In a menu: A is Enter; held on into the game, it doesn't jump.
    s.button[PadA] = true;
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys == (Keys{{0x0D, 1}}));
    Gamepad::Output o = pad.update(s, PadMode::Play, 0.02);
    CHECK(o.keys.empty() && o.buttons.empty());
    s.button[PadA] = false;
    CHECK(pad.update(s, PadMode::Play, 0.02).keys == (Keys{{0x0D, 0}}));
    s.button[PadA] = true;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(o.keys.empty() && o.commands.empty() && o.buttons == Buttons{PadA});
    // A jump held into a menu isn't Enter there.
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys.empty() && pad.update(s, PadMode::Menus, 0.02).buttons.empty());
    s = {};
    pad.update(s, PadMode::Play, 0.02);
    // The stick: a little walks, all the way runs, diagonals are two commands.
    s.leftY = -0.5f;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(has(o, "Forward") && has(o, "Speed") && o.commands.size() == 2);
    s.leftY = -0.8f, s.leftX = 0.8f;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(has(o, "Forward") && has(o, "StrafeRight") && !has(o, "Speed"));
    // Still pushed as a menu opens, it moves nothing there until let go.
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys.empty());
    s = {};
    pad.update(s, PadMode::Menus, 0.02);
    s.leftY = 0.9f;
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys == (Keys{{0x28, 1}}));
    int repeats = 0;
    for (int i = 0; i < 50; ++i)
        for (auto k : pad.update(s, PadMode::Menus, 0.02).keys) repeats += k == std::make_pair(0x28, 2);
    CHECK(repeats >= 6 && repeats <= 8);  // a second: 0.4 s, then every 0.09 s
    s = {};
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys == (Keys{{0x28, 0}}));
    // Dead zones: none unless asked for, each stick its own, and what's left
    // of its way still goes from nothing to all of it.
    s.leftY = -0.02f, s.rightX = 0.02f;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(has(o, "Forward") && has(o, "Speed") && o.yaw > 0);
    o = pad.update(s, PadMode::Play, 0.02, 1, 0.1f, 0);
    CHECK(o.commands.empty() && o.yaw > 0);
    o = pad.update(s, PadMode::Play, 0.02, 1, 0, 0.1f);
    CHECK(has(o, "Forward") && o.yaw == 0);
    s = {};
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(o.commands.empty() && o.yaw == 0 && o.pitch == 0);
    // Walking: as fast as it's pushed, all of it from nine tenths on, and
    // exactly where it points.
    s.leftY = -0.45f;
    CHECK(std::fabs(pad.update(s, PadMode::Play, 0.02).forward - 0.5f) < 0.001f);
    s.leftY = -0.9f;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(o.forward == 1 && std::fabs(o.right) < 1e-6f && !has(o, "Speed"));
    CHECK(pad.update(s, PadMode::Play, 0.02, 1, 0.5f, 0).forward == 1);
    s.leftX = 0.3f, s.leftY = 0.9f;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(std::fabs(std::hypot(o.forward, o.right) - 1) < 0.001f && std::fabs(o.right / o.forward + 1 / 3.0f) < 0.001f);
    CHECK(pad.update(s, PadMode::Menus, 0.02).forward == 0);
    s = {};
    pad.update(s, PadMode::Menus, 0.02);
    s.leftY = -0.75f, s.rightX = 1;
    CHECK(!has(pad.update(s, PadMode::Play, 0.02), "Speed") && has(pad.update(s, PadMode::Play, 0.02, 1, 0.5f, 0), "Speed"));
    CHECK(pad.update(s, PadMode::Play, 0.02).yaw == pad.update(s, PadMode::Play, 0.02, 1, 0, 0.5f).yaw);
    s = {};
    // Looking: the same turn at any frame rate.
    s.rightX = 1;
    float at50 = 0, at100 = 0;
    for (int i = 0; i < 50; ++i) at50 += pad.update(s, PadMode::Play, 0.02).yaw;
    for (int i = 0; i < 100; ++i) at100 += pad.update(s, PadMode::Play, 0.01).yaw;
    CHECK(at50 > 3 && std::fabs(at50 - at100) < 0.01f);

    // Start is Escape everywhere, and B its own key: in a cutscene it mustn't
    // open the menu.
    s = {};
    pad.update(s, PadMode::Play, 0.02);
    s.button[PadStart] = true;
    o = pad.update(s, PadMode::Play, 0.02);
    CHECK(o.keys == (Keys{{0x1B, 1}}) && o.buttons.empty());
    s = {};
    pad.update(s, PadMode::Menus, 0.02);
    s.button[PadB] = true;
    CHECK(pad.update(s, PadMode::Menus, 0.02).keys == (Keys{{0xC4, 1}}));
    // Waiting for a button to bind: the one pressed next, which does nothing
    // else, however long it's held; not the A that chose the action.
    s = {};
    s.button[PadA] = true;
    pad.update(s, PadMode::Menus, 0.02);
    CHECK(pad.update(s, PadMode::Bind, 0.02).pressed.empty());
    s = {};
    pad.update(s, PadMode::Bind, 0.02);
    s.button[PadDown] = true;
    o = pad.update(s, PadMode::Bind, 0.02);
    CHECK(o.pressed == Buttons{PadDown} && o.keys.empty());
    for (int i = 0; i < 50; ++i) CHECK(pad.update(s, PadMode::Menus, 0.02).keys.empty());
    s = {};
    pad.update(s, PadMode::Bind, 0.02);
    s.button[PadStart] = true;
    o = pad.update(s, PadMode::Bind, 0.02);
    CHECK(o.pressed.empty() && o.keys == (Keys{{0x1B, 1}}));

    // The weapon wheel's stick: in use as the wheel opens, it chooses nothing
    // until it moves, and it's taken from the game until it's let go.
    WheelStick wheel;
    float x = 0, y = 0;
    s = {};
    s.rightX = 0.9f, s.leftY = -1;
    CHECK(!wheel.update(s, false, false, 0.02, &x, &y) && s.rightX == 0.9f);
    for (int i = 0; i < 20; ++i) wheel.update(s, false, false, 0.02, &x, &y);
    CHECK(!wheel.update(s, false, true, 0.02, &x, &y) && s.rightX == 0 && s.leftY == -1);
    s.rightX = 0.9f;
    CHECK(!wheel.update(s, false, true, 0.02, &x, &y));
    s.rightX = 0, s.rightY = 0.9f;
    CHECK(wheel.update(s, false, true, 0.02, &x, &y) && x == 0 && y == 0.9f && s.rightY == 0);
    s.rightY = 0.9f;
    CHECK(!wheel.update(s, false, false, 0.02, &x, &y) && s.rightY == 0);  // closed, still pushed
    s.rightY = 0.1f;
    CHECK(!wheel.update(s, false, false, 0.02, &x, &y));
    s.rightY = 0.9f;
    CHECK(!wheel.update(s, false, false, 0.02, &x, &y) && s.rightY == 0.9f);  // the camera's again
    // Pushed along with the button, it chooses at once.
    WheelStick quick;
    s = {};
    s.rightX = 0.9f;
    CHECK(!quick.update(s, false, false, 0.02, &x, &y) && quick.update(s, false, true, 0.02, &x, &y));

    for (int i = 0; i < PadButtonCount; ++i) CHECK(padButton(padButtonName(i)) == i);
    CHECK(padButton("d-pad up") == PadUp && padButton("Nope") == -1);

    // Buttons are bound like keys, and written back.
    Input input;
    input.command({"AddAction", "Forward", "0"});
    input.command({"AddAction", "Jump", "6"});
    input.command({"AddAction", "Fire", "8"});
    input.command({"rangebind", "##gamepad", "l1", "0", "0", "Jump"});
    CHECK(input.configLines().find("rangebind \"##gamepad\" \"L1\" 0.000000 0.000000 \"Jump\"\n") != std::string::npos);
    input.padHeld({PadLB}, {"Forward", "NoSuchAction"});
    CHECK(input.isCommandOn(6) && input.isCommandOn(0) && !input.isCommandOn(8));
    CHECK(input.activeCommands() == (std::vector<int>{6, 0}));
    CHECK(input.triggers(Input::Keyboard).empty() && input.triggers(Input::Pad).size() == 1 && input.triggers(Input::Pad)[0].name == "L1");
    // The defaults replace what was bound; actions the config lacks are left out.
    input.command({"GamepadDefaults"});
    CHECK(!input.isCommandOn(6) && input.triggers(Input::Pad).size() == 2);
    input.padHeld({PadA, PadRT}, {});
    CHECK(input.isCommandOn(6) && input.isCommandOn(8));
    // Set up again, bindings stay as the player left them, unless they're just
    // an earlier version's.
    input.command({"rangebind", "##gamepad", "Y", "0", "0", "Fire"});
    input.command({"GamepadSetUp"});
    CHECK(input.triggers(Input::Pad).size() == 3);
    {
        Input old;
        const char *names[] = {"Jump", "Duck", "DoubleJump", "VehicleModeToggle", "WeaponWheel", "NextWeapon", "Zoom", "Fire",
                               "Objectives", "ChaseView", "TractorBeam", "CursorTog", "QuickSave", "ShowOrdinance", "PrevWeapon", "QuickLoad"};
        const char *buttons[] = {"A", "B", "X", "Y", "L1", "R1", "L2", "R2", "View", "R3", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right"};
        for (int i = 0; i < 16; ++i) old.command({"AddAction", names[i], std::to_string(i)});
        for (int i = 0; i < 14; ++i) old.command({"rangebind", "##gamepad", buttons[i], "0", "0", names[i]});
        old.command({"GamepadSetUp"});
        old.padHeld({PadDown}, {});
        CHECK(old.isCommandOn(5) && !old.isCommandOn(11));
        // Quick load waits for its button to be held.
        for (int i = 0; i < 20; ++i) old.padHeld({PadRight}, {}, 0.02);
        CHECK(!old.isCommandOn(15));
        for (int i = 0; i < 10; ++i) old.padHeld({PadRight}, {}, 0.02);
        CHECK(old.isCommandOn(15));
        old.padHeld({}, {}, 0.02);
        old.padHeld({PadRight}, {}, 0.02);
        CHECK(!old.isCommandOn(15));
    }
    input.startTrack(false, false, true);
    input.keyDown(57);
    input.padPressed(PadY);
    std::vector<Input::Tracked> tracked = input.takeTracked();
    CHECK(tracked.size() == 1 && tracked[0].device == Input::Pad && tracked[0].code == PadY);
    input.endTrack();
    CHECK(!input.tracking());
    input.keyUp(57);
    input.padHeld({PadA}, {});
    input.look(0.5f, -0.25f);
    float off[3];
    input.axisOffsets(off);
    CHECK(off[0] == 0.5f && off[1] == -0.25f);
    input.axisOffsets(off);
    CHECK(off[0] == 0 && off[1] == 0);
    // A mouse (a Steam Deck's gyroscope) and the stick at once: both count.
    input.command({"AddAction", "Axis1", "-1"});
    input.command({"rangebind", "##mouse", "X Axis", "0", "0", "Axis1"});
    input.command({"scale", "##mouse", "X Axis", "0.5"});
    for (int i = 0; i < 16; ++i) input.mouseMotion(0.25f, 0);
    input.look(0.5f, 0);
    input.axisOffsets(off);
    CHECK(off[0] == 2.5f);
    input.enabled = false;
    CHECK(!input.isCommandOn(6) && input.activeCommands().empty());
}

static bool near(const DVector &a, float x, float y, float z) { return std::fabs(a.x - x) + std::fabs(a.y - y) + std::fabs(a.z - z) < 1e-4f; }

static void testRotations()
{
    // Basis vectors must match the world renderer's Euler convention.
    float p = 0.3f, y = 1.1f;
    DVector u, r, f;
    shogo::quatVectors(shogo::quatEuler(p, y, 0), &u, &r, &f);
    CHECK(near(r, std::cos(y), 0, -std::sin(y)));
    CHECK(near(u, std::sin(y) * std::sin(p), std::cos(p), std::cos(y) * std::sin(p)));
    CHECK(near(f, std::sin(y) * std::cos(p), -std::sin(p), std::cos(y) * std::cos(p)));
    // AlignRotation round trip.
    DRotation q;
    shogo::alignRotation(&q, &f, &u);
    DVector u2, r2, f2;
    shogo::quatVectors(q, &u2, &r2, &f2);
    CHECK(near(f2, f.x, f.y, f.z) && near(u2, u.x, u.y, u.z));
}

static void testMessages()
{
    ClientDE *client = shogo_create_stub_client();
    shogo::installMessageAPI(client, nullptr, nullptr, nullptr);
    auto *m = new shogo::Message;
    HMESSAGEWRITE w = shogo::toWriteHandle(m);
    DVector v(1, 2, 3);
    client->WriteToMessageFloat(w, 2.5f);
    client->WriteToMessageString(w, const_cast<char *>("hello"));
    client->WriteToMessageVector(w, &v);
    m->pos = 0;
    HMESSAGEREAD rd = shogo::toReadHandle(m);
    CHECK(client->ReadFromMessageFloat(rd) == 2.5f);
    CHECK(!strcmp(client->ReadFromMessageString(rd), "hello"));
    DVector v2;
    client->ReadFromMessageVector(rd, &v2);
    CHECK(near(v2, 1, 2, 3));
    delete m;

    // A null HSTRING is saved as "". Read back from a saved game it is null
    // again (a Prop with no DestroyedModels must still be removed when it is
    // destroyed after a load); in any other message it is an empty string.
    shogo::EngineStrings strings(nullptr, "client");
    shogo::installMessageAPI(client, &strings, nullptr, nullptr);
    for (bool load : {false, true}) {
        shogo::Message s;
        s.emptyHStringIsNull = load;
        HSTRING named = strings.create("wreck.abc");
        client->WriteToMessageHString(shogo::toWriteHandle(&s), nullptr);
        client->WriteToMessageHString(shogo::toWriteHandle(&s), named);
        strings.free(named);
        s.pos = 0;
        HSTRING none = client->ReadFromMessageHString(shogo::toReadHandle(&s));
        HSTRING back = client->ReadFromMessageHString(shogo::toReadHandle(&s));
        CHECK(load ? none == nullptr : (none && !strings.data(none)[0]));
        CHECK(back && !strcmp(strings.data(back), "wreck.abc"));
        if (none) strings.free(none);
        strings.free(back);
        s.magic = 0;
    }
    shogo::installMessageAPI(client, nullptr, nullptr, nullptr);
}

static std::vector<uint8_t> readFile(const std::string &path)
{
    std::vector<uint8_t> out;
    if (FILE *f = fopen(path.c_str(), "rb")) {
        uint8_t buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
        fclose(f);
    }
    return out;
}

// A Steam game folder (made up here, with stand-in files): Steam's own files
// are left out, the player's saves and configs go to their own folder and
// survive a second import, and an unfinished SteamCMD download, a folder
// above the game (no searching) or a folder without Shogo is refused.
static void testSteamFolderImport()
{
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / ("shogo-steam-test-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::path steam = root / "library" / "steamapps" / "common" / "Shogo", game = root / "Games" / "Shogo",
             player = root / "Player";
    auto write = [](const fs::path &p, const std::string &s) {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << s;
    };
    auto read = [](const fs::path &p) {
        std::ifstream in(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    write(steam / "SHOGO.REZ", "rez");
    write(steam / "SOUND.REZ", "sound");
    write(steam / "autoexec.cfg", "\"FarZ\" \"100000\"\n");
    write(steam / "Save" / "save.txt", "steam");
    write(steam / "Music" / "Akuma" / "a1.sec", "music");
    write(steam / "InstallScript.vdf", "vdf");
    write(steam / "steamapps" / "appmanifest_610860.acf", "\"AppState\"\n{\n\t\"StateFlags\"\t\t\"4\"\n}\n");
    std::string err;
    CHECK(!shogo::importFromGameFolder((root / "library").string(), game.string(), player.string(), nullptr, &err));
    CHECK(err.find("SHOGO.REZ") != std::string::npos && !shogo::hasGameData(game.string()));
    err.clear();
    CHECK(shogo::importFromGameFolder(steam.string(), game.string(), player.string(), nullptr, &err));
    CHECK(err.empty() && shogo::hasGameData(game.string()));
    CHECK(read(game / "Music" / "Akuma" / "a1.sec") == "music");
    CHECK(!fs::exists(game / "InstallScript.vdf") && !fs::exists(game / "steamapps"));
    CHECK(!fs::exists(game / "autoexec.cfg") && !fs::exists(game / "Save"));  // the player's, in their folder
    CHECK(read(player / "autoexec.cfg").find("WASD") != std::string::npos);  // the port's bindings, added once
    CHECK(read(player / "Save" / "save.txt") == "steam");
    write(player / "autoexec.cfg", "mine");
    write(player / "Save" / "save.txt", "my save");
    write(steam / "SHOGO.REZ", "rez 2");
    CHECK(shogo::importFromGameFolder(steam.string(), game.string(), player.string(), nullptr, &err));
    CHECK(read(player / "autoexec.cfg") == "mine" && read(player / "Save" / "save.txt") == "my save");
    CHECK(read(game / "SHOGO.REZ") == "rez 2");
    // Uninstalling removes the game data only; a folder with saves in it is refused.
    write(root / "Games" / "Other" / "keep.txt", "other game");
    CHECK(shogo::uninstallGame(game.string(), &err));
    CHECK(!fs::exists(game) && read(root / "Games" / "Other" / "keep.txt") == "other game");
    CHECK(read(player / "autoexec.cfg") == "mine" && read(player / "Save" / "save.txt") == "my save");
    CHECK(shogo::uninstallGame(game.string(), &err));  // nothing left: nothing to do
    err.clear();
    CHECK(!shogo::uninstallGame((root / "Games" / "Other").string(), &err) && !err.empty());
    fs::path selfContained = root / "Whole";  // the command line's --import: one folder for everything
    CHECK(shogo::importFromGameFolder(steam.string(), selfContained.string(), selfContained.string(), nullptr, &err));
    CHECK(read(selfContained / "Save" / "save.txt") == "steam");
    err.clear();
    CHECK(!shogo::uninstallGame(selfContained.string(), &err) && err.find("saves") != std::string::npos);
    CHECK(fs::exists(selfContained / "SHOGO.REZ"));
    // The folder it imports into, an unfinished download, and no Shogo at all.
    err.clear();
    CHECK(!shogo::importFromGameFolder(selfContained.string(), selfContained.string(), player.string(), nullptr, &err) &&
          !err.empty());
    write(steam / "steamapps" / "appmanifest_610860.acf", "\"AppState\"\n{\n\t\"StateFlags\"\t\t\"1026\"\n}\n");
    err.clear();
    CHECK(!shogo::importFromGameFolder(steam.string(), (root / "Other").string(), player.string(), nullptr, &err));
    CHECK(err.find("hasn't finished") != std::string::npos);
    err.clear();
    CHECK(!shogo::importFromGameFolder(root.string() + "/nothing", (root / "Other").string(), player.string(), nullptr,
                                       &err) &&
          !err.empty());
    fs::remove_all(root);
}

// Linux: Shogo where Steam put it, whatever the case of its files' names, and
// GOG's installer among the downloads.
static void testFindGame()
{
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / ("shogo-find-test-" + std::to_string(getpid()));
    fs::remove_all(root);
    auto write = [](const fs::path &p, const std::string &s) {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << s;
    };
    fs::path steam = root / ".local/share/Steam/steamapps", card = root / "card/steamapps", game = card / "common/Shogo MAD";
    std::string err;
    CHECK(shogo::findSteamGame(root.string(), &err).empty() && err.empty());
    write(steam / "libraryfolders.vdf", "\"libraryfolders\"\n{\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + (root / "card").string() + "\"\n\t}\n}\n");
    write(card / "appmanifest_610860.acf", "\"AppState\"\n{\n\t\"StateFlags\"\t\t\"1026\"\n\t\"installdir\"\t\t\"Shogo MAD\"\n}\n");
    write(game / "Shogo.rez", "rez");
    write(game / "Sound.rez", "sound");
    CHECK(shogo::findSteamGame(root.string(), &err).empty() && err.find("hasn't finished") != std::string::npos);
    write(card / "appmanifest_610860.acf", "\"AppState\"\n{\n\t\"StateFlags\"\t\t\"4\"\n\t\"installdir\"\t\t\"Shogo MAD\"\n}\n");
    err.clear();
    CHECK(shogo::findSteamGame(root.string(), &err) == game.string());
    CHECK(shogo::importFromGameFolder(game.string(), (root / "Game").string(), (root / "Player").string(), nullptr, &err));
    CHECK(shogo::hasGameData((root / "Game").string()));

    CHECK(shogo::findGogInstaller({(root / "Downloads").string()}).empty());
    write(root / "Downloads/setup_shogo_notes.txt", "x");
    write(root / "Downloads/Setup_Shogo_-_mobile_armor_division_2.2.exe", "x");
    CHECK(shogo::findGogInstaller({root.string(), (root / "Downloads").string()}) ==
          (root / "Downloads/Setup_Shogo_-_mobile_armor_division_2.2.exe").string());
    fs::remove_all(root);
}

// An import by an older version, game data and player's files together in
// Application Support: the game data moves to ~/Games, the saves and
// settings stay. And the game's own paths to them lead to the player's folder.
static void testOldGameDataMove()
{
    namespace fs = std::filesystem;
    fs::path root = fs::temp_directory_path() / ("shogo-move-test-" + std::to_string(getpid()));
    fs::remove_all(root);
    std::string oldHome = getenv("HOME") ? getenv("HOME") : "";
    setenv("HOME", root.c_str(), 1);
#ifdef __APPLE__
    const fs::path player = root / "Library" / "Application Support" / "Shogo Recomp" / "Game";
#else
    const std::string oldData = getenv("XDG_DATA_HOME") ? getenv("XDG_DATA_HOME") : "";
    setenv("XDG_DATA_HOME", (root / "data").c_str(), 1);
    CHECK(shogo::playerDataDir() == (root / "data" / "shogo-recomp" / "Game").string());
    unsetenv("XDG_DATA_HOME");
    const fs::path player = root / ".local" / "share" / "shogo-recomp" / "Game";
#endif
    fs::path old = shogo::playerDataDir(), game = shogo::defaultGameDataDir();
    CHECK(old == player && game == root / "Games" / "Shogo");
    auto write = [](const fs::path &p, const std::string &s) {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << s;
    };
    std::string err;
    CHECK(shogo::moveOldGameData(game.string(), &err) && !fs::exists(game));  // nothing to move
    write(old / "SHOGO.REZ", "rez");
    write(old / "SOUND.REZ", "sound");
    write(old / "Music" / "a1.sec", "music");
    write(old / ".shogo-import", "imported");
    write(old / "AutoExec.cfg", "mine");
    write(old / "Save" / "Quick.sav", "my save");
    write(old / "Save" / "Save21.ini", "[Shogo]");
    CHECK(shogo::moveOldGameData(game.string(), &err));
    CHECK(shogo::hasGameData(game.string()) && fs::exists(game / "Music" / "a1.sec"));
    CHECK(!fs::exists(old / "SHOGO.REZ") && !fs::exists(old / ".shogo-import") && !fs::exists(game / "Save"));
    CHECK(fs::exists(old / "AutoExec.cfg") && fs::exists(old / "Save" / "Quick.sav") && fs::exists(old / "Save" / "Save21.ini"));
    CHECK(shogo::moveOldGameData(game.string(), &err));  // done already

    char p[1024];
    shogo_native_path("Save\\Quick.sav", p, sizeof p);
    CHECK(std::string(p) == "Save/Quick.sav");  // no player folder: the game folder
    setenv("SHOGO_PLAYER_DIR", old.c_str(), 1);
    shogo_native_path("Save\\Quick.sav", p, sizeof p);
    CHECK(std::string(p) == (old / "Save" / "Quick.sav").string());
    shogo_native_path("autoexec.cfg", p, sizeof p);
    CHECK(fs::equivalent(p, old / "AutoExec.cfg"));  // whichever case the file system wants
    shogo_native_path("Saved\\x", p, sizeof p);
    CHECK(std::string(p) == "Saved/x");
    shogo_native_path("Worlds\\save", p, sizeof p);
    CHECK(std::string(p) == "Worlds/save");
    shogo_native_path("intro.smk", p, sizeof p);
    CHECK(std::string(p) == "intro.smk");
    CHECK(shogo::savePath("Save\\Kpalv.sav") == (old / "Save" / "Kpalv.sav").string());
    unsetenv("SHOGO_PLAYER_DIR");
    setenv("HOME", oldHome.c_str(), 1);
#ifndef __APPLE__
    if (!oldData.empty()) setenv("XDG_DATA_HOME", oldData.c_str(), 1);
#endif
    fs::remove_all(root);
}

// GOG's installer (SHOGO_INSTALLER): the file list, a file's parts, and the
// filtered executables (their SHA-1 is checked after the filter is undone).
static void testInstaller(const std::string &installer, const char *gameData)
{
    shogo::InnoSetup setup;
    std::string err;
    CHECK(setup.open(installer, &err));
    if (!err.empty()) printf("  %s\n", err.c_str());
    CHECK(setup.appName() == "Shogo - Mobile Armor Division");
    std::vector<shogo::GogFile> files = shogo::gogFiles(setup, &err);
    CHECK(files.size() > 300);
    const shogo::GogFile *rez = nullptr, *autoexec = nullptr;
    for (const shogo::GogFile &f : files) {
        if (f.path == "SHOGO.REZ") rez = &f;
        if (f.path == "__support/app/autoexec.cfg") autoexec = &f;
    }
    CHECK(rez && rez->parts.size() == 24 && rez->size > 200u * 1024 * 1024);
    CHECK(autoexec != nullptr);
    int filtered = 0;
    for (uint32_t i = 0; i < setup.data().size(); ++i)
        if (setup.data()[i].callFilter) {
            ++filtered;
            CHECK(setup.read(i, [](const uint8_t *, size_t) { return true; }, &err));
        }
    CHECK(filtered > 0);
    if (autoexec && gameData) {
        std::string out = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp/") + "/shogo-test-autoexec.cfg";
        CHECK(shogo::extractGogFile(setup, *autoexec, out, nullptr, &err));
        // gamedata/ from innoextract keeps it under __support/app; our import copies it up.
        std::vector<uint8_t> a = readFile(out), b = readFile(std::string(gameData) + "/__support/app/autoexec.cfg");
        if (b.empty()) b = readFile(std::string(gameData) + "/autoexec.cfg");
        CHECK(!a.empty() && a == b);
        remove(out.c_str());
    }
    // GOG's icon (the Dock icon) decodes at its largest size, with alpha.
    if (gameData) {
        std::vector<uint8_t> ico = readFile(std::string(gameData) + "/goggame-1207658659.ico");
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
        CHECK(!ico.empty() && shogo::decodeImageRGBA(ico, w, h, rgba) && w == 256 && h == 256);
        CHECK(!rgba.empty() && rgba[3] == 0 && rgba[(128 * 256 + 128) * 4 + 3] == 255);  // round: clear corner, solid centre
    }
    // Something that isn't an installer is refused with a reason.
    shogo::InnoSetup notOne;
    err.clear();
    CHECK(!notOne.open(gameData ? std::string(gameData) + "/console.pcx" : "/etc/hosts", &err) && !err.empty());
}

// A small square facing the player must stay square at the crosshair.
// Measure both dimensions in rendered pixels, including at steep pitch.
static void testTripleProportions()
{
    using namespace shogo;
    WorldRenderer renderer;
    for (float pitch : {0.0f, -0.17f, 0.17f, -0.5f, 0.5f, -0.79f, 0.79f, -1.47f, 1.47f}) {
        Camera cam;
        cam.pitch = pitch;
        cam.surround = true;
        const auto b = viewBasis(cam);
        DrawPoly square{};
        constexpr float corners[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
        for (auto [x, y] : corners) {
            Vec3 pos{x, 10 * b.forward.y + y * b.up.y, 10 * b.forward.z + y * b.up.z};
            square.verts.push_back({pos, 0, 0, 1, 1, 1});
        }
        renderer.addDynamic(square, false);
        Surface dst(640, 360);
        renderer.render(dst, cam);
        int width = 0, height = 0;
        for (int x = 0; x < dst.width; ++x) width += (dst.row(180)[x] & 0xFFFFFF) != 0;
        for (int y = 0; y < dst.height; ++y) height += (dst.row(y)[320] & 0xFFFFFF) != 0;
        CHECK(width >= 59 && width <= 64);
        CHECK(std::abs(height - width) <= 3);
    }
}

static void testEnemySettings()
{
    namespace ai = shogo::enemy;
    int vars[] = {ai::Classic, 50, 250, 225, 75, 1};
    auto get = [&] { return ai::settings([&](ai::Setting k) { return ai::value(k, vars[k]); }); };
    auto classic = get();
    CHECK(!classic.latest && classic.spread == 100 && classic.damage == 100 && classic.critical);
    vars[ai::Preset] = ai::Balanced;
    auto balanced = get();
    CHECK(balanced.earliest == 300 && balanced.latest == 600);
    CHECK(balanced.spread == 150 && balanced.damage == 100 && !balanced.critical);
    vars[ai::Preset] = ai::Custom;
    auto custom = get();
    CHECK(custom.earliest == 50 && custom.latest == 250);
    CHECK(custom.spread == 225 && custom.damage == 75 && custom.critical);
    vars[ai::Earliest] = 300;
    CHECK(get().latest == 300);
    CHECK(ai::value(ai::Preset, 99) == ai::Balanced);
    CHECK(ai::value(ai::Spread, 119) == 125);

    ai::Reaction reaction;
    int rolls = 0;
    auto roll = [&](int low, int high) {
        CHECK(low == 300 && high == 600);
        ++rolls;
        return 400;
    };
    CHECK(!reaction.waiting(classic, 1, true, roll));
    CHECK(reaction.waiting(balanced, 1, false, roll));
    CHECK(rolls == 0);
    CHECK(reaction.waiting(balanced, 2, true, roll));
    CHECK(reaction.waiting(balanced, 2.3f, true, roll));
    CHECK(!reaction.waiting(balanced, 2.5f, true, roll));
    CHECK(!reaction.waiting(balanced, 2.6f, false, roll));
    CHECK(!reaction.waiting(balanced, 2.7f, true, roll));
    CHECK(rolls == 1);
    CHECK(reaction.waiting(balanced, 3.4f, false, roll));
    CHECK(reaction.waiting(balanced, 3.5f, true, roll));
    CHECK(rolls == 2);
}

static void testTripleDisplay()
{
    using namespace shogo;
    std::array<DisplayBounds, 3> screens{{{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}, {-1920, 0, 1920, 1080}}};
    auto span = tripleSpan(screens);
    CHECK(span && span->x == -1920 && span->w == 5760 && span->h == 1080);
    for (auto field : {&DisplayBounds::x, &DisplayBounds::y, &DisplayBounds::w, &DisplayBounds::h}) {
        auto bad = screens;
        bad[1].*field += 1;
        CHECK(!tripleSpan(bad));
    }
    Camera cam;
    cam.yaw = 0.7f;
    for (float pitch : {-1.47f, -1.2f, -0.83f, -0.3f, -0.175f, -0.174f, -0.1f, 0.0f,
                        0.1f, 0.174f, 0.175f, 0.3f, 0.83f, 1.2f, 1.47f}) {
        cam.hasBasis = false;
        cam.pitch = pitch;
        cam.roll = pitch == 0 ? 0 : 0.1f;
        const auto basis = viewBasis(cam);
        cam.hasBasis = true;
        cam.right = basis.right;
        cam.forward = basis.forward;
        cam.up = basis.up;
        for (float fov : {0.45f, 1.5707963f, 1.8f}) {
            cam.fovX = fov;
            cam.surround = true;
            cam.tripleFovDegrees = kTripleMin;
            const Camera flat = panelCamera(cam, 0);
            const float t = std::tan(flat.fovX * 0.5f);
            for (int side : {-1, 0, 1}) {
                const Camera panel = panelCamera(cam, side);
                CHECK(panel.fovX == flat.fovX);
                const auto view = viewBasis(panel);
                // Every column must equal the same column of one wide
                // camera, including at both shared edges and at full pitch.
                for (float u : {-1.0f, 0.0f, 1.0f}) {
                    for (float v : {-0.5625f, 0.0f, 0.5625f}) {
                        for (auto axis : {&Vec3::x, &Vec3::y, &Vec3::z}) {
                            float ray = view.forward.*axis + (panel.shiftX + u * t) * (view.right.*axis)
                                        + v * t * (view.up.*axis);
                            float wide = basis.forward.*axis + (2 * side + u) * t * (basis.right.*axis)
                                         + v * t * (basis.up.*axis);
                            CHECK(std::fabs(ray - wide) < 0.00001f);
                        }
                    }
                }
            }
            for (int degrees = kTripleMin; degrees <= kTripleMax; degrees += kTripleStep) {
                cam.tripleFovDegrees = degrees;
                const auto centre = panelCamera(cam, 0);
                CHECK(centre.fovX == flat.fovX && centre.shiftX == 0);
                for (int side : {-1, 1}) {
                    const auto panel = panelCamera(cam, side);
                    const auto view = viewBasis(panel);
                    const float width = std::tan(panel.fovX * 0.5f);
                    const float distance = t / width;
                    // The inside edge must coincide with the centre at every elevation.
                    for (float v : {-0.5625f, 0.0f, 0.5625f}) {
                        for (auto axis : {&Vec3::x, &Vec3::y, &Vec3::z}) {
                            float x = panel.shiftX - side * width;
                            float ray = view.forward.*axis + x * (view.right.*axis) + v * width * (view.up.*axis);
                            float edge = basis.forward.*axis + side * t * (basis.right.*axis) + v * t * (basis.up.*axis);
                            CHECK(std::fabs(ray * distance - edge) < 0.00001f);
                        }
                    }
                    if (fov == 1.5707963f) {
                        const auto dot = [](Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; };
                        float hinge = std::atan2(side * dot(view.forward, basis.right), dot(view.forward, basis.forward));
                        float outer = hinge + std::atan(side * panel.shiftX + width);
                        CHECK(std::fabs(2 * outer * 180 / 3.14159265f - degrees) < 0.5f);
                        if (degrees == kTripleDefault) CHECK(std::fabs(hinge - 0.34906585f) < 0.00001f);
                    }
                }
            }
        }
    }
    // The player's field of view: 90 is the game's own, a scope is untouched,
    // and vehicle mode (108) stays the wider one.
    {
        constexpr float degree = 3.14159265f / 180.0f;
        CHECK(fieldOfView(0) == 90 && fieldOfView(NAN) == 90 && fieldOfView(300) == 90);
        CHECK(fieldOfView(101) == 100 && fieldOfView(120) == 120);
        for (int d = kFovMin; d <= kFovMax; d += kFovStep) {
            CHECK(std::fabs(widenView(90 * degree, d) - d * degree) < 0.0001f);
            CHECK(widenView(10 * degree, d) == 10 * degree);
            CHECK(widenView(108 * degree, d) >= d * degree && widenView(108 * degree, d) <= 130.01f * degree);
            float last = 0;
            for (int f = 10; f <= 108; ++f) {
                const float wide = widenView(f * degree, d);
                CHECK((wide > last || wide > 129.99f * degree) && wide >= f * degree);
                last = wide;
            }
        }
    }
    struct Recorder : RenderBackend {
        int panel = 0, passes = 0;
        int draws[3]{};
        void begin(Surface &, const RenderFrame &f) override { panel = f.cam.panel; ++passes; }
        void draw(const std::vector<DrawPoly> &p, const DrawPass &) override { draws[panel + 1] += int(p.size()); }
        void clearDepth() override {}
        void screenAdd(const float *) override {}
        void end() override {}
    };
    WorldRenderer renderer;
    auto backend = std::make_unique<Recorder>();
    Recorder *r = backend.get();
    renderer.setBackend(std::move(backend));
    DrawPoly poly{};
    poly.verts.resize(3);
    renderer.addDynamic(poly, false);
    renderer.addDynamic(poly, true);
    Surface dst(800, 450);
    cam.surround = true;
    renderer.render(dst, cam);
    CHECK(r->passes == 3 && r->draws[0] == 1 && r->draws[1] == 2 && r->draws[2] == 1);
    cam.surround = false;
    renderer.render(dst, cam);
    CHECK(r->passes == 4 && r->panel == 0 && r->draws[1] == 2);
}

int main()
{
    testEnemySettings();
    testTripleDisplay();
    testTripleProportions();
    testFormatMessage();
    testFontDraw();
    testDigests();
    testPCX();
    testImageFiles();
    testPlayerFileCase();
    testBlits();
    testRefCounting();
    testParse();
    testConsoleVars();
    testInputConfigLines();
    testGamepad();
    testLift();
    testRestingTouches();
    testVolumesOff();
    testModelsSharingName();
    testRayHit();
    testPause();
    testRotations();
    testMessages();
    testCollision();
    testTouchForce();
    testModelAnimation();
    testPose();
    testParticles();
    testDynamicLights();
    testSound();
    testSteamFolderImport();
    testFindGame();
    testOldGameDataMove();
    if (const char *dir = getenv("SHOGO_DATA")) {
        printf("Game data tests using %s\n", dir);
        testGameData(dir);
    } else {
        printf("SHOGO_DATA not set: skipping game data tests\n");
    }
    if (const char *installer = getenv("SHOGO_INSTALLER"); installer && *installer) {
        printf("Installer tests using %s\n", installer);
        testInstaller(installer, getenv("SHOGO_DATA"));
    } else {
        printf("SHOGO_INSTALLER not set: skipping installer tests\n");
    }
    printf(g_failures ? "%d check(s) FAILED\n" : "All checks passed\n", g_failures);
    return g_failures ? 1 : 0;
}
