#include "engine/movement.h"

#include "engine/math3d.h"
#include "engine/model.h"
#include "engine/server.h"

#include <algorithm>
#include <strings.h>
#include <unordered_map>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace shogo {

namespace {

Vec3 v3(const DVector &v) { return {v.x, v.y, v.z}; }
DVector dv(const Vec3 &v) { return DVector(v.x, v.y, v.z); }
DRotation conj(const DRotation &q)
{
    DRotation r = q;
    r.m_Vec.x = -r.m_Vec.x;
    r.m_Vec.y = -r.m_Vec.y;
    r.m_Vec.z = -r.m_Vec.z;
    return r;
}

// How a world model's geometry (stored where it was built) is placed now:
// world = R * (built - basePos) + pos.
struct Placement {
    DRotation r, rInv;
    Vec3 basePos, pos;
    bool identity = true;
    Vec3 toWorld(const Vec3 &p) const
    {
        if (identity) return p - basePos + pos;
        return v3(quatRotate(r, dv(p - basePos))) + pos;
    }
    Vec3 toBuilt(const Vec3 &p) const
    {
        if (identity) return p - pos + basePos;
        return v3(quatRotate(rInv, dv(p - pos))) + basePos;
    }
    Vec3 normalToWorld(const Vec3 &n) const { return identity ? n : v3(quatRotate(r, dv(n))); }
};

Placement placementOf(const EngineObject *o)
{
    Placement p;
    p.basePos = v3(o->basePos);
    p.pos = v3(o->pos);
    p.r = quatNormalize(quatMul(o->rot, conj(o->baseRot)));
    p.rInv = conj(p.r);
    p.identity = std::fabs(p.r.m_Spin) > 0.999999f;
    return p;
}

Vec3 radiiOf(const EngineObject *o)
{
    if (o->flags & FLAG_POINTCOLLIDE) return {0.5f, 0.5f, 0.5f};
    return {std::max(o->dims.x, 0.5f), std::max(o->dims.y, 0.5f), std::max(o->dims.z, 0.5f)};
}

bool isWorldModel(const EngineObject *o) { return (o->type == OT_WORLDMODEL || o->type == OT_CONTAINER) && o->bsp >= 0; }

// Whether `other` blocks `mover`.
bool blocks(const EngineObject *mover, const EngineObject *other)
{
    if (other == mover || other->removed || !(other->flags & FLAG_SOLID)) return false;
    if (mover->clientOnly) {
        if (other->flags & FLAG_CLIENTNONSOLID) return false;
    } else if (other->clientOnly) {
        return false;  // the server never collides with the client's own objects
    }
    if (other->type == OT_CONTAINER) return false;
    return true;
}

void addBox(std::vector<SweepTri> &out, EngineObject *o)
{
    Vec3 c = v3(o->pos), d = v3(o->dims);
    Vec3 mn = c - d, mx = c + d;
    Vec3 p[8] = {{mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z},
                 {mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}};
    struct Face {
        int a, b, c, d;
        Vec3 n;
    } faces[6] = {{0, 1, 2, 3, {0, 0, -1}}, {5, 4, 7, 6, {0, 0, 1}}, {4, 0, 3, 7, {-1, 0, 0}},
                  {1, 5, 6, 2, {1, 0, 0}},  {3, 2, 6, 7, {0, 1, 0}}, {4, 5, 1, 0, {0, -1, 0}}};
    for (const Face &f : faces) {
        SweepTri t1, t2;
        t1.tri = {p[f.a], p[f.b], p[f.c], f.n, 0x1};
        t2.tri = {p[f.a], p[f.c], p[f.d], f.n, 0x1};
        t1.owner = t2.owner = o;
        out.push_back(t1);
        out.push_back(t2);
    }
}

// A world model's triangles within [mn, mx], placed by `p`.
void addModelTris(Server &s, EngineObject *o, const Placement &p, const Vec3 &mn, const Vec3 &mx,
                  std::vector<SweepTri> &out)
{
    // Bounds of the query box in the model's build space (a sphere around it, when rotated).
    Vec3 c = (mn + mx) * 0.5f, e = (mx - mn) * 0.5f;
    Vec3 bc = p.toBuilt(c);
    Vec3 be = p.identity ? e : Vec3{length(e), length(e), length(e)};
    std::vector<int> idx;
    const CollisionModel &m = s.collisionModels[size_t(o->bsp)];
    m.query(bc - be, bc + be, idx);
    for (int i : idx) {
        const Tri &t = m.tris()[i];
        SweepTri st;
        st.tri = {p.toWorld(t.a), p.toWorld(t.b), p.toWorld(t.c), p.normalToWorld(t.n), t.flags, t.hpoly};
        st.owner = o;
        out.push_back(st);
    }
}

// How far into the top of a walker a box-physics world model may reach and
// still be passed under (see gather).
constexpr float kOverhangSqueeze = 8.0f;

// Everything `mover` could hit within [mn, mx], but `except`.
void gather(Server &s, EngineObject *mover, const Vec3 &mn, const Vec3 &mx, std::vector<SweepTri> &out,
            const EngineObject *except = nullptr)
{
    std::vector<int> idx;
    bool world = !(mover->flags & FLAG_GOTHRUWORLD);
    if (world && !s.collisionModels.empty()) {
        const CollisionModel &m = s.collisionModels[0];
        m.query(mn, mx, idx);
        for (int i : idx) out.push_back({m.tris()[i], s.worldObject});
    }
    for (EngineObject *o : objects().all()) {
        if (o == mover || o == except || o->removed) continue;
        if (isWorldModel(o)) {
            if (!world || o->bsp <= 0 || size_t(o->bsp) >= s.collisionModels.size()) continue;
            if (!(o->flags & FLAG_SOLID) || (o->flags & FLAG_SKYOBJECT) || o->type == OT_CONTAINER) continue;
            if (mover->clientOnly && (o->flags & FLAG_CLIENTNONSOLID)) continue;
            if (!(o->flags & FLAG_BOXPHYSICS) || !(mover->flags & FLAG_STAIRSTEP)) {
                addModelTris(s, o, placementOf(o), mn, mx, out);
                continue;
            }
            // A box-physics world model (doors, hanging signs) that only dips into
            // the top of a walker is squeezed under rather than walked into. The
            // original lets that through, presumably by pushing boxes apart along
            // their shallowest overlap: in Avernus, Baku's mech (100 tall) runs
            // under a solid tunnel sign 96 above the road, in a cutscene, to reach
            // the cave-in trigger. Swept as an ellipsoid, his head caught the
            // sign's edge and he ran in place.
            std::vector<SweepTri> tris;
            addModelTris(s, o, placementOf(o), mn, mx, tris);
            float bottom = 1e30f;
            for (const SweepTri &t : tris) bottom = std::min({bottom, t.tri.a.y, t.tri.b.y, t.tri.c.y});
            const float top = mover->pos.y + radiiOf(mover).y;
            if (bottom > mover->pos.y && bottom >= top - kOverhangSqueeze) continue;
            out.insert(out.end(), tris.begin(), tris.end());
            continue;
        }
        if (!(mover->flags & FLAG_SOLID) || !blocks(mover, o)) continue;
        if (o->dims.x <= 0 && o->dims.y <= 0 && o->dims.z <= 0) continue;
        Vec3 omn = v3(o->pos) - v3(o->dims), omx = v3(o->pos) + v3(o->dims);
        if (omn.x > mx.x || omx.x < mn.x || omn.y > mx.y || omx.y < mn.y || omn.z > mx.z || omx.z < mn.z) continue;
        addBox(out, o);
    }
}

void queryBox(const Vec3 &from, const Vec3 &to, const Vec3 &radii, Vec3 *mn, Vec3 *mx)
{
    float slack = length(to - from) + 1.0f;
    Vec3 pad = radii + Vec3{slack, slack, slack};
    *mn = Vec3{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)} - pad;
    *mx = Vec3{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)} + pad;
}

// The force of the impact MID_TOUCHNOTIFY tells `victim` about when it and
// `hitter` meet. The game turns it into damage when what hit an object is over
// 15% heavier and moving: a mech stepping on a soldier or a parked car.
//
// The original engine's formula isn't known; this is the mover's mass times the
// speed it closed in at, before the hit stopped it. Only along the axis the
// boxes met on (where they were furthest apart before the move), or a parked
// vehicle settling onto the ground would crush whoever stands beside it.
//
// Only for what the game lets the player walk through (FLAG_CLIENTNONSOLID:
// people at mech scale, small cars); anything else is told 0, as is a touch
// with the world. The client stops the player at a solid object and sends the
// speed it has left, so whether a hit on a tank carried any force would depend
// on the frame rate. (The game sets the flag on the player's client object
// too, which here is the server's object.)
float touchForce(Server &s, const EngineObject *victim, const EngineObject *hitter, const EngineObject *mover,
                 const Vec3 &from, const Vec3 &velocity)
{
    if (!victim || !hitter || victim == s.client.object || !(victim->flags & FLAG_CLIENTNONSOLID)) return 0.0f;
    if (isWorldModel(victim) || isWorldModel(hitter) || hitter == s.worldObject) return 0.0f;
    const EngineObject *other = mover == victim ? hitter : victim;
    const Vec3 d = v3(other->pos) - from, reach = v3(mover->dims) + v3(other->dims);
    const Vec3 v = velocity - v3(other->velocity);
    const float gap[3] = {std::fabs(d.x) - reach.x, std::fabs(d.y) - reach.y, std::fabs(d.z) - reach.z};
    const float closing[3] = {d.x < 0 ? -v.x : v.x, d.y < 0 ? -v.y : v.y, d.z < 0 ? -v.z : v.z};
    return mover->mass * std::max(0.0f, closing[std::max_element(gap, gap + 3) - gap]);
}

void touch(Server &s, EngineObject *a, EngineObject *b, float force = 0.0f)
{
    // a gets told it touched b.
    if (!a || a->clientOnly || a->removed || !(a->flags & FLAG_TOUCH_NOTIFY)) return;
    s.engineMessage(a, MID_TOUCHNOTIFY, b ? toHObject(b) : nullptr, force);
}

// Boxes this close count as touching. Collision stops a mover a hair short of
// the world, so an object whose box is flush with a wall or a piece of
// furniture (the ID card on the Quarters nightstand, its front at the
// nightstand's face) could never be touched walking straight at it.
constexpr float kTouchContact = 1.0f;

bool boxesOverlap(const EngineObject *a, const EngineObject *b)
{
    return std::fabs(a->pos.x - b->pos.x) <= a->dims.x + b->dims.x + kTouchContact &&
           std::fabs(a->pos.y - b->pos.y) <= a->dims.y + b->dims.y + kTouchContact &&
           std::fabs(a->pos.z - b->pos.z) <= a->dims.z + b->dims.z + kTouchContact;
}

// Touches from overlapping (triggers, pickups, projectiles passing through characters).
// The mover came from `from`, with `velocity` before anything stopped it.
void overlapTouches(Server &s, EngineObject *mover, const Vec3 &from, const Vec3 &velocity)
{
    if (mover->clientOnly || mover->removed) return;
    std::vector<EngineObject *> touched;
    for (EngineObject *o : objects().all()) {
        if (o == mover || o->clientOnly || o->removed || isWorldModel(o)) continue;
        if (!(o->flags & (FLAG_TOUCH_NOTIFY | FLAG_SOLID))) continue;
        if (!boxesOverlap(mover, o)) continue;
        touched.push_back(o);
    }
    for (EngineObject *o : touched) {
        if (mover->removed) break;
        if ((o->flags & FLAG_TOUCH_NOTIFY) && (mover->flags & (FLAG_SOLID | FLAG_TOUCH_NOTIFY)))
            touch(s, o, mover, touchForce(s, o, mover, mover, from, velocity));
        if ((mover->flags & FLAG_TOUCH_NOTIFY) && (o->flags & (FLAG_SOLID | FLAG_TOUCH_NOTIFY)))
            touch(s, mover, o, touchForce(s, mover, o, mover, from, velocity));
    }
}

Vec3 slide(Server &s, EngineObject *o, const std::vector<SweepTri> &tris, const Vec3 &radii, const Vec3 &from,
           const Vec3 &move, std::vector<SweepHit> &hits)
{
    if (o->flags & FLAG_NOSLIDING) {
        SweepHit h = sweepEllipsoid(tris, radii, from, move);
        if (!h.hit) return from + move;
        hits.push_back(h);
        float len = length(move);
        float d = std::max(0.0f, h.distance - 0.05f);
        return from + move * (len > 0 ? d / len : 0);
    }
    (void)s;
    return collideAndSlide(tris, radii, from, move, &hits);
}


// A walker without gravity is on a ladder (or swimming), and goes up and down
// along what it leans on. Our ellipsoid's belly settles about a unit deep
// between a ladder's rungs, and the next rung then holds it: looking up less
// than some 45 degrees, the player hung at the foot of 16_Slums' ladder. So
// where something beside it keeps it from its height: a little away from that,
// up (or down), and back until it touches.
constexpr float kLeanBack = 4.0f;

Vec3 climb(const std::vector<SweepTri> &tris, const Vec3 &radii, const Vec3 &from, const Vec3 &move, const Vec3 &end,
           std::vector<SweepHit> &hits)
{
    const float wanted = std::fabs(move.y), got = move.y > 0 ? end.y - from.y : from.y - end.y;
    if (wanted < 1e-3f || got > wanted * 0.95f) return end;
    Vec3 away{0, 0, 0};
    for (const SweepHit &h : hits)
        if (std::fabs(h.normal.y) < 0.9f) away = away + Vec3{h.normal.x, 0, h.normal.z};
    const float len = length(away);
    if (len < 0.01f) return end;
    const Vec3 off = collideAndSlide(tris, radii, from, away * (kLeanBack / len), nullptr);
    const Vec3 along = collideAndSlide(tris, radii, off, {0, move.y, 0}, nullptr);
    // Straight back: sliding would settle it between the rungs again.
    const Vec3 back{from.x + move.x - along.x, 0, from.z + move.z - along.z};
    const float reach = length(back);
    Vec3 to = along;
    if (reach > 0.01f) {
        const SweepHit h = sweepEllipsoid(tris, radii, along, back);
        to = along + back * (h.hit ? std::max(0.0f, h.distance - 0.05f) / reach : 1.0f);
    }
    if ((move.y > 0 ? to.y - from.y : from.y - to.y) < got + 0.01f) return end;
    // What it leans on stops only the speed going into it, not the climb.
    for (SweepHit &h : hits) {
        const float side = std::sqrt(h.normal.x * h.normal.x + h.normal.z * h.normal.z);
        if (std::fabs(h.normal.y) < 0.9f) h.normal = Vec3{h.normal.x / side, 0, h.normal.z / side};
    }
    return to;
}

bool solidWorldModel(Server &s, const EngineObject *o)
{
    return isWorldModel(o) && o->type != OT_CONTAINER && (o->flags & FLAG_SOLID) && !(o->flags & FLAG_SKYOBJECT) &&
           o->bsp > 0 && size_t(o->bsp) < s.collisionModels.size();
}

}  // namespace

namespace {

void moveObject(Server &s, EngineObject *o, const DVector &target, bool teleport, const EngineObject *except);

// A solid world model moving from `from` (already at its new place) pushes
// what it runs into along with it: a lever swinging down onto the player, a
// lift rising under them. Without it the model ends up around the object,
// whose every move then starts inside it, and it can't move at all.
void pushObjects(Server &s, EngineObject *model, const DVector &from)
{
    const Vec3 delta = v3(model->pos) - v3(from);
    const float dist = length(delta);
    if (dist < 1e-4f) return;
    std::vector<EngineObject *> candidates;
    for (EngineObject *p : objects().all()) {
        if (p == model || p->removed || isWorldModel(p) || p->type == OT_CONTAINER) continue;
        if (!(p->flags & FLAG_SOLID) || (p->flags & FLAG_GOTHRUWORLD)) continue;
        if (p->clientOnly && (model->flags & FLAG_CLIENTNONSOLID)) continue;
        if (p->dims.x <= 0 && p->dims.y <= 0 && p->dims.z <= 0) continue;
        candidates.push_back(p);
    }
    // Where the model is now, swept back from a little ahead of each object
    // (along the move): a hit before the object's own place means the model
    // has run into it, or into it further (an object walking into a moving
    // lever starts each frame a little inside it, which a sweep from its own
    // place can't see). Push it out to where the sweep stopped.
    const Placement now = placementOf(model);
    const Vec3 dir = delta * (1.0f / dist);
    const float reach = dist + 2.0f;
    std::vector<SweepTri> tris;
    for (EngineObject *p : candidates) {
        if (p->magic != EngineObject::kMagic || p->removed) continue;
        const Vec3 radii = radiiOf(p), at = v3(p->pos), ahead = at + dir * reach;
        Vec3 mn, mx;
        queryBox(ahead, at, radii, &mn, &mx);
        tris.clear();
        addModelTris(s, model, now, mn, mx, tris);
        if (tris.empty()) continue;
        SweepHit h = sweepEllipsoid(tris, radii, ahead, dir * -reach);
        if (!h.hit || h.distance >= reach - 0.01f) continue;
        // Not against the model itself: having gone further into it than it is
        // thick (a lift's 8-unit platform at 512 units/s, any frame longer than
        // 1/64 s), the object would be held down by the platform's underside,
        // and the lift went up through whoever stood on it.
        moveObject(s, p, dv(at + dir * (reach - h.distance)), false, model);
    }
}

// What rides on a world model (a door's or lift's own trigger box) touches
// what it's carried into, or past, as if it had moved itself.
void carriedTouches(Server &s, EngineObject *model, const Vec3 &from)
{
    updateAttachments(model);
    for (EngineObject *child : attachedTo(model))
        if (child->magic == EngineObject::kMagic && (child->flags & FLAG_TOUCH_NOTIFY))
            overlapTouches(s, child, v3(child->pos) - (v3(model->pos) - from), Vec3{0, 0, 0});
}

// `except`: a world model it doesn't collide with.
void moveObject(Server &s, EngineObject *o, const DVector &target, bool teleport, const EngineObject *except)
{
    if (!o || o->removed) return;
    Vec3 from = v3(o->pos), to = v3(target);
    const Vec3 velocity = v3(o->velocity);  // before what we hit stops it
    bool collide = !teleport && (s.world != nullptr) && !isWorldModel(o);
    if (collide && (o->flags & FLAG_GOTHRUWORLD) && !(o->flags & FLAG_SOLID)) collide = false;
    if (!collide) {
        const DVector was = o->pos;
        o->pos = target;
        if (!isWorldModel(o)) overlapTouches(s, o, from, velocity);
        else if (!teleport && s.world) {
            if (solidWorldModel(s, o)) pushObjects(s, o, was);
            if (!o->clientOnly && !o->removed) carriedTouches(s, o, from);
        }
        return;
    }
    Vec3 move = to - from;
    if (dot(move, move) < 1e-8f) {
        // Staying put touches what's there once, not again every frame. The
        // game sends the player's position every frame, moved or not, and
        // its triggers count each touch: the one on 14_Maritropa1's bridge
        // starts a cutscene that stops the player inside it, and may fire
        // again (TriggerDelay 0.001), so the scene played over and over.
        auto same = [](const DVector &a, const DVector &b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        if (o->resting && same(o->pos, o->restPos) && same(o->dims, o->restDims)) return;
        o->resting = true;
        o->restPos = o->pos;
        o->restDims = o->dims;
        overlapTouches(s, o, from, velocity);
        return;
    }
    o->resting = false;
    Vec3 radii = radiiOf(o);

    // Leave room for a stair step in the gathered geometry.
    const float stepHeight = std::min(radii.y, 24.0f);
    Vec3 mn, mx;
    queryBox(from, to, radii, &mn, &mx);
    mx.y += stepHeight;
    std::vector<SweepTri> tris;
    gather(s, o, mn, mx, tris, except);

    std::vector<SweepHit> hits;
    Vec3 end = (o->flags & FLAG_STAIRSTEP) && !(o->flags & FLAG_NOSLIDING)
                   ? walkMove(tris, radii, from, move, stepHeight, hits)
                   : slide(s, o, tris, radii, from, move, hits);
    // (Climbing is going the way the player pushes: one bobbing down against a
    // ledge at the ladder's top, pushing up, is getting onto it.)
    if ((o->flags & FLAG_STAIRSTEP) && !(o->flags & FLAG_GRAVITY) && o->accel.y * move.y > 0)
        end = climb(tris, radii, from, move, end, hits);
    o->pos = dv(end);
    static bool trace = getenv("SHOGO_TRACE_MOVES") != nullptr;
    if (trace && o->clientOnly) {
        printf("[move] from %.2f %.2f %.2f move %.2f %.2f %.2f -> %.2f %.2f %.2f, %zu tris, hits:", from.x, from.y, from.z,
               move.x, move.y, move.z, end.x, end.y, end.z, tris.size());
        for (const SweepHit &h : hits) printf(" [d %.2f n %.2f %.2f %.2f]", h.distance, h.normal.x, h.normal.y, h.normal.z);
        printf("\n");
    }

    // Stop the velocity going into what we hit.
    // (A walker's floor stops its fall, and only that: clipped against a
    // slope, the fall turned into speed downhill, and it slid.)
    const bool walker = (o->flags & FLAG_STAIRSTEP) && !(o->flags & FLAG_NOSLIDING);
    for (const SweepHit &h : hits) {
        Vec3 v = v3(o->velocity);
        if (walker && h.normal.y >= 0.7f) {
            if (v.y < 0) o->velocity.y = 0;
            continue;
        }
        float into = dot(v, h.normal);
        if (into < 0) o->velocity = dv(v - h.normal * into);
    }
    if (!o->clientOnly) {
        std::vector<const SweepHit *> others;  // first hit per object
        for (const SweepHit &h : hits) {
            bool seen = false;
            for (const SweepHit *x : others) seen = seen || x->owner == h.owner;
            if (!seen) others.push_back(&h);
        }
        for (const SweepHit *h : others) {
            if (o->removed) break;
            auto *other = static_cast<EngineObject *>(h->owner);
            // GetLastCollision during MID_TOUCHNOTIFY: what was hit and its plane.
            CollisionInfo &c = s.lastCollision;
            c = CollisionInfo{};
            c.m_Plane.m_Normal = dv(h->normal);
            c.m_Plane.m_Dist = dot(h->normal, h->point);
            c.m_hObject = other ? toHObject(other) : nullptr;
            c.m_hPoly = h->hpoly;
            touch(s, o, other, touchForce(s, o, other, o, from, velocity));
            if (other && other != s.worldObject) {
                c.m_Plane.m_Normal = dv(h->normal * -1.0f);
                c.m_Plane.m_Dist = -c.m_Plane.m_Dist;
                c.m_hObject = toHObject(o);
                c.m_hPoly = INVALID_HPOLY;
                touch(s, other, o, touchForce(s, other, o, o, from, velocity));
            }
        }
        s.lastCollision = CollisionInfo{};  // overlaps have no plane
        s.lastCollision.m_hPoly = INVALID_HPOLY;
        if (!o->removed) overlapTouches(s, o, from, velocity);
    }
}

}  // namespace

void moveObject(Server &s, EngineObject *o, const DVector &target, bool teleport)
{
    moveObject(s, o, target, teleport, nullptr);
}

DVector integrateMotion(Server &s, EngineObject *o, float dt, float groundFriction)
{
    DVector a = o->accel;
    if (o->flags & FLAG_GRAVITY) {
        a.x += s.globalForce.x;
        a.y += s.globalForce.y;
        a.z += s.globalForce.z;
    }
    DVector v = o->velocity;
    DVector offset(v.x * dt + 0.5f * a.x * dt * dt, v.y * dt + 0.5f * a.y * dt * dt, v.z * dt + 0.5f * a.z * dt * dt);
    DVector nv(v.x + a.x * dt, v.y + a.y * dt, v.z + a.z * dt);
    if (groundFriction > 0.0f) {
        // Sideways: speed up, then lose groundFriction * dt of speed (stopping at
        // zero, so a push weaker than the friction doesn't move it at all), and
        // move by the average of the old and new velocity.
        float speed = std::sqrt(nv.x * nv.x + nv.z * nv.z), drop = groundFriction * dt;
        float keep = speed > drop ? 1.0f - drop / speed : 0.0f;
        nv.x *= keep;
        nv.z *= keep;
        offset.x = 0.5f * (v.x + nv.x) * dt;
        offset.z = 0.5f * (v.z + nv.z) * dt;
    }
    o->velocity = nv;
    return offset;
}

bool standingOn(Server &s, EngineObject *o, CollisionInfo *info)
{
    if (info) memset(info, 0, sizeof(*info));
    if (!o || !s.world || (o->flags & FLAG_GOTHRUWORLD)) return false;
    Vec3 radii = radiiOf(o), from = v3(o->pos), move{0, -2.0f, 0};
    // Look a little further down for the polygon under the middle.
    const float below = radii.y + 2.0f + 16.0f;
    Vec3 mn, mx;
    queryBox(from, from + Vec3{0, -18.0f, 0}, radii, &mn, &mx);
    std::vector<SweepTri> tris;
    gather(s, o, mn, mx, tris);
    SweepHit h = sweepEllipsoid(tris, radii, from, move);
    if (!h.hit || h.normal.y <= 0.0f) return false;
    // The plane stood on is the polygon's, not the curve of our ellipsoid
    // where it touches: on an edge (a slab's lip, the foot of a ramp) that
    // leans over to 45 degrees, which the game takes for a slope too steep
    // to stand on, and stops the player. So: the upward polygon straight
    // below the middle, else the contact.
    Vec3 normal = h.normal, point = h.point;
    void *owner = h.owner;
    uint32_t hpoly = INVALID_HPOLY;
    float nearest = 2.0f;
    for (const SweepTri &t : tris) {
        float f;
        if (t.tri.n.y > 0.0f && segmentTriangle(t.tri, from, from + Vec3{0, -below, 0}, false, &f) && f < nearest) {
            nearest = f;
            normal = t.tri.n;
            point = t.tri.a;
            owner = t.owner;
            hpoly = t.tri.hpoly;
        }
    }
    // Nothing under the middle: we hang over a ledge, resting on its lip.
    // What we stand on is still the ledge's floor, the one the lip belongs
    // to (just inside it, away from our middle); its curve under us would
    // read as a slope and slide a mech back off a ledge it jumped onto.
    if (nearest >= 2.0f && normal.y < 0.76f) {
        Vec3 away{h.point.x - from.x, 0, h.point.z - from.z};
        float len = length(away);
        if (len > 0.01f) {
            Vec3 p = h.point + away * (0.5f / len);
            for (const SweepTri &t : tris) {
                float f;
                if (t.tri.n.y > 0.7f && segmentTriangle(t.tri, p + Vec3{0, 1, 0}, p - Vec3{0, 1, 0}, false, &f)) {
                    normal = t.tri.n;
                    point = t.tri.a;
                    owner = t.owner;
                    hpoly = t.tri.hpoly;
                    break;
                }
            }
        }
    }
    if (info) {
        info->m_Plane.m_Normal = dv(normal);
        info->m_Plane.m_Dist = dot(normal, point);
        auto *ob = static_cast<EngineObject *>(owner);
        info->m_hObject = ob ? toHObject(ob) : nullptr;
        info->m_hPoly = hpoly;
    }
    return true;
}

bool growDims(Server &s, EngineObject *o, const DVector &newDims)
{
    const float grow = newDims.y - o->dims.y;
    if (grow <= 0 || !s.world || isWorldModel(o) || (o->flags & FLAG_GOTHRUWORLD) || !(o->flags & FLAG_SOLID) ||
        (o->flags & FLAG_POINTCOLLIDE)) {
        o->dims = newDims;
        return true;
    }
    const DVector oldDims = o->dims;
    const Vec3 at = v3(o->pos);
    // Grown in place, its bottom goes up to `grow` further down, maybe into
    // the floor: where it lands, at its full size, coming down from `grow`
    // higher (moving down, it passes out of a ceiling it starts in).
    o->dims = newDims;
    const Vec3 radii = radiiOf(o);
    Vec3 mn, mx;
    queryBox(at - Vec3{0, grow, 0}, at + Vec3{0, grow, 0}, radii, &mn, &mx);
    std::vector<SweepTri> tris;
    gather(s, o, mn, mx, tris);
    SweepHit down = sweepEllipsoid(tris, radii, at + Vec3{0, grow, 0}, {0, -grow, 0});
    const float lift = down.hit ? grow - std::max(0.0f, down.distance - 0.01f) : 0.0f;
    // And room above for that lift (moving up, it passes out of the floor).
    if (lift > 0.01f) {
        if (sweepEllipsoid(tris, radii, at, {0, lift, 0}).hit) {
            o->dims = oldDims;
            return false;
        }
        o->pos.y += lift;
    }
    return true;
}

bool intersectSegment(Server &s, IntersectQuery *q, IntersectInfo *info, bool clientSide)
{
    if (!q || !info || !s.world) return false;
    Vec3 from = v3(q->m_From), to = v3(q->m_To);
    float best = 2.0f;
    Vec3 bestN;
    uint32_t bestFlags = 0, bestPoly = INVALID_HPOLY;
    EngineObject *bestObj = nullptr;
    bool ignoreNonsolid = (q->m_Flags & IGNORE_NONSOLID) != 0;

    auto consider = [&](const Tri &t, EngineObject *owner) {
        float f;
        if (ignoreNonsolid && !(t.flags & 0x1)) return;
        if (segmentTriangle(t, from, to, false, &f) && f < best) {
            best = f;
            bestN = t.n;
            bestFlags = t.flags;
            bestPoly = t.hpoly;
            bestObj = owner;
        }
    };
    Vec3 mn{std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)};
    Vec3 mx{std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)};
    std::vector<int> idx;
    if (!s.collisionModels.empty()) {
        s.collisionModels[0].query(mn, mx, idx);
        for (int i : idx) consider(s.collisionModels[0].tris()[i], s.worldObject);
    }
    for (EngineObject *o : objects().all()) {
        if (o->removed) continue;
        if (q->m_FilterFn && (isWorldModel(o) || (q->m_Flags & INTERSECT_OBJECTS)) &&
            !q->m_FilterFn(toHObject(o), q->m_pUserData))
            continue;
        if (isWorldModel(o)) {
            if (o->bsp <= 0 || size_t(o->bsp) >= s.collisionModels.size() || (o->flags & FLAG_SKYOBJECT) ||
                o->type == OT_CONTAINER)
                continue;
            if (!(o->flags & FLAG_SOLID) && ignoreNonsolid) continue;
            if (clientSide && (o->flags & FLAG_CLIENTNONSOLID)) continue;
            Placement p = placementOf(o);
            Vec3 bf = p.toBuilt(from), bt = p.toBuilt(to);
            idx.clear();
            s.collisionModels[size_t(o->bsp)].query(
                {std::min(bf.x, bt.x), std::min(bf.y, bt.y), std::min(bf.z, bt.z)},
                {std::max(bf.x, bt.x), std::max(bf.y, bt.y), std::max(bf.z, bt.z)}, idx);
            for (int i : idx) {
                const Tri &t = s.collisionModels[size_t(o->bsp)].tris()[i];
                float f;
                if (ignoreNonsolid && !(t.flags & 0x1)) continue;
                if (segmentTriangle(t, bf, bt, false, &f) && f < best) {
                    best = f;
                    bestN = p.normalToWorld(t.n);
                    bestFlags = t.flags;
                    bestPoly = t.hpoly;
                    bestObj = o;
                }
            }
            continue;
        }
        if (!(q->m_Flags & INTERSECT_OBJECTS)) continue;
        if (!(o->flags & FLAG_RAYHIT) && !(o->flags & FLAG_SOLID)) continue;
        // FLAG_RAYHIT ("object is hit by raycasts") counts for more than
        // IGNORE_NONSOLID: a shot passes both and is still meant to find what
        // isn't solid but asks to be hit. Only so does the squeaky toy reach
        // 17_Lost_Cat's cat, or gunfire a body on the ground; and the game
        // filters liquids, which are such objects, out of these queries itself.
        if (clientSide ? (o->flags & FLAG_CLIENTNONSOLID) != 0 : o->clientOnly) continue;
        if (o->dims.x <= 0 && o->dims.y <= 0 && o->dims.z <= 0) continue;
        Vec3 d = to - from, c = v3(o->pos), e = v3(o->dims);
        // A segment that starts inside a box doesn't hit it: the AI looks from
        // its eye level, inside its own box, and doesn't filter itself out, so
        // otherwise every sight check would see only the looker.
        if (std::fabs(from.x - c.x) < e.x && std::fabs(from.y - c.y) < e.y && std::fabs(from.z - c.z) < e.z)
            continue;
        // Slab test against the object's box.
        float t0 = 0, t1 = 1;
        Vec3 n{0, 0, 0};
        bool miss = false;
        for (int ax = 0; ax < 3 && !miss; ++ax) {
            float s0 = ax == 0 ? from.x : ax == 1 ? from.y : from.z;
            float dd = ax == 0 ? d.x : ax == 1 ? d.y : d.z;
            float lo = (ax == 0 ? c.x - e.x : ax == 1 ? c.y - e.y : c.z - e.z);
            float hi = (ax == 0 ? c.x + e.x : ax == 1 ? c.y + e.y : c.z + e.z);
            if (std::fabs(dd) < 1e-9f) {
                if (s0 < lo || s0 > hi) miss = true;
                continue;
            }
            float a = (lo - s0) / dd, b = (hi - s0) / dd;
            float sign = -1;
            if (a > b) {
                std::swap(a, b);
                sign = 1;
            }
            if (a > t0) {
                t0 = a;
                n = {0, 0, 0};
                (ax == 0 ? n.x : ax == 1 ? n.y : n.z) = sign;
            }
            t1 = std::min(t1, b);
            if (t0 > t1) miss = true;
        }
        if (!miss && t0 < best) {
            best = t0;
            bestN = n;
            bestFlags = 0;
            bestPoly = INVALID_HPOLY;
            bestObj = o;
        }
    }
    if (best > 1.0f) return false;
    Vec3 p = from + (to - from) * best;
    info->m_Point = dv(p);
    info->m_Plane.m_Normal = dv(bestN);
    info->m_Plane.m_Dist = dot(bestN, p);
    info->m_hObject = bestObj ? toHObject(bestObj) : nullptr;
    info->m_hPoly = bestPoly;
    info->m_SurfaceFlags = bestFlags;
    return true;
}

DDWORD polyTextureFlags(Server &s, HPOLY poly)
{
    if (!s.world || !s.fs || poly == INVALID_HPOLY) return 0;
    size_t model = poly >> 24, index = poly & 0xFFFFFF;
    if (model >= s.world->models.size()) return 0;
    const WorldBsp &b = s.world->models[model];
    if (index >= b.polys.size() || b.polys[index].surface >= b.surfaces.size()) return 0;
    const WorldSurface &surf = b.surfaces[b.polys[index].surface];
    if (surf.texture >= b.textures.size()) return 0;
    static std::unordered_map<std::string, DDWORD> cache;
    const std::string &name = b.textures[surf.texture];
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    DDWORD flags = 0;
    std::string path = name;
    auto d = s.fs->read(path);
    if (d && d->size() >= 22 && path.size() > 4 && strcasecmp(path.c_str() + path.size() - 4, ".spr") == 0) {
        // Animated textures: the first frame's DTX (after five u32 and a u16 length).
        uint16_t len;
        memcpy(&len, &(*d)[20], 2);
        if (d->size() >= 22u + len) d = s.fs->read(std::string((const char *)&(*d)[22], len));
        else d.reset();
    }
    if (d && d->size() >= 24) memcpy(&flags, &(*d)[20], 4);
    cache[name] = flags;
    return flags;
}

int pointContainers(Server &s, const DVector &p, EngineObject **out, int max, const DVector &ext)
{
    // Containers are world models of type OT_CONTAINER. For now a point is
    // inside one when it is inside the model's bounding box.
    int n = 0;
    if (!s.world) return 0;
    for (EngineObject *o : objects().all()) {
        if (o->removed || o->type != OT_CONTAINER || o->bsp < 0 || size_t(o->bsp) >= s.world->models.size()) continue;
        // The game turns a volume off by clearing its flags, and then it isn't
        // there. Only the first liquid found counts for a swimmer, so
        // 32_Museum's fan, switched off with its current, would take with it
        // the still water that fills the same space. (Not all flags: loading a
        // save gives liquids FLAG_RAYHIT again, turned off or not. Every volume
        // that is on has this one.)
        if (!(o->flags & FLAG_TOUCH_NOTIFY)) continue;
        const WorldBsp &wb = s.world->models[size_t(o->bsp)];
        // The bounds of its points: the model's stored box is offset by its
        // translation, which put every moved-in water volume somewhere else.
        struct {
            Vec3 boxMin{1e30f, 1e30f, 1e30f}, boxMax{-1e30f, -1e30f, -1e30f};
        } b;
        for (const Vec3 &pt : wb.points) {
            b.boxMin = {std::min(b.boxMin.x, pt.x), std::min(b.boxMin.y, pt.y), std::min(b.boxMin.z, pt.z)};
            b.boxMax = {std::max(b.boxMax.x, pt.x), std::max(b.boxMax.y, pt.y), std::max(b.boxMax.z, pt.z)};
        }
        if (wb.points.empty()) continue;
        Placement pl = placementOf(o);
        Vec3 q = pl.toBuilt(v3(p));
        // An object's box (half extents `ext`) is in when it overlaps.
        const float e = std::max({ext.x, ext.y, ext.z});
        const Vec3 r = pl.identity ? v3(ext) : Vec3{e, e, e};
        if (q.x + r.x < b.boxMin.x || q.y + r.y < b.boxMin.y || q.z + r.z < b.boxMin.z || q.x - r.x > b.boxMax.x ||
            q.y - r.y > b.boxMax.y || q.z - r.z > b.boxMax.z)
            continue;
        if (n < max && out) out[n] = o;
        ++n;
    }
    return std::min(n, max);
}

}  // namespace shogo
