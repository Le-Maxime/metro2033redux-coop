// Self-check for the pose of the other player's hands (src/limbs.h). Exit code 0 = fine.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <vector>

#include "../src/limbs.h"

using namespace DirectX;
using namespace metro_coop::limbs;

static XMFLOAT4 turned(float x, float y, float z) { XMFLOAT4 q; XMStoreFloat4(&q, XMQuaternionRotationRollPitchYaw(x, y, z)); return q; }
static XMFLOAT4 back(FXMVECTOR q) { XMFLOAT4 r; XMStoreFloat4(&r, XMQuaternionConjugate(q)); return r; }
static float off(FXMVECTOR a, const XMFLOAT3& b) { return XMVectorGetX(XMVector3Length(XMVectorSubtract(a, XMLoadFloat3(&b)))); }
static float angle(FXMVECTOR a, const XMFLOAT4& b) { return 2 * acosf((std::min)(1.f, fabsf(XMVectorGetX(XMQuaternionDot(a, XMLoadFloat4(&b)))))); }

int main() {
    // A small body: root 1 m up, spine and neck straight up, arms and legs bent around their y like the engine's
    Body b;
    std::vector<Local> l;
    const auto bone = [&](int parent, FXMVECTOR turn, float x, float y, float z) {
        b.order[l.size()] = (uint8_t)l.size(), b.parent[l.size()] = parent < 0 ? 0xFFFF : (uint16_t)parent;
        l.push_back({back(turn), {x, y, z, 0}, {}});
        b.count = (int)l.size();
        return (uint8_t)(l.size() - 1);
    };
    const XMVECTOR none = XMQuaternionIdentity();
    // the root's x looks ahead, y up, z to the left; the neck's x up, y left, z ahead
    b.root = bone(-1, axes(g_XMIdentityR2, g_XMIdentityR1), 0, 1, 0);
    const XMVECTOR root = axes(g_XMIdentityR2, g_XMIdentityR1), upright = axes(g_XMIdentityR1, XMVectorNegate(g_XMIdentityR0));
    for (int i = 0; i < 4; ++i) b.spine[i] = bone(i ? b.spine[i - 1] : b.root, i ? none : XMQuaternionMultiply(upright, XMQuaternionConjugate(root)), i ? 0.15f : 0, i ? 0 : 0.05f, 0);
    b.neck = bone(b.spine[3], none, 0.12f, 0, 0);
    b.head = bone(b.neck, none, 0.08f, 0, 0);
    const XMVECTOR down = axes(XMVectorNegate(g_XMIdentityR1), g_XMIdentityR0), bent = XMQuaternionRotationNormal(g_XMIdentityR1, 0.6f);
    for (int i = 0; i < 2; ++i) {
        const float side = i ? 1.f : -1.f;
        Arm& a = b.arm[i];
        const uint8_t clavicle = bone(b.spine[3], none, 0.02f, -side * 0.03f, 0);
        a.upper = bone(clavicle, XMQuaternionMultiply(down, XMQuaternionConjugate(upright)), 0, -side * 0.15f, 0);
        a.fore = bone(a.upper, bent, 0.33f, 0, 0), a.hand = bone(a.fore, none, 0.31f, 0, 0);
        for (int k = 0; k < 15; ++k) a.finger[k] = bone(k % 3 ? a.finger[k - 1] : a.hand, none, 0.04f, 0, 0);
        Leg& g = b.leg[i];
        g.thigh = bone(b.root, XMQuaternionMultiply(down, XMQuaternionConjugate(root)), 0, 0, -side * 0.1f);
        g.calf = bone(g.thigh, XMQuaternionRotationNormal(g_XMIdentityR1, -0.1f), 0.495f, 0, 0), g.foot = bone(g.calf, none, 0.483f, 0, 0);
    }
    const std::vector<Local> rest = l;
    Spot was[256], now[256];
    tree(l.data(), b, was);

    Pose p;
    p.place = true, p.neck = {0.25f, 1.2f, 0.4f};  // 0.42 m lower
    XMStoreFloat4(&p.view, XMQuaternionRotationRollPitchYaw(0.3f, 0.2f, 0));
    for (int i = 0; i < 2; ++i) {
        const float side = i ? 1.f : -1.f;
        p.arm[i].hand = {0.25f + side * 0.2f, 1.1f, 0.8f}, p.arm[i].elbow = {0.25f + side * 0.3f, 0.9f, 0.6f}, p.arm[i].turn = turned(0.4f, side, 0.2f);
        for (int k = 0; k < 15; ++k) p.arm[i].finger[k] = turned(0.1f * k, 0.3f, 0);
    }
    State state;
    const auto frames = [&](int n, bool hold) {  // at 60 a second; the animation gives the same pose each time
        bool some = true;
        for (int i = 0; i < n; ++i) if (l = rest; (some = tick(state, hold, p, 1 / 60.f))) apply(l.data(), b, p, state, 1 / 60.f);
        tree(l.data(), b, now);
        return some;
    };
    const auto place = [&](int bone) { XMFLOAT3 v; XMStoreFloat3(&v, now[bone].at); return v; };
    const auto as_before = [&] {
        for (int i = 0; i < b.count; ++i) {
            XMFLOAT3 at; XMFLOAT4 turn;
            XMStoreFloat3(&at, was[i].at), XMStoreFloat4(&turn, was[i].turn);
            assert(off(now[i].at, at) < 1e-3f && angle(now[i].turn, turn) < 5e-3f);
        }
    };
    apply(l.data(), b, p, state, 0);  // nothing yet
    tree(l.data(), b, now);
    as_before();

    frames(120, true);
    const auto held = [&](float miss = 1e-3f) {
        for (int i = 0; i < 2; ++i) {
            assert(off(now[b.arm[i].hand].at, p.arm[i].hand) < miss && angle(now[b.arm[i].hand].turn, p.arm[i].turn) < 5e-3f);
            for (int k = 0; k < 15; ++k) assert(angle(XMQuaternionConjugate(XMLoadFloat4(&l[b.arm[i].finger[k]].turn)), p.arm[i].finger[k]) < 5e-3f);
        }
    };
    held();
    assert(off(now[b.neck].at, p.neck) < 1e-3f);
    XMFLOAT3 feet[2] = {place(b.leg[0].foot), place(b.leg[1].foot)};
    for (int i = 0; i < 2; ++i) {
        assert(fabsf(feet[i].y - XMVectorGetY(was[b.leg[i].foot].at)) < 1e-3f);  // on the floor
        assert(fabsf(feet[i].x - XMVectorGetX(was[b.leg[i].foot].at) - 0.25f) < 0.2f && fabsf(feet[i].z - XMVectorGetZ(was[b.leg[i].foot].at) - 0.4f) < 0.2f);
        assert(XMVectorGetZ(now[b.leg[i].calf].at) > feet[i].z + 0.1f);  // knees go ahead
    }
    XMFLOAT3 look;
    XMStoreFloat3(&look, XMVector3Rotate(g_XMIdentityR2, XMLoadFloat4(&p.view)));
    assert(off(XMVector3Rotate(g_XMIdentityR2, now[b.head].turn), look) < 1e-2f);

    p.neck.x += 0.1f;  // it sways: the feet stand
    frames(30, true);
    held();
    for (int i = 0; i < 2; ++i) assert(off(now[b.leg[i].foot].at, feet[i]) < 1e-3f);

    // The body's axes go 2.5 m ahead and turn, the thing stays: so do hands, neck, hips and feet in the world. The second time it begins when the hands come on: the body goes
    // to the thing from where it stood
    const Pose stays = p;
    const XMFLOAT3 hips = place(b.root);
    for (const bool begins : {false, true}) {
    XMMATRIX axes_now = XMMatrixIdentity();
    if (begins) state = {}, p = stays, frames(1, true);
    for (int k = 1; k <= 25; ++k) {
        const XMMATRIX next = XMMatrixRotationY(k * 0.02f) * XMMatrixTranslation(0, 0, k * 0.1f), to = XMMatrixInverse(nullptr, next);
        XMStoreFloat4x4(&state.moved, axes_now * to);
        axes_now = next;
        const auto at = [&](XMFLOAT3& v, const XMFLOAT3& from) { XMStoreFloat3(&v, XMVector3Transform(XMLoadFloat3(&from), to)); };
        const auto turn = [&](XMFLOAT4& q, const XMFLOAT4& from) { XMStoreFloat4(&q, XMQuaternionMultiply(XMLoadFloat4(&from), XMQuaternionRotationMatrix(to))); };
        at(p.neck, stays.neck), turn(p.view, stays.view);
        for (int i = 0; i < 2; ++i) at(p.arm[i].hand, stays.arm[i].hand), at(p.arm[i].elbow, stays.arm[i].elbow), turn(p.arm[i].turn, stays.arm[i].turn);
        frames(1, true);
        const auto world = [&](int bone) { XMFLOAT3 v; XMStoreFloat3(&v, XMVector3Transform(now[bone].at, next)); return v; };
        if (begins) {
            XMFLOAT3 neck, had;
            neck = world(b.neck), XMStoreFloat3(&had, was[b.neck].at);
            const float way = off(XMLoadFloat3(&had), stays.neck);
            assert(off(XMLoadFloat3(&had), neck) < way + 0.05f && off(XMLoadFloat3(&stays.neck), neck) < way + 0.05f && (k < 25 || off(XMLoadFloat3(&stays.neck), neck) < 0.02f));
            for (int i = 0; i < 2; ++i) assert(XMVectorGetY(now[b.root].at) > 0.4f && world(b.leg[i].foot).z < 0.8f);
            continue;
        }
        for (int i = 0; i < 2; ++i) assert(off(XMLoadFloat3(&feet[i]), world(b.leg[i].foot)) < 0.35f && off(XMLoadFloat3(&stays.arm[i].hand), world(b.arm[i].hand)) < 1e-2f);
        assert(off(XMLoadFloat3(&hips), world(b.root)) < 0.15f);
    }
    }
    for (const float floor : {1.2f, -1.2f}) {  // its player's eyes are on another floor than the body: it goes there with its feet
        p = stays, state = {}, p.neck.y += floor;
        for (Hold& a : p.arm) a.hand.y += floor, a.elbow.y += floor;
        frames(120, true);
        held();
        const float legs = XMVectorGetY(now[b.root].at) - place(b.leg[0].foot).y;
        assert(off(now[b.neck].at, p.neck) < 0.22f && legs > 0.15f && legs < 1.f);
    }
    p = stays, state = {};
    frames(120, true);

    // A gesture follows, and it does not show the right hand: that one lets go of the thing where it was, the left one is where the gesture has it
    Pose gesture = p;
    gesture.place = false;
    for (Hold& h : gesture.arm) h.hand = {-0.2f, -0.1f, 0.4f}, h.elbow = {-0.3f, -0.3f, 0.2f}, h.neck = true;
    gesture.arm[1].seen = false;
    p = taken(gesture, XMMatrixIdentity(), p);
    frames(1, true);
    XMFLOAT3 left;
    XMStoreFloat3(&left, XMVectorAdd(now[b.neck].at, XMLoadFloat3(&gesture.arm[0].hand)));
    assert(off(now[b.arm[1].hand].at, stays.arm[1].hand) < 0.03f && off(now[b.arm[0].hand].at, left) < 0.02f);
    p = stays, state = {};
    frames(120, true);

    // Its player runs through the door, 1.4 m in a third of a second: the feet keep up and do not pull it down
    float low = 9;
    for (int k = 1; k <= 45; ++k) {
        const float z = 0.07f * (std::min)(k, 20);
        p.neck.z = stays.neck.z + z;
        for (int i = 0; i < 2; ++i) p.arm[i].hand.z = stays.arm[i].hand.z + z, p.arm[i].elbow.z = stays.arm[i].elbow.z + z;
        frames(1, true);
        low = (std::min)(low, XMVectorGetY(now[b.neck].at));
    }
    assert(low > stays.neck.y - 0.08f);
    p = stays, state = {};
    frames(120, true);

    p.neck.y = 1.6f;
    for (Hold& h : p.arm) h.hand.y = 1.75f, h.hand.z = 1.1f;  // too far: the body goes there
    frames(120, true);
    held(0.01f);
    for (int i = 0; i < 2; ++i) assert(XMVectorGetY(now[b.leg[i].foot].at) < feet[i].y + 1e-3f);

    p.view = turned(0, 2.5f, 0);  // turned right round
    for (Hold& h : p.arm) h.hand.y = 1.2f;
    frames(120, true);
    XMFLOAT3 front;
    XMStoreFloat3(&front, XMVector3Rotate(g_XMIdentityR0, now[b.root].turn));
    assert(fabsf(atan2f(front.x, front.z) - 2.1f) < 0.01f);

    assert(!frames(120, false));  // it lets go: all is as the animation has it
    as_before();

    state = {}, p.place = false;  // places count from the body's own neck
    for (int i = 0; i < 2; ++i) p.arm[i].hand = {i ? 0.2f : -0.2f, -0.1f, 0.4f}, p.arm[i].elbow = {i ? 0.3f : -0.3f, -0.3f, 0.2f}, p.arm[i].neck = true;
    frames(60, true);
    for (int i = 0; i < 2; ++i) {
        XMFLOAT3 to;
        XMStoreFloat3(&to, XMVectorAdd(was[b.neck].at, XMLoadFloat3(&p.arm[i].hand)));
        assert(off(now[b.arm[i].hand].at, to) < 1e-3f && off(now[b.leg[i].foot].at, [&] { XMFLOAT3 v; XMStoreFloat3(&v, was[b.leg[i].foot].at); return v; }()) < 1e-3f);
    }
    // Straight out to the side is where a player does not see their hands; close to the head or low they may be. The arm that is not seen lets go, the other one holds on
    assert(!in_view({-0.72f, 0.03f, 0}) && !in_view({0.5f, -0.19f, 0.38f}) && in_view({-0.41f, -0.19f, 0.54f}) && in_view({0.15f, 0.05f, 0.02f}) && in_view({0.5f, -0.6f, 0.1f}));
    p.arm[0].seen = false;
    frames(60, true);
    for (int i = 0; i < 2; ++i) {
        XMFLOAT3 to;
        XMStoreFloat3(&to, i ? XMVectorAdd(was[b.neck].at, XMLoadFloat3(&p.arm[i].hand)) : was[b.arm[0].hand].at);
        assert(off(now[b.arm[i].hand].at, to) < 1e-3f);
    }
    p.arm[0].seen = true;

    p.arm[0].hand = {0, 0, 3};  // out of reach: the arm points there
    frames(60, true);
    const float reach = size(XMVectorSubtract(now[b.arm[0].hand].at, now[b.arm[0].upper].at));
    assert(reach > 0.63f && reach < 0.641f);

    // An arm that gets longer until it is straight: the elbow stays on its side, nothing jumps, and the shoulder goes along
    XMVECTOR before = none;
    for (int k = 0; k <= 60; ++k) {
        p.arm[0].hand = {-0.2f, 0, 0.25f + k * 0.007f}, p.arm[0].elbow = {-2.2f, -0.1f, 0.3f};
        frames(1, true);
        const Arm& a = b.arm[0];
        const XMVECTOR turn = now[a.fore].turn, elbow = XMVectorSubtract(now[a.fore].at, XMVectorScale(XMVectorAdd(now[a.upper].at, now[a.hand].at), 0.5f));
        XMFLOAT4 was_turn;
        XMStoreFloat4(&was_turn, before);
        assert(k < 2 || angle(turn, was_turn) < 0.12f);
        assert(XMVectorGetX(elbow) < -0.02f && size(XMVectorSubtract(now[a.hand].at, now[a.upper].at)) < 0.639f);
        before = turn;
    }
    assert(size(XMVectorSubtract(now[b.arm[0].upper].at, was[b.arm[0].upper].at)) > 0.05f);

    // Crouched with empty hands, the left thigh straight ahead, the right knee on the floor: each hand lies on its thigh, palm down, elbow out
    l = rest;
    set_turn(l[b.leg[0].thigh], axes(g_XMIdentityR2, g_XMIdentityR0), now[b.root].turn);
    l[b.root].at.y = 0.5f;
    state = {}, state.arm[0] = state.arm[1] = 1;
    apply(l.data(), b, metro_coop::limbs::rest(l.data(), b), state, 1 / 60.f);
    tree(l.data(), b, now);
    for (int i = 0; i < 2; ++i) {
        const XMVECTOR hip = now[b.leg[i].thigh].at, top = i ? g_XMIdentityR2 : g_XMIdentityR1, thigh = XMVectorSubtract(now[b.leg[i].calf].at, hip);
        const float along = XMVectorGetX(XMVector3Dot(XMVectorSubtract(now[b.arm[i].hand].at, hip), thigh)) / XMVectorGetX(XMVector3LengthSq(thigh));
        assert(i ? along > 0 && along < 0.6f : fabsf(along - 0.6f) < 0.02f);  // the arm is too short for the thigh that points down
        assert(size(XMVectorSubtract(now[b.arm[i].hand].at, XMVectorAdd(XMVectorLerp(hip, now[b.leg[i].calf].at, along), XMVectorScale(top, 0.1f)))) < 0.02f);
        assert(size(XMVectorAdd(XMVector3Rotate(g_XMIdentityR2, now[b.arm[i].hand].turn), top)) < 0.02f);
        assert((i ? 1 : -1) * XMVectorGetX(XMVectorSubtract(now[b.arm[i].fore].at, now[b.arm[i].hand].at)) > 0);
    }

    // A jump: from one frame to the next the motion has the body 25 cm higher and a hand 90 cm away. What is shown goes there in 0.15 s, without a step. A quick gun change is shown as it is
    {
        Glide g;
        XMVECTOR head = g_XMZero, hand = g_XMZero;
        for (int k = 0; k < 40; ++k) {
            l = rest;
            if (k >= 20) l[b.root].at.y += 0.25f, set_turn(l[b.arm[1].upper], axes(g_XMIdentityR2, g_XMIdentityR1), was[b.parent[b.arm[1].upper]].turn);
            const std::vector<Local> raw = l;
            glide(l.data(), b, g, 1 / 60.f);
            tree(l.data(), b, now);
            const XMVECTOR to = XMVectorSubtract(now[b.arm[1].hand].at, now[b.head].at);
            assert(!k || (size(XMVectorSubtract(now[b.head].at, head)) < 0.05f && size(XMVectorSubtract(to, hand)) < 0.2f));
            assert(k >= 20 && k < 30 ? k > 21 || XMVectorGetY(now[b.head].at) < XMVectorGetY(was[b.head].at) + 0.05f : !memcmp(l.data(), raw.data(), sizeof(Local) * b.count));
            head = now[b.head].at, hand = to;
        }
        g = {};
        for (int k = 0; k < 20; ++k) {  // up to 18 cm a frame
            l = rest;
            const float s = 0.5f - 0.5f * cosf(k * XM_PI / 10);
            set_turn(l[b.arm[1].upper], XMQuaternionSlerp(was[b.arm[1].upper].turn, axes(g_XMIdentityR2, g_XMIdentityR1), s), was[b.parent[b.arm[1].upper]].turn);
            const std::vector<Local> raw = l;
            glide(l.data(), b, g, 1 / 60.f);
            assert(!k || !memcmp(l.data(), raw.data(), sizeof(Local) * b.count));
        }
    }

    // The head goes to where its player looks, also from the chest, half of it in the neck; nothing else moves
    for (const float has : {0.f, 1.f}) for (const float look : {-0.5f, 0.f, 0.6f, 1.5f}) {
        l = rest;
        set_turn(l[b.head], XMQuaternionMultiply(was[b.head].turn, XMQuaternionRotationNormal(g_XMIdentityR0, has)), was[b.neck].turn);
        const std::vector<Local> had = l;
        State s;
        s.nod = 1, s.down = (std::min)(look, 0.9f);
        assert(fabsf(nod(l.data(), b, s, look, 1 / 60.f) - has) < 1e-3f);
        tree(l.data(), b, now);
        assert(fabsf(head_down(now[b.head].turn) - s.down) < 1e-3f && fabsf(head_down(now[b.neck].turn) - (s.down - has) / 2) < 1e-3f);
        for (int i = 0; i < b.count; ++i) if (i != b.neck && i != b.head) assert(!memcmp(&l[i], &had[i], sizeof(Local)));
    }

    // On a ladder 0.5 m ahead and a little to the right, up by 1 cm a frame: a limb that holds a rung stays there, one of the two hands and one of the two feet always does
    XMFLOAT3 last[4] = {};
    const Ladder at{{0.2f, 0, 0.5f}, 0.4f, 0};
    for (int k = 0; k < 200; ++k) {
        l = rest;
        Ladder on = at;
        on.height = k * 0.01f;
        climb(l.data(), b, on, 1);
        tree(l.data(), b, now);
        const int limb[4] = {b.arm[0].hand, b.arm[1].hand, b.leg[0].foot, b.leg[1].foot};
        int still = 0;
        for (int i = 0; i < 4; ++i) {
            XMFLOAT3 v = place(limb[i]);
            v.y += on.height;
            const float move = off(XMLoadFloat3(&v), last[i]);
            assert(!k || move < 0.06f);  // no jumps
            still |= k && move < 1e-3f ? 1 << i : 0;
            last[i] = v;
        }
        assert(!k || k % 45 == 0 || k % 45 == 1 || ((still & 3) && (still & 12)));
        const float reach = size(XMVectorSubtract(now[b.arm[0].hand].at, now[b.arm[0].upper].at)), leg = size(XMVectorSubtract(now[b.leg[0].foot].at, now[b.leg[0].thigh].at));
        assert(reach < 0.639f && leg < 0.97f && leg > 0.3f);  // nothing is out of reach
        XMFLOAT3 to;
        XMStoreFloat3(&to, XMVector3Rotate(g_XMIdentityR2, XMQuaternionRotationNormal(g_XMIdentityR1, at.ahead)));
        for (int i : {0, 1}) assert(off(XMVector3Rotate(g_XMIdentityR0, now[b.root].turn), to) < 1e-3f && XMVectorGetZ(now[b.leg[i].calf].at) > XMVectorGetZ(now[b.leg[i].thigh].at));
    }
    l = rest;
    climb(l.data(), b, at, 0);  // it begins where the animation has the body
    tree(l.data(), b, now);
    for (int i = 0; i < b.count; ++i) assert(size(XMVectorSubtract(now[i].at, was[i].at)) < 1e-3f);
    puts("ok");
}
