#pragma once
// Puts a body's hands where its player's first-person hands are: shifts the body, bends its legs and arms, sets head and fingers. And lets it climb ladders.
// Pure math, checked by tests/limbs_test.cpp. In both skeletons a limb's bones point along their own x and bend around their own y.
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace metro_coop::limbs {
using namespace DirectX;

struct Local { XMFLOAT4 turn, at, rest; };  // the engine's record of a bone in its parent's axes: the turn backwards (conjugate), the place
struct Arm { uint8_t upper, fore, hand, finger[15]; };
struct Leg { uint8_t thigh, calf, foot; };
struct Body {  // bone numbers of one skeleton
    int count = 0;
    uint8_t order[256] = {};  // parents before their children
    uint16_t parent[256] = {};  // 0xFFFF = none
    uint8_t root = 0, neck = 0, head = 0, spine[4] = {};  // spine: from the pelvis up
    Arm arm[2] = {};
    Leg leg[2] = {};
};
struct Hold { XMFLOAT3 hand, elbow; XMFLOAT4 turn; XMFLOAT4 finger[15]; bool seen = true, neck = false; };  // elbow: far out on the side it is on; finger: its turn in the axes of the joint before it; neck: places count from the body's neck
struct Pose {  // in the axes of the body (x right, y up, z ahead) and from its origin
    bool place = false;  // the hands are on a thing: the body goes to where its player's eyes are. Else it stays
    XMFLOAT3 neck = {};
    XMFLOAT4 view = {0, 0, 0, 1};
    Hold arm[2] = {};
};

struct Spot { XMVECTOR turn, at; };
inline Spot child(const Spot& parent, const Local& l) {
    return {XMQuaternionMultiply(XMQuaternionConjugate(XMLoadFloat4(&l.turn)), parent.turn), XMVectorAdd(parent.at, XMVector3Rotate(XMLoadFloat4(&l.at), parent.turn))};
}
inline void set_turn(Local& l, FXMVECTOR turn, FXMVECTOR parent) {  // so that the bone has this turn in the body's axes
    XMStoreFloat4(&l.turn, XMQuaternionNormalize(XMQuaternionConjugate(XMQuaternionMultiply(turn, XMQuaternionConjugate(parent)))));
}
inline void tree(const Local* l, const Body& b, Spot* out) {
    for (int i = 0; i < b.count; ++i) {
        const int k = b.order[i];
        out[k] = b.parent[k] == 0xFFFF ? child({XMQuaternionIdentity(), XMVectorZero()}, l[k]) : child(out[b.parent[k]], l[k]);
    }
}
inline XMVECTOR axes(FXMVECTOR x, FXMVECTOR y) {
    XMMATRIX m;
    m.r[0] = x, m.r[1] = y, m.r[2] = XMVector3Cross(x, y), m.r[3] = g_XMIdentityR3;
    return XMQuaternionRotationMatrix(m);
}
// Two bones from a to b: their turns, with the joint on the side of `joint`. What is out of reach is pointed at.
inline void bend(FXMVECTOR from, FXMVECTOR to, FXMVECTOR joint, float first, float second, XMVECTOR* turn1, XMVECTOR* turn2) {
    const XMVECTOR way = XMVectorSubtract(to, from);
    const float far1 = XMVectorGetX(XMVector3Length(way)), len = (std::clamp)(far1, fabsf(first - second) + 0.01f, (first + second) * 0.9995f);
    const XMVECTOR u = far1 > 1e-4f ? XMVectorScale(way, 1 / far1) : g_XMIdentityR2;
    XMVECTOR side = XMVectorSubtract(joint, from);
    side = XMVectorSubtract(side, XMVectorScale(u, XMVectorGetX(XMVector3Dot(side, u))));
    if (XMVectorGetX(XMVector3LengthSq(side)) < 1e-6f) side = XMVector3Orthogonal(u);
    side = XMVector3Normalize(side);
    const float c = (first * first + len * len - second * second) / (2 * first * len), s = sqrtf((std::max)(0.f, 1 - c * c));
    const XMVECTOR x1 = XMVectorAdd(XMVectorScale(u, c), XMVectorScale(side, s)),
                   x2 = XMVector3Normalize(XMVectorSubtract(XMVectorScale(u, len), XMVectorScale(x1, first))), y = XMVector3Cross(side, u);
    *turn1 = axes(x1, y), *turn2 = axes(x2, y);
}
inline float length(const Local& l) { return XMVectorGetX(XMVector3Length(XMLoadFloat4(&l.at))); }

struct Foot { XMFLOAT3 at = {}, from = {}; float step = 1; };  // how far it stands from where the animation has it; step 1 = it stands
struct State {  // of one body, from frame to frame
    float arm[2] = {}, place = 0, climb = 0;  // 0..1: how far they are in the pose
    XMFLOAT3 neck = {}, base = {};  // base: where the feet belong. Follows the hips slowly, so that they stand while the body sways
    XMFLOAT4 view = {0, 0, 0, 1};
    // A scene puts its player behind the door while the hands are still at it. From the body's axes at the last apply() to those of now, and from those when the hands came on
    XMFLOAT4X4 moved = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, since = moved;
    Foot foot[2] = {};
    float nod = 0, down = 0;  // nod 0..1: how far the head follows its player's look; down: that look
};
inline float smooth(float x) { return x * x * (3 - 2 * x); }
inline float size(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
// The motions of the first-person hands begin and end with the arms straight out to the sides, where their player does not see them. hand: from the neck, in the axes of the view
inline bool in_view(const XMFLOAT3& hand) { return fabsf(hand.x) < (std::max)(0.4f, 1.2f * hand.z) || fabsf(hand.y) > 0.35f; }
// One frame on. False: nothing left of the pose
inline bool tick(State& s, bool hold, const Pose& p, float dt) {
    for (int i = 0; i < 2; ++i) s.arm[i] = (std::clamp)(s.arm[i] + dt * (hold && p.arm[i].seen ? 3.f : -1.7f), 0.f, 1.f);
    s.place = (std::clamp)(s.place + dt * (hold && p.place ? 2.5f : -1.5f), 0.f, 1.f);
    if (!hold || !p.place) XMStoreFloat4x4(&s.since, XMMatrixIdentity());
    const auto back = [](const Foot& f) { return f.step >= 1 && size(XMLoadFloat3(&f.at)) < 1e-3f; };
    return s.arm[0] + s.arm[1] > 0 || s.place > 0 || !back(s.foot[0]) || !back(s.foot[1]);
}

inline void apply(Local* l, const Body& b, const Pose& p, State& s, float dt) {
    Spot now[256];
    tree(l, b, now);
    const XMVECTOR up = g_XMIdentityR1;
    const float arm[2] = {smooth(s.arm[0]), smooth(s.arm[1])}, place = smooth(s.place);
    const auto put_root = [&](const Spot& r) {
        const float w = l[b.root].at.w;
        set_turn(l[b.root], r.turn, XMQuaternionIdentity());
        XMStoreFloat4(&l[b.root].at, XMVectorSetW(r.at, w));
        tree(l, b, now);
    };
    if (p.place) s.neck = p.neck, s.view = p.view;
    if (s.place > 0 || s.foot[0].step < 1 || s.foot[1].step < 1 || size(XMLoadFloat3(&s.foot[0].at)) + size(XMLoadFloat3(&s.foot[1].at)) > 0) {
        // The body turns to where its player looks, all but what the head can do alone
        const XMVECTOR view = XMLoadFloat4(&s.view), pivot = now[b.neck].at;
        XMFLOAT3 to;
        XMStoreFloat3(&to, XMVector3Rotate(g_XMIdentityR2, view));
        if (to.x * to.x + to.z * to.z < 0.1f) XMStoreFloat3(&to, XMVectorScale(XMVector3Rotate(up, view), to.y > 0 ? -1.f : 1.f));  // straight up or down
        const float ahead = atan2f(to.x, to.z);
        const XMMATRIX moved = XMLoadFloat4x4(&s.moved), since = XMMatrixMultiply(XMLoadFloat4x4(&s.since), moved);
        XMStoreFloat4x4(&s.since, since);
        const XMVECTOR turn = XMQuaternionRotationNormal(up, (ahead - (std::clamp)(ahead, -0.4f, 0.4f)) * place + atan2f(s.since._31, s.since._33) * (1 - place));
        const auto turned = [&](const Spot& x) { return Spot{XMQuaternionMultiply(x.turn, turn), XMVectorAdd(pivot, XMVector3Rotate(XMVectorSubtract(x.at, pivot), turn))}; };
        const Spot stood[2] = {now[b.leg[0].foot], now[b.leg[1].foot]};
        Spot foot[2] = {turned(stood[0]), turned(stood[1])};
        const auto stay = [&](XMFLOAT3& v, FXMVECTOR from) { XMStoreFloat3(&v, XMVectorSetY(XMVectorSubtract(XMVector3Transform(XMVectorAdd(from, XMLoadFloat3(&v)), moved), from), 0)); };
        stay(s.base, pivot);
        for (int i = 0; i < 2; ++i) stay(s.foot[i].at, stood[i].at), stay(s.foot[i].from, stood[i].at);
        put_root(turned(now[b.root]));
        // With a gun one shoulder is ahead. The chest turns until both are as far from the work
        XMFLOAT3 line;
        XMStoreFloat3(&line, XMVectorSubtract(now[b.arm[1].upper].at, now[b.arm[0].upper].at));
        const float twist = remainderf(ahead - atan2f(-line.z, line.x), XM_2PI) * place;
        XMVECTOR below = now[b.parent[b.spine[0]]].turn;
        for (int k = 0; k < 4; ++k) {
            const XMVECTOR t = XMQuaternionMultiply(now[b.spine[k]].turn, XMQuaternionRotationNormal(up, twist * (k + 1) / 4));
            set_turn(l[b.spine[k]], t, below);
            below = t;
        }
        tree(l, b, now);
        // The neck goes over the place where its player's is, and down as far. Up only if the hands do not reach
        XMVECTOR way = XMVectorSubtract(XMVectorLerp(XMVector3Transform(now[b.neck].at, since), XMLoadFloat3(&s.neck), place), now[b.neck].at), more = XMVectorZero();
        const float rise = XMVectorGetY(way), floor = rise - (std::clamp)(rise, -0.8f, 0.2f);  // a scene may have put the body on another floor than its player's eyes are on
        way = XMVectorSetY(way, (std::clamp)(rise, -0.8f, 0.f) + floor);
        for (int i = 0; p.place && i < 16; ++i) {
            const Arm& a = b.arm[i & 1];
            if (p.arm[i & 1].neck) continue;
            const XMVECTOR lack = XMVectorSubtract(XMLoadFloat3(&p.arm[i & 1].hand), XMVectorAdd(XMVectorAdd(now[a.upper].at, way), more));
            const float reach = (length(l[a.fore]) + length(l[a.hand])) * 0.95f, far1 = size(lack);
            if (far1 > reach) more = XMVectorAdd(more, XMVectorScale(lack, (1 - reach / far1) * arm[i & 1]));
        }
        way = XMVectorAdd(way, XMVectorScale(XMVectorClamp(more, XMVectorReplicate(-0.4f), XMVectorReplicate(0.4f)), place));
        // A foot stands until it is too far from under the body, then it makes a step, one after the other
        const XMVECTOR base = XMLoadFloat3(&s.base), level = XMVectorSetY(way, 0);
        const bool far1 = size(XMVectorSubtract(level, base)) > 0.4f;
        XMStoreFloat3(&s.base, s.place < 1 || far1 ? level : XMVectorLerp(base, level, 1 - expf(-dt)));
        float room = 1;  // how far the hips can go up with both soles on the floor
        for (int i = 0; i < 2; ++i) {
            Foot& f = s.foot[i];
            const XMVECTOR want = XMVectorSetY(XMVectorAdd(XMVectorSubtract(foot[i].at, stood[i].at), XMLoadFloat3(&s.base)), 0);
            const float lag = size(XMVectorSubtract(want, XMLoadFloat3(&f.at)));
            if (f.step >= 1 && (s.foot[1 - i].step >= 1 || lag > 0.8f) && lag > (s.place > 0 ? 0.2f : 0)) f.step = 0, f.from = f.at;
            if (f.step < 1) {
                f.step = (std::min)(1.f, f.step + dt / 0.3f * (std::max)(1.f, size(XMVectorSubtract(want, XMLoadFloat3(&f.from))) / 0.4f));  // a scene may run through its door
                XMStoreFloat3(&f.at, XMVectorLerp(XMLoadFloat3(&f.from), want, smooth(f.step)));
            }
            foot[i].at = XMVectorAdd(XMVectorAdd(stood[i].at, XMLoadFloat3(&f.at)), XMVectorSet(0, floor + 0.08f * sinf(XM_PI * f.step), 0, 0));
            const Leg& g = b.leg[i];
            XMFLOAT3 hip;
            XMStoreFloat3(&hip, XMVectorSubtract(XMVectorAdd(now[g.thigh].at, way), foot[i].at));
            const float full = (length(l[g.calf]) + length(l[g.foot])) * 0.99f;
            room = (std::min)(room, sqrtf((std::max)(0.f, full * full - hip.x * hip.x - hip.z * hip.z)) - hip.y);
        }
        way = XMVectorAdd(way, XMVectorSet(0, (std::clamp)(room, -0.1f, 0.f), 0, 0));  // a foot that is far behind does not pull it down, it comes off the floor
        put_root({now[b.root].turn, XMVectorAdd(now[b.root].at, way)});
        // Head: its x is up, y left, z ahead
        const XMVECTOR look = axes(XMVector3Rotate(up, view), XMVectorNegate(XMVector3Rotate(g_XMIdentityR0, view)));
        set_turn(l[b.head], XMQuaternionSlerp(now[b.head].turn, look, place), now[b.parent[b.head]].turn);
        const XMVECTOR front = XMVectorScale(XMVector3Rotate(g_XMIdentityR0, now[b.root].turn), 0.5f * place);  // the root's x looks ahead: so do the knees
        for (int i = 0; i < 2; ++i) {
            const Leg& g = b.leg[i];
            XMVECTOR t1, t2;
            bend(now[g.thigh].at, foot[i].at, XMVectorAdd(now[g.calf].at, front), length(l[g.calf]), length(l[g.foot]), &t1, &t2);
            set_turn(l[g.thigh], t1, now[b.parent[g.thigh]].turn);
            set_turn(l[g.calf], t2, t1);
            set_turn(l[g.foot], foot[i].turn, t2);
        }
    }
    XMStoreFloat4x4(&s.moved, XMMatrixIdentity());
    for (int i = 0; i < 2; ++i) {
        const Arm& a = b.arm[i];
        const Hold& h = p.arm[i];
        const float arms = arm[i];
        if (arms <= 0) continue;
        const XMVECTOR origin = h.neck ? now[b.neck].at : XMVectorZero();
        XMVECTOR t1, t2;
        const XMVECTOR hand = XMVectorLerp(now[a.hand].at, XMVectorAdd(origin, XMLoadFloat3(&h.hand)), arms);
        // The shoulder goes along when the arm gets long: a straight one looks stiff
        const int c = b.parent[a.upper];
        const XMVECTOR lack = XMVectorSubtract(hand, now[a.upper].at), bone = XMVectorSubtract(now[a.upper].at, now[c].at);
        if (const float far1 = size(lack), go = (std::clamp)(far1 - 0.85f * (length(l[a.fore]) + length(l[a.hand])), 0.f, 0.1f) * arms; go > 0) {
            const XMVECTOR x = XMVector3Normalize(bone), y = XMVector3Normalize(XMVectorAdd(bone, XMVectorScale(lack, go / far1)));
            now[c].turn = XMQuaternionMultiply(now[c].turn, XMQuaternionNormalize(XMVectorSetW(XMVector3Cross(x, y), 1 + XMVectorGetX(XMVector3Dot(x, y)))));
            set_turn(l[c], now[c].turn, now[b.parent[c]].turn);
            now[a.upper] = child(now[c], l[a.upper]);
        }
        const XMVECTOR from = now[a.upper].at;
        const auto side = [&](FXMVECTOR to) { return XMVector3Normalize(XMVectorSubtract(to, from)); };
        const XMVECTOR elbow = XMVectorAdd(from, XMVectorLerp(side(now[a.fore].at), side(XMVectorAdd(origin, XMLoadFloat3(&h.elbow))), arms));
        bend(from, hand, elbow, length(l[a.fore]), length(l[a.hand]), &t1, &t2);
        set_turn(l[a.upper], t1, now[b.parent[a.upper]].turn);
        set_turn(l[a.fore], t2, t1);
        set_turn(l[a.hand], XMQuaternionSlerp(now[a.hand].turn, XMLoadFloat4(&h.turn), arms), t2);
        for (int k = 0; k < 15; ++k) {
            Local& f = l[a.finger[k]];
            XMStoreFloat4(&f.turn, XMQuaternionConjugate(XMQuaternionSlerp(XMQuaternionConjugate(XMLoadFloat4(&f.turn)), XMLoadFloat4(&h.finger[k]), arms)));
        }
    }
}

// The engine's graph has nothing to blend a player's jump and fall from: the head goes up by 25 cm in one frame, and the hands go as far when a scene throws its player through a door. Where head or
// hands come that far from where their speed takes them, the body goes over from what was shown last, in 0.15 s. Other movement stays below 13 cm (the head when a crouch ends) and 19 (the hands at a gun change)
struct Glide { Local shown[256], from[256]; XMFLOAT3 at[3], speed[3]; float left = 0; int count = 0; };
inline void glide(Local* l, const Body& b, Glide& g, float dt) {
    if (dt > 0) {
        Spot now[256];
        tree(l, b, now);
        const bool first = g.count != b.count || dt >= 0.1f;  // nothing was shown just before
        bool jerk = false;
        for (int i = 0; i < 3; ++i) {
            const XMVECTOR at = i < 2 ? XMVectorSubtract(now[b.arm[i].hand].at, now[b.head].at) : now[b.head].at, step = XMVectorSubtract(at, XMLoadFloat3(&g.at[i]));
            jerk |= size(XMVectorSubtract(step, XMVectorScale(XMLoadFloat3(&g.speed[i]), dt))) > (i < 2 ? 13.f : 8.4f) * dt;  // 22 and 14 cm at 60 frames a second
            XMStoreFloat3(&g.at[i], at), XMStoreFloat3(&g.speed[i], XMVectorScale(step, first ? 0 : 1 / dt));
        }
        if (first) g.left = 0;
        else if (jerk) g.left = 1, memcpy(g.from, g.shown, sizeof(Local) * b.count);
    }
    g.left = (std::max)(0.f, g.left - dt / 0.15f);
    for (int i = 0; g.left > 0 && i < b.count; ++i) {
        XMStoreFloat4(&l[i].turn, XMQuaternionSlerp(XMLoadFloat4(&l[i].turn), XMLoadFloat4(&g.from[i].turn), smooth(g.left)));
        XMStoreFloat4(&l[i].at, XMVectorLerp(XMLoadFloat4(&l[i].at), XMLoadFloat4(&g.from[i].at), smooth(g.left)));
    }
    memcpy(g.shown, l, sizeof(Local) * b.count), g.count = b.count;
}

inline float head_down(FXMVECTOR turn) { return -asinf((std::clamp)(XMVectorGetY(XMVector3Rotate(g_XMIdentityR2, turn)), -1.f, 1.f)); }
// The head looks as far down (radians) as its player does. The neck takes half of what the animation lacks. Gives back how far down the animation has it
inline float nod(Local* l, const Body& b, State& s, float down, float dt) {
    Spot now[256];
    tree(l, b, now);
    s.down += ((std::clamp)(down, -0.8f, 0.9f) - s.down) * (1 - expf(-12 * dt));
    const float is = head_down(now[b.head].turn), more = (s.down - is) * smooth(s.nod) * (1 - smooth(s.place));
    const XMVECTOR right = XMVector3Cross(g_XMIdentityR1, XMVector3Rotate(g_XMIdentityR2, now[b.head].turn));
    if (size(right) < 0.1f) return is;  // it looks straight up or down
    const XMVECTOR axis = XMVector3Normalize(right), neck = XMQuaternionMultiply(now[b.neck].turn, XMQuaternionRotationNormal(axis, more / 2));
    set_turn(l[b.neck], neck, now[b.parent[b.neck]].turn);
    set_turn(l[b.head], XMQuaternionMultiply(now[b.head].turn, XMQuaternionRotationNormal(axis, more)), neck);
    return is;
}

// Hands on the thighs, for a body that crouches without a gun. For apply(), with the bones as the animation has them
inline Pose rest(const Local* l, const Body& b) {
    Spot now[256];
    tree(l, b, now);
    Pose r;
    const XMVECTOR up = g_XMIdentityR1, neck = now[b.neck].at, ahead = XMVector3Normalize(XMVectorSetY(XMVector3Rotate(g_XMIdentityR0, now[b.root].turn), 0)), right = XMVector3Cross(up, ahead);
    for (int i = 0; i < 2; ++i) {
        const XMVECTOR hip = now[b.leg[i].thigh].at, knee = now[b.leg[i].calf].at, along = XMVector3Normalize(XMVectorSubtract(knee, hip)), out = XMVectorAdd(ahead, up);
        const XMVECTOR top = XMVector3Normalize(XMVectorSubtract(out, XMVectorMultiply(along, XMVector3Dot(out, along))));  // the side of the thigh that a hand lies on
        XMVECTOR hand = XMVectorAdd(XMVectorLerp(hip, knee, 0.6f), XMVectorScale(top, 0.1f));
        const float over = size(XMVectorSubtract(hand, now[b.arm[i].upper].at)) - 0.9f * (length(l[b.arm[i].fore]) + length(l[b.arm[i].hand]));
        hand = XMVectorSubtract(hand, XMVectorScale(along, (std::max)(0.f, over)));  // a thigh that points down is too long for the arm
        XMStoreFloat3(&r.arm[i].hand, XMVectorSubtract(hand, neck));
        const XMVECTOR elbow = XMVectorAdd(XMVectorScale(right, i ? 1.5f : -1.5f), XMVectorAdd(XMVectorScale(up, -0.8f), XMVectorScale(ahead, -1)));
        XMStoreFloat3(&r.arm[i].elbow, XMVectorAdd(XMVectorSubtract(now[b.arm[i].upper].at, neck), elbow));
        XMStoreFloat4(&r.arm[i].turn, axes(along, XMVector3Cross(along, top)));  // the palm is on the side of the hand's z
        for (int k = 0; k < 15; ++k) XMStoreFloat4(&r.arm[i].finger[k], k < 3 ? XMQuaternionConjugate(XMLoadFloat4(&l[b.arm[i].finger[k]].turn)) : XMQuaternionRotationNormal(up, -0.25f));
        r.arm[i].neck = true;
    }
    return r;
}

// On a ladder: hands and feet hold the rungs and go up 0.9 m at a time, the left hand with the right foot. Where they are follows from the height alone, so up, down
// and standing still come by themselves. (The game climbs 3.5 m in a second: smaller steps would be a flutter.)
struct Ladder { XMFLOAT3 at = {}; float ahead = 0, height = 0; };  // the middle line of its rungs at the body's feet and which way it is, in the axes of the body; how high the body is on it
inline void climb(Local* l, const Body& b, const Ladder& on, float w) {  // w: 0 = not at all, 1 = quite
    Spot now[256];
    tree(l, b, now);
    const XMVECTOR up = g_XMIdentityR1, turn = XMQuaternionRotationNormal(up, on.ahead), ahead = XMVector3Rotate(g_XMIdentityR2, turn), right = XMVector3Rotate(g_XMIdentityR0, turn),
                   left = XMVectorNegate(right), rungs = XMLoadFloat3(&on.at);
    const auto spot = [&](float x, float y, float z) {  // from the middle line: to the right, up, towards the ladder
        return XMVectorAdd(rungs, XMVectorAdd(XMVectorScale(right, x), XMVectorAdd(XMVectorScale(up, y), XMVectorScale(ahead, z))));
    };
    const auto turned = [&](int bone, FXMVECTOR to) {
        const XMVECTOR t = XMQuaternionSlerp(now[bone].turn, to, w);
        set_turn(l[bone], t, b.parent[bone] == 0xFFFF ? XMQuaternionIdentity() : now[b.parent[bone]].turn);
        tree(l, b, now);
    };
    const float rest = l[b.root].at.w;
    XMStoreFloat4(&l[b.root].at, XMVectorSetW(XMVectorLerp(now[b.root].at, spot(0, 0.95f, -0.36f), w), rest));
    turned(b.root, axes(ahead, up));
    for (int k = 0; k < 4; ++k) turned(b.spine[k], axes(up, left));
    for (int i = 0; i < 2; ++i) {  // the left ones, the right ones
        const float side = i ? 1.f : -1.f;
        const auto rung = [&](float half, float* away) {  // how far below its highest rung a limb is now, and how far from the ladder on the way to the next
            const float x = on.height / 0.9f + half, u = x - floorf(x), go = (std::max)(0.f, u * 2 - 1);
            *away = 0.08f * sinf(XM_PI * go);
            return u < 0.5f ? -0.9f * u : -0.45f * (1 - smooth(go));
        };
        float away;
        const float hand = rung(i ? 0.5f : 0, &away);
        const Arm& a = b.arm[i];
        XMVECTOR t1, t2;
        bend(now[a.upper].at, XMVectorLerp(now[a.hand].at, spot(side * 0.19f, 1.68f + hand, 0.08f - away), w),
             XMVectorLerp(now[a.fore].at, XMVectorAdd(now[a.upper].at, XMVectorSubtract(spot(side * 0.2f, -0.4f, 0), rungs)), w), length(l[a.fore]), length(l[a.hand]), &t1, &t2);
        set_turn(l[a.upper], t1, now[b.parent[a.upper]].turn);
        set_turn(l[a.fore], t2, t1);
        // The palm is on the side of the hand's z, and there the fingers bend to
        set_turn(l[a.hand], XMQuaternionSlerp(now[a.hand].turn, axes(XMVectorAdd(XMVectorScale(up, 0.8f), XMVectorScale(ahead, 0.6f)), left), w), t2);
        for (int k = 3; k < 15; ++k) {
            Local& f = l[a.finger[k]];
            XMStoreFloat4(&f.turn, XMQuaternionConjugate(XMQuaternionSlerp(XMQuaternionConjugate(XMLoadFloat4(&f.turn)), XMQuaternionRotationNormal(up, k % 3 == 1 ? -1.4f : -0.9f), w)));
        }
        const float foot = rung(i ? 0 : 0.5f, &away);
        const Leg& g = b.leg[i];
        bend(now[g.thigh].at, XMVectorLerp(now[g.foot].at, spot(side * 0.12f, 0.62f + foot, -0.05f - away), w),
             XMVectorLerp(now[g.calf].at, XMVectorAdd(now[g.thigh].at, XMVectorSubtract(spot(side * 0.15f, 0, 0.5f), rungs)), w), length(l[g.calf]), length(l[g.foot]), &t1, &t2);
        set_turn(l[g.thigh], t1, now[b.parent[g.thigh]].turn);
        set_turn(l[g.calf], t2, t1);
        set_turn(l[g.foot], XMQuaternionSlerp(now[g.foot].turn, axes(XMVectorNegate(up), right), w), t2);
    }
}

// A pose at a thing, from the thing's axes to the body's. An arm that is not seen lets go where it was last
inline Pose taken(Pose p, FXMMATRIX to, const Pose& last) {
    const XMVECTOR turn = XMQuaternionRotationMatrix(to);
    const auto place = [&](XMFLOAT3& v) { XMStoreFloat3(&v, XMVector3Transform(XMLoadFloat3(&v), to)); };
    const auto turned = [&](XMFLOAT4& q) { XMStoreFloat4(&q, XMQuaternionMultiply(XMLoadFloat4(&q), turn)); };
    if (p.place) {
        place(p.neck), turned(p.view);
        p.place = p.neck.x * p.neck.x + p.neck.z * p.neck.z < 100;  // 4.7 m while the bomb of l14 is laid down. Farther away the scene shows its player another place: the hands alone
        for (Hold& a : p.arm) {
            place(a.hand), place(a.elbow), turned(a.turn);
            if (a.neck = !p.place; a.neck) for (XMFLOAT3* v : {&a.hand, &a.elbow}) v->x -= p.neck.x, v->y -= p.neck.y, v->z -= p.neck.z;
        }
    }
    for (int i = 0; i < 2; ++i) if (!p.arm[i].seen) p.arm[i] = last.arm[i], p.arm[i].seen = false;
    return p;
}

// Between two poses of the same kind
inline Pose between(const Pose& a, const Pose& b, float w) {
    const auto at = [w](const XMFLOAT3& x, const XMFLOAT3& y) { XMFLOAT3 r; XMStoreFloat3(&r, XMVectorLerp(XMLoadFloat3(&x), XMLoadFloat3(&y), w)); return r; };
    const auto turn = [w](const XMFLOAT4& x, const XMFLOAT4& y) { XMFLOAT4 r; XMStoreFloat4(&r, XMQuaternionSlerp(XMLoadFloat4(&x), XMLoadFloat4(&y), w)); return r; };
    Pose r = b;
    r.neck = at(a.neck, b.neck), r.view = turn(a.view, b.view);
    for (int i = 0; i < 2; ++i) {
        r.arm[i].hand = at(a.arm[i].hand, b.arm[i].hand), r.arm[i].elbow = at(a.arm[i].elbow, b.arm[i].elbow), r.arm[i].turn = turn(a.arm[i].turn, b.arm[i].turn);
        for (int k = 0; k < 15; ++k) r.arm[i].finger[k] = turn(a.arm[i].finger[k], b.arm[i].finger[k]);
    }
    return r;
}
}  // namespace metro_coop::limbs
