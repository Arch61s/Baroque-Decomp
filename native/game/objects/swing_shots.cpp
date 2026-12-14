// The player's swing shots of FUN_001462c0 (combat.cpp playerSwingEffects), two type-5 classes linked into the
// character task list like the item helpers (FUN_00128690(obj, 5, 0) + FUN_002073e0(obj, 0x50b134, 0x50b138)):
//   FUN_001e6550(player, atk): the ground wave of brand ST14 and the 0x13 equipment records. Allocator FUN_001e76a0
//     (ctor FUN_001e65f0: base FUN_00128590, physics object FUN_0012dcc0 at +0x30, radius 10 by FUN_00142e10),
//     launch FUN_001e66d0, vtable 0x4cf0f0 (tick +0xc FUN_001e67b0, destructor +8 FUN_001e79b0 -> FUN_001e6650).
//   FUN_001e70c0(player, bone, element, atk): the element bolt of the 0x10 / 0x11 / 0x12 records. Allocator
//     FUN_001e77f0 (ctor FUN_001e7180), launch FUN_001e7240, vtable 0x4cf060 (tick FUN_001e7440, end FUN_001e7580,
//     destructor FUN_001e7860 -> FUN_001e71c0).
// Fields: +0x24 effect handle, +0x28 owner, then wave +0x2c power / bolt +0x2c element, +0x30 power, +0x34 velocity.
// Read from work/decompiled (Ghidra) and the disassembly (the FUN_0014ad00 stack / register arguments).
#include "game/objects/objects.hpp"
#include "game/objects/objects_internal.hpp"

#include "game/character/character.hpp"
#include "game/character/combat.hpp"
#include "game/collision.hpp"
#include "game/effects/effects.hpp"

#include <cctype>
#include <cmath>
#include <memory>
#include <string>

#pragma fenv_access(on)

namespace baroque::game {

namespace {

constexpr uint32_t kWave = 0x1e65f0u;   // ctor FUN_001e65f0 (vtable 0x4cf0f0)
constexpr uint32_t kBolt = 0x1e7180u;   // ctor FUN_001e7180 (vtable 0x4cf060)

ObjData& od(Chr& c) { return *c.obj; }

// FUN_00128590 + FUN_00128690(obj, 5, 0) + FUN_002073e0(obj, 0x50b134, 0x50b138) (iRam0050b13c++)
Chr* newShot(uint32_t kind) {
    auto h = std::make_unique<Chr>();
    h->obj = std::make_shared<ObjData>();
    h->obj->cls = ObjClass::Helper;
    h->obj->helperKind = kind;
    h->xf = Transform{};
    resetAxes(h->xf.m);
    physInit(h->phys, &h->xf.m.pos, &h->shape, 0.0f);
    Chr* c = characters().adopt(std::move(h));
    c->type = kChrEffect;
    c->id = 0;
    c->taskFlags |= 1u;
    characters().link(c);
    return c;
}

// +0x28 owner dropped once its record is freed (+0x10 & 0x20000000)
Chr* owner(Chr& c) {
    ObjData& o = od(c);
    Chr* w = o.P(0x28);
    if (w != nullptr && (w->taskFlags & 0x20000000u) != 0) o.P(0x28) = nullptr;
    return o.P(0x28);
}

// actor+0x48 vt+0x70: joint by name (case-insensitive), -1 when absent
int jointIndex(const Chr& c, const char* name) {
    const alchemy::Skeleton* sk = c.model.skeleton();
    if (sk == nullptr || name == nullptr) return -1;
    const std::string n = name;
    for (size_t i = 0; i < sk->bones.size(); ++i) {
        const std::string& b = sk->bones[i].name;
        if (b.size() != n.size()) continue;
        bool eq = true;
        for (size_t k = 0; k < b.size() && eq; ++k)
            eq = std::tolower(static_cast<unsigned char>(b[k])) == std::tolower(static_cast<unsigned char>(n[k]));
        if (eq) return static_cast<int>(i);
    }
    return -1;
}

Vec3f cross(const Vec3f& a, const Vec3f& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// ---------------------------------------------------------------------------------------------------------------
// Ground wave
// ---------------------------------------------------------------------------------------------------------------
// orig FUN_001e66d0(obj, player, atk): owner / power, the owner's axes (FUN_00128740(obj, +0x30, +0x24, +0x18)) and
// position, physics move velocity (+0x7c) = owner forward * 20 (DAT_00464768), effect 10 (FUN_00112190(0, 10, 0, 0,
// 0)), SE 0xae at the position.
void waveLaunch(Chr& c, Chr& pl, int atk) {
    ObjData& o = od(c);
    o.P(0x28) = &pl;
    o.I(0x2c) = atk;
    c.xf.m.fwd = pl.xf.m.fwd;
    c.xf.m.up = pl.xf.m.up;
    c.xf.m.right = pl.xf.m.right;
    c.xf.m.pos = pl.xf.m.pos;
    c.prevPos = c.xf.m.pos;
    c.phys.radius = 10.0f;                                  // FUN_00142e10(phys, 10.0, obj) in the ctor
    c.phys.centreOffset = {0.0f, 10.0f, 0.0f};
    c.shape.owner = &c;
    const Vec3f& f = c.xf.m.fwd;
    c.phys.moveVel = {f[0] * 20.0f, f[1] * 20.0f, f[2] * 20.0f};
    o.I(0x24) = effects().spawn(0.0f, 10, nullptr, nullptr, nullptr);
    objSe3d(0xae, c.xf.m.pos);
}

// orig FUN_001e67b0: physics step (FUN_00142e60); bit 0 (a wall) ends the wave (FUN_00207350); otherwise the hit
// sphere FUN_0014ad00(R 60, power (float)+0x2c, mgr, obj, 0, pos, 0, 0, 0, weapon 0, exclude +0x28), the axes
// tilted onto the floor face under it (ground +0x14 floors -> FUN_001288b0(obj, face normal)) and the effect matrix:
// rows right / up / forward * 100 (DAT_00464770 / 78 / 80), position (x, y + 0.15, z).
void waveTick(Chr& c) {
    ObjData& o = od(c);
    Chr* w = owner(c);
    if ((physTick(c.phys) & 1u) != 0) {
        entityRemove(c);
        return;
    }
    hitManager().testPoint(60.0f, static_cast<float>(o.I(0x2c)), &c, 0, c.xf.m.pos, 0, 0, 0, 0, w);
    ChrTransform& t = c.xf.m;
    if (c.phys.ground.nFloors != 0 && c.phys.ground.floors[0] != nullptr) {
        t.up = c.phys.ground.floors[0]->normal;             // FUN_001288b0: up = n, right = up x fwd, fwd = right x up
        t.right = cross(t.up, t.fwd);
        normalize(t.right);
        t.fwd = cross(t.right, t.up);
        normalize(t.fwd);
    }
    ExiMat m;                                               // FUN_0039d2e0 identity, then the rows
    for (int i = 0; i < 16; ++i) m.m[size_t(i)] = (i % 5 == 0) ? 1.0f : 0.0f;
    for (int k = 0; k < 3; ++k) {
        m.m[size_t(k)] = t.right[size_t(k)] * 100.0f;
        m.m[size_t(4 + k)] = t.up[size_t(k)] * 100.0f;
        m.m[size_t(8 + k)] = t.fwd[size_t(k)] * 100.0f;
    }
    m.m[12] = t.pos[0];
    m.m[13] = t.pos[1] + 0.15f;
    m.m[14] = t.pos[2];
    effects().setMatrix(o.I(0x24), m);                      // FUN_00112770
}

// ---------------------------------------------------------------------------------------------------------------
// Element bolt
// ---------------------------------------------------------------------------------------------------------------
// orig FUN_001e7240(obj, player, bone, element, atk): owner / element / power, velocity = owner forward * 20
// (DAT_00464790), position = the bone's world position (joint matrix x model world, FUN_0039d9a0), then by element
// the SE (0x116 / 0x10c / 0x161 at the position) and the flying effect (0x2c / 0x27 / 0x47, FUN_00112190(0, fx, pos,
// 0, (100, 100, 100, 1))) kept at +0x24.
void boltLaunch(Chr& c, Chr& pl, const char* bone, int element, int atk) {
    ObjData& o = od(c);
    o.P(0x28) = &pl;
    o.I(0x2c) = element;
    o.I(0x30) = atk;
    const Vec3f& f = pl.xf.m.fwd;
    o.F(0x34) = f[0] * 20.0f;
    o.F(0x38) = f[1] * 20.0f;
    o.F(0x3c) = f[2] * 20.0f;
    // UNVERIFIED: Hit_a / Hit_b pass no bone; the original then looks up a null name (vt+0x70) and reads the joint
    // matrix at that index. The port uses the actor matrix (the model's origin) for an unknown joint.
    const int j = jointIndex(pl, bone);
    const std::vector<alchemy::Mat4>& pose = chrTickPose(pl);
    const alchemy::Mat4 actor = chrActorMatrix(pl);
    const alchemy::Mat4 w = (j >= 0 && static_cast<size_t>(j) < pose.size()) ? alchemy::mul(pose[size_t(j)], actor) : actor;
    c.xf.m.pos = {w.m[12], w.m[13], w.m[14]};
    c.prevPos = c.xf.m.pos;
    int fx = -1;
    if ((element & 1) != 0) {
        objSe3d(0x116, c.xf.m.pos);
        fx = 0x2c;
    } else if ((element & 2) != 0) {
        objSe3d(0x10c, c.xf.m.pos);
        fx = 0x27;
    } else if ((element & 4) != 0) {
        objSe3d(0x161, c.xf.m.pos);
        fx = 0x47;
    }
    const float scale[4] = {100.0f, 100.0f, 100.0f, 1.0f};
    o.I(0x24) = fx >= 0 ? effects().spawn(0.0f, fx, c.xf.m.pos.data(), nullptr, scale) : -1;
}

// orig FUN_001e7580: the burst 0x2d / 0x28 / 0x48 by element at the position (scale 100), then FUN_00207350
void boltEnd(Chr& c) {
    const int el = od(c).I(0x2c);
    const int fx = (el & 1) != 0 ? 0x2d : (el & 2) != 0 ? 0x28 : (el & 4) != 0 ? 0x48 : -1;
    if (fx >= 0) {
        const float scale[4] = {100.0f, 100.0f, 100.0f, 1.0f};
        effects().spawn(0.0f, fx, c.xf.m.pos.data(), nullptr, scale);
    }
    entityRemove(c);
}

// orig FUN_001e7440: wall sweep FUN_00143150(pos, velocity, &10.0 (DAT_00464798)) == 1 -> end; hit sphere
// FUN_0014ad00(R 30, power (float)+0x30, mgr, obj, 0, pos, m1 element, 0, 0, weapon 0, exclude +0x28) -> end;
// else move by the velocity and the effect follows (FUN_001122d0).
void boltTick(Chr& c) {
    ObjData& o = od(c);
    Chr* w = owner(c);
    float d = 0.0f;
    const float v[3] = {o.F(0x34), o.F(0x38), o.F(0x3c)};
    if (raycast(c.xf.m.pos.data(), v, 10.0f, &d)) {
        boltEnd(c);
        return;
    }
    if (hitManager().testPoint(30.0f, static_cast<float>(o.I(0x30)), &c, 0, c.xf.m.pos,
                               static_cast<uint32_t>(o.I(0x2c)), 0, 0, 0, w)) {
        boltEnd(c);
        return;
    }
    c.xf.m.pos = {c.xf.m.pos[0] + v[0], c.xf.m.pos[1] + v[1], c.xf.m.pos[2] + v[2]};
    effects().setPosition(o.I(0x24), c.xf.m.pos.data());
}

const bool gInstalled = [] {
    CombatHooks& h = combatHooks();
    h.swingWave = [](Chr& pl, int atk) {                    // FUN_001e6550
        waveLaunch(*newShot(kWave), pl, atk);
    };
    h.elementBolt = [](Chr& pl, const char* bone, int element, int atk) {   // FUN_001e70c0
        boltLaunch(*newShot(kBolt), pl, bone, element, atk);
    };
    return true;
}();

}  // namespace

bool swingShotTick(Chr& c) {
    if (c.obj == nullptr || c.obj->cls != ObjClass::Helper) return false;
    if (c.obj->helperKind == kWave) waveTick(c);
    else if (c.obj->helperKind == kBolt) boltTick(c);
    else return false;
    return true;
}

// destructors FUN_001e6650 / FUN_001e71c0: the flying effect +0x24 stopped (FUN_00112560); the wave also frees its
// physics object (FUN_0012da60, owned by the record here)
bool swingShotDestroy(Chr& c) {
    if (c.obj == nullptr || c.obj->cls != ObjClass::Helper) return false;
    if (c.obj->helperKind != kWave && c.obj->helperKind != kBolt) return false;
    if (c.obj->I(0x24) != -1) effects().stop(c.obj->I(0x24));
    return true;
}

}  // namespace baroque::game
