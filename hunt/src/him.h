// The player and him: where they are, what can be seen, his figure, and how he gets about.
#pragma once
#include <atomic>
#include <deque>
#include <initializer_list>
#include <map>

#include "game.h"
#include "poses.h"

namespace {

HMODULE g_module;
std::atomic<int> g_press;  // the key: 1, with Shift 2; the menu: 3, to be him and to be themselves again

// His three figures: a ped's bones can be scaled in the game, but not that far
constexpr struct {
    uint64_t model;  // el_silbon, el_silbon_giant, el_silbon_mini
    float size;      // times himself
    const char* name;
    const wchar_t* mark;
} kBodies[] = {{0xFB75855BEE950259ull, 1, "he", L""}, {0x1A7C36678799BFF7ull, 10, "the giant", L"giant"}, {0xDF94628884225AD3ull, .27f, "the mini", L"mini"}};
constexpr uint64_t kStandIn = 0xE020EF3A1A48776Full;  // a_m_x_aa_vagrant_mixed_mixed_low_00: when his own figure is not in the game
constexpr uint32_t kUpDict = 0xFC0BAAB5, kUpClip = 0x44E21C90;  // ambient@scenarios@shared@on_ground@getup@fromass@male_a@base, base
constexpr uint32_t kMove = 0xE61DC582;                          // move: the clip of each gait
constexpr struct {
    uint32_t dict;  // gameplay@sports@am_football@proto@loco@male@normal@am_football@walk, run, sprint
    float speed;    // m/s, as the game walks anyone
    float from;     // the pace at which he falls into it
} kGaits[] = {{0, 1, 0}, {0x3EA38A58, 1.55f, .05f}, {0x2A1EE2AA, 3.7f, 2.5f}, {0xA3AFFAB4, 6.5f, 5.1f}};

constexpr float kSwamp[][3] = {{-3990.f, -3000.f, 5.f}, {-5282.f, -2947.3f, 3.5f}, {-4840.1f, -3401.9f, 2.9f}};  // dry ground in Grassrivers

// What poses.h turns, and his legs, which bend() works out: SKEL_*, left and right
constexpr int kBones[kJoints] = {14411, 14412, 14413, 14284, 21030, 37873, 46065, 53675, 54187, 34606, 22798};
constexpr int kLegs[][2] = {{65478, 6884}, {55120, 43312}, {45454, 33646}};  // thigh, calf, foot
constexpr float kQuick = 13;  // how fast he gets from one pose into the next

void tell(const char* text) {
    if (!hudHint("El Silbón", text, 9)) showNotification(text);
}

// ---- The player ----

constexpr uint64_t kJason = 0x6B13B6B43F959856ull, kLucia = 0xFBF1DAE41545B75Dull;  // player_story000_00 and _01

bool there(Entity e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 where(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
uint64_t modelOf(Entity e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }  // GET_ENTITY_MODEL, all 64 bits of it
void place(Entity e, Vector3 at) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, 0.f); }
void push(Entity e, Vector3 speed) { ENTITY::SET_ENTITY_VELOCITY(e, speed); }

struct {
    Ped ped;
    Entity car;          // the one they sit in, none on foot
    Vector3 at, eyes;    // the middle of the body, 1 m over the feet
    Vector3 cam, way;    // the camera, and how they move, m/s
    float yaw, pitch, speed;  // where the camera looks
    float high;          // metres over the ground
    double entered;      // when they got into the car
    bool heli, bike, big;     // what they sit in
    bool indoors, adrift;     // adrift: in the air or on the water, where he cannot stand
} me;

std::deque<Vector3> g_trail;  // the way they went, on the ground, for him to follow
bool waterAt(float x, float y, float* level);
void track() {
    Vector3 ground = up(where(me.car.valid() ? me.car : me.ped), -me.high);
    float water;
    if (waterAt(ground.x, ground.y, &water)) ground.z = std::max(ground.z, water - 1.3f);  // he wades
    if (!g_trail.empty() && flat(g_trail.back(), ground) < 5) return;
    g_trail.push_back(ground);
    if (g_trail.size() > 6000) g_trail.pop_front();
}

void seePlayer() {
    static double ask, last;
    const double now = seconds();
    const float dt = static_cast<float>(now - last);  // not g_dt: a model that loads holds the script up, not the player
    last = now;
    me.ped = PLAYER::PLAYER_PED_ID();
    const Entity sat = me.car;
    me.car = PED::IS_PED_IN_ANY_VEHICLE(me.ped, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(me.ped, FALSE) : Entity{};
    const Vector3 was = me.at;
    me.at = where(me.ped);
    me.eyes = up(me.at, .65f);
    me.cam = CAM::GET_GAMEPLAY_CAM_COORD();
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    me.yaw = look.z, me.pitch = look.x;
    if (dt > 0) {
        const bool jumped = dist(was, me.at) > 30 + 100 * dt;
        const float part = std::min(1.f, dt * 6), x = jumped ? 0 : (me.at.x - was.x) / dt, y = jumped ? 0 : (me.at.y - was.y) / dt;
        me.way = vec(mix(me.way.x, x, part), mix(me.way.y, y, part), 0);
        me.speed = std::hypot(me.way.x, me.way.y);
    }
    if (me.car.valid() && me.car != sat) {
        const uint64_t model = modelOf(me.car);
        me.entered = g_now, ask = 0;
        me.heli = VEHICLE::IS_THIS_MODEL_A_HELI(model) != FALSE;
        me.bike = _UNNAMED::IS_THIS_MODEL_A_BIKE(model) || _UNNAMED::IS_THIS_MODEL_A_BICYCLE(model) || VEHICLE::IS_THIS_MODEL_A_QUADBIKE(model);
        me.big = !me.heli && VEHICLE::VI_IS_BIG_VEHICLE(me.car);
    } else if (!me.car.valid()) me.heli = me.bike = me.big = false;
    if (g_now < ask) return;
    ask = g_now + .3;
    const Entity body = me.car.valid() ? me.car : me.ped;
    me.indoors = INTERIOR::GET_INTERIOR_FROM_ENTITY(me.ped) != 0;
    me.high = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(body, FALSE);
    me.adrift = me.high > 12 || (me.car.valid() ? ENTITY::IS_ENTITY_IN_WATER(me.car) : PED::IS_PED_SWIMMING(me.ped));
    track();
}

// ---- Him ----

int (*g_figure)();      // ElSilbon.dll: 1 when his figure is in the game
void (*g_went)(int);    // ElSilbon.dll: 0 before he is put into the world, 1 when that went well

struct {
    Ped ped;
    bool own, told;      // a figure of his own, and it is known that it went well
    int kind, model;     // which of kBodies was asked for, and which he is
    float body = 1;      // how large that one is
    bool shown;          // he is in the world at AT; else he is hidden
    bool away;           // hidden, and still about: he is on his way where nobody looks
    bool seen, faced;    // on the screen with nothing in between; in the middle of it, and near enough to stare
    Vector3 at;          // his feet
    float yaw;
    float root, dist, side = 1, tilt;  // his middle over his feet; metres from the player; his head: which way, how far
    float size = 1;      // times himself: the mini, the giant, and he folded up on a car seat
    Pose bent = pose::Stand, rush;    // his bones as they are turned now, and how fast they turn
    bool bowed, shaped;  // there is something of that; his bones are scaled or moved
    float firm_;         // 1 when a pose has his legs, 0 when the game has them
    float sunk, tips, down;      // metres he hangs lower than his bones would have it; degrees his pelvis leans; metres of SUNK his bones cannot do
    float lean, shiver;  // degrees: to his side, and how much his arms shake
    bool bare, light;    // without his hat; without his sack
    Entity seat;         // what he sits in
    bool clip;           // one of the game's movements runs on him, and not a gait
    bool low;            // on all fours
    bool behind;         // far off, on their trail
    float paws;          // how far his hands and feet are in their stride, 0 to 1
    double made;
    float sight;         // seconds in sight, for the log

    int gait;            // 0 stands, 1 to 3: kGaits
    bool ghost;          // the script moves him, not the game
    float pace, rate;    // m/s; how fast the clip of the ghost runs
    double given, ghostUntil;
    Vector3 was, firm;   // a frame ago; where he last had ground under his feet
    float walked, asked, time, fall;  // metres he made, and should have made, in TIME seconds; seconds he has been falling
    bool inside;         // the ghost is in a wall
    float astray;        // metres he has walked that brought him no nearer
    float best;          // the nearest the ghost has come, and when
    double bestAt;
    float full = 1;      // how large his sack is
} him;
bool g_be;               // the player is him: play.h
Ped g_own;               // and this is their own character meanwhile
const Pose* g_pose;      // what his bones go to, null for the game's own movement
Pose g_live;             // a pose that moves
float g_quick = kQuick;  // how fast they go there; 0: at once, for a movement that is worked out for every frame
int g_mark;              // he on the map
double g_rage, g_burns;  // he runs as he never did, and he is on fire, until
float g_trim[4] = {1, 1, 1, 1};  // what the game's gaits are out by here
int g_fails;             // how often in a row the game did not move him
const char* g_act;       // the trick that runs

float ease(float t) { return t = std::clamp(t, 0.f, 1.f), t * t * (3 - 2 * t); }

// He stands: nothing moves him, and nothing can push him.
void halt() {
    if (him.shown && him.gait && !him.ghost) him.at = up(where(him.ped), -him.root);  // the game has walked him on while a model loaded
    TASK::CLEAR_PED_TASKS(him.ped, TRUE, FALSE);
    TASK::TASK_STAND_STILL(him.ped, -1);
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, FALSE, FALSE, FALSE);
    him.gait = 0, him.ghost = him.low = him.clip = him.behind = false, him.pace = 0, him.given = g_now;
}
void dismount() {  // out of whatever he sits in
    him.seat = {};
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(him.ped, FALSE, FALSE);
    halt();
}

// Two bones carry him: his legs hang on the pelvis, and the rest of him on the root of his spine. ViceHook scales and moves both (it
// refuses the one above them), by 1 m at most: how he is folded, how deep he sinks, and how he leans about his hip joints.
constexpr int kHipBone = 56200, kBackBone = 11569;  // SKEL_Pelvis, SKEL_Spine_Root
float rootOf(float size) {  // his middle over his soles
    const float s = size / him.body;
    return s * (1.015f * him.body + .056f) - .056f;
}
bool shape() {
    const float s = him.size / him.body, b = him.body, c = std::cos(him.tips * kPi / 180), n = std::sin(him.tips * kPi / 180), low = std::min(him.sunk, .9f);
    if (him.sunk > low || him.down > 0) him.down = him.sunk - low, place(him.ped, up(him.at, him.root - him.down));  // the giant
    if (std::fabs(s - 1) < .001f && him.sunk < .002f && him.tips == 0) {
        if (him.shaped)
            for (int bone : {kHipBone, kBackBone}) pedBoneTransformClear(him.ped, bone);
        return him.shaped = false, true;
    }
    him.shaped = true;
    const auto set = [&](int bone, float f, float u, float over) {  // F, U: from his hip joints to the bone, forward and up
        if (!him.own) f = u = over = 0;
        return pedBoneTransformSet(him.ped, bone, 0, std::clamp(s * (f * c + u * n - f), -1.f, 1.f), std::clamp((s - 1) * over + s * (u * c - f * n - u) - low, -1.f, 1.f), s, s, s) != FALSE;
    };
    return set(kHipBone, -.0121f - .0079f * b, .0561f - .4709f * b, 0) && set(kBackBone, -.02f * b, .094f * b, .5649f * b - .0561f);
}
void grow(float size) {
    him.size = him.body * std::clamp(size / him.body, .1f, 2.9f), him.root = rootOf(him.size);
    if (shape()) return;
    say("his size cannot be changed here");
    him.size = him.body, shape();
}

// What he wears. The other hats sit in his head at a quarter of their size.
constexpr int kHatBone = 60761, kSackBone = 52158, kSantaBone = 63320, kPumpkinBone = 20289;  // PH_Hat, PH_BackpackPlayer, PH_ScubaMask, PH_Headphone
enum Costume { kPlain, kSanta, kPumpkin };
Costume costume() {
    if (g_set.costume) return static_cast<Costume>(g_set.costume - 1);
    if (!g_set.on[kHoliday]) return kPlain;
    SYSTEMTIME t;
    GetLocalTime(&t);
    return t.wMonth == 12 && t.wDay >= 20 && t.wDay <= 26 ? kSanta : (t.wMonth == 10 && t.wDay >= 25) || (t.wMonth == 11 && t.wDay == 1) ? kPumpkin : kPlain;
}
void dress() {
    if (!him.own || !him.ped.valid()) return;
    const Costume c = costume();
    const auto size = [](int bone, float s) { s == 1 ? pedBoneTransformClear(him.ped, bone) : void(pedBoneTransformSet(him.ped, bone, 0, 0, 0, s, s, s)); };
    size(kHatBone, him.bare || c != kPlain ? .1f : 1);
    size(kSackBone, him.light ? .1f : him.full);
    size(kSantaBone, c == kSanta && !him.bare ? 4.f : 1);
    size(kPumpkinBone, c == kPumpkin ? 4.f : 1);
}

void unbend() {
    g_pose = nullptr, g_quick = kQuick, him.bent = pose::Stand, him.rush = {}, him.tilt = him.sunk = him.tips = him.lean = him.shiver = 0, him.bowed = false;
    pedBoneRotationClear(him.ped, 0);
    shape();
}

void turnTo(float to, float speed) {
    if (him.size > 2) speed = std::min(speed, .38f);  // the giant turns slowly, whatever he does
    him.yaw += std::clamp(std::remainder(to - him.yaw, 2 * kPi), -speed * g_dt, speed * g_dt);
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw);
}

// X, Y, Z degrees about a bone's axes as the model file has them, which is what poses.h is in. The game's are others: its y is
// the file's -z, and its z the file's y. An elbow and a knee bend about that one.
void gameTurn(float x, float y, float z, float* out) {
    constexpr float k = kPi / 180;
    const float a = x * k, b = y * k, c = z * k;
    out[0] = (a + std::atan2(std::sin(b) * std::sin(c), std::cos(c))) / k, out[1] = std::asin(std::clamp(-std::cos(b) * std::sin(c), -1.f, 1.f)) / k, out[2] = std::atan2(std::sin(b), std::cos(b) * std::cos(c)) / k;
}
void turnBone(int bone, float x, float y, float z) {
    float v[3];
    gameTurn(x, y, z, v), pedBoneRotationSet(him.ped, bone, v[0], v[1], v[2]);
}

// How a thigh, a calf and a foot turn while he sinks by SINK, for the foot to be FOOT (forward, up) from where it stands. For one of
// size 1. The script that made poses.h has the same sum.
void leg(float sink, const float* foot, float* turns) {
    constexpr float kHip = 1.3654f, kAhead = -.1131f, kThigh = .694f, kCalf = .6778f, k = 180 / kPi;  // the hip over the ankle, the ankle before the hip
    const float f = kAhead + foot[0], h = kHip - sink - foot[1], d = std::clamp(std::hypot(h, f), .3f, (kThigh + kCalf) * .9995f);
    const float thigh = (std::atan2(f, h) + std::acos((kThigh * kThigh + d * d - kCalf * kCalf) / (2 * kThigh * d))) * k + 1.91f;
    const float knee = std::acos(std::max(-1.f, (d * d - kThigh * kThigh - kCalf * kCalf) / (2 * kThigh * kCalf))) * k - 5.72f;
    turns[0] = thigh, turns[1] = -knee, turns[2] = knee - thigh - 60 * foot[1];
}

// Every frame: his bones nearer to where they should be, like a heavy thing on a spring that does not swing: he starts slowly, and
// comes to rest. His feet stay where they stand, however deep he bends.
void bend() {
    static_assert(offsetof(Pose, sink) == 33 * sizeof(float) && kFloats == 45);
    const float *const goal = &(g_pose ? *g_pose : pose::Stand).v[0][0], w = g_quick, part = std::exp(-w * g_dt);
    float *const is = &him.bent.v[0][0], *const rush = &him.rush.v[0][0], most = std::fabs(him.lean) + him.tilt;
    for (int i = 0; i < kFloats; i++) {
        const float off = is[i] - goal[i], c = (rush[i] + w * off) * g_dt;
        is[i] = w ? goal[i] + (off + c) * part : goal[i], rush[i] = w ? (rush[i] - w * c) * part : 0;
        if (i < 39) most = std::max(most, (i == 33 || i > 34 ? 90 : 1) * std::max(std::fabs(is[i]), std::fabs(goal[i])));  // metres, and degrees
    }
    if (most < .3f) return him.bowed ? unbend() : void();
    him.bowed = true;
    const bool stands = !him.gait && !him.clip && !him.seat.valid();  // else the game moves his legs
    him.firm_ = std::clamp(him.firm_ + (stands ? 6 : -6) * g_dt, 0.f, 1.f);
    for (int i = 0; i < kJoints; i++) {
        const float* v = him.bent.v[i];
        const bool arm = i > kHead;
        const float shake = i > kHead && i < 9 ? him.shiver * std::sin(static_cast<float>(g_now) * 31 + i * 2.f) : 0;
        if (arm || !him.clip) turnBone(kBones[i], v[0], v[1] + shake, v[2] + (i < 3 ? him.lean / 3 : i == kHead ? him.side * him.tilt : 0));
        else turnBone(kBones[i], 0, 0, i == kHead ? him.side * him.tilt : 0);
    }
    const float hinge = him.clip ? 0 : him.bent.hinge;
    him.tips = him.size < 2 && std::fabs(hinge * him.firm_) > .1f ? hinge * him.firm_ : 0;  // for the giant that would be more than a metre
    turnBone(kBackBone, 0, hinge, 0), turnBone(kHipBone, 0, -him.tips, 0);
    for (int side = 0; side < 2; side++) {
        float turns[3] = {};
        leg(him.bent.sink, him.bent.foot[side], turns);
        for (int k = 0; k < 3; k++) turnBone(kLegs[k][side], 0, turns[k] * him.firm_ + (k ? 0 : him.tips), 0);
    }
    him.sunk = him.bent.sink * him.firm_ * him.size * (him.own ? 1 : .66f);
    shape();
}

// To and fro between two poses, T from 0 to 1
void between(const Pose& a, const Pose& b, float t) {
    for (int i = 0; i < kFloats; i++) (&g_live.v[0][0])[i] = mix((&a.v[0][0])[i], (&b.v[0][0])[i], t);
    g_pose = &g_live;
}
float swing(float speed) { return .5f + .5f * std::sin(static_cast<float>(g_now) * speed); }

// The middle of his hand: 0 the left one, 1 the right one. And between both, where he holds something large
Vector3 palm(int side, const Pose& p = him.bent) {
    const float *const h = p.hand[side], s = him.size, out = side ? -h[0] : h[0];
    const Vector3 f = ahead(him.yaw), l = ahead(him.yaw + kPi / 2);
    return vec(him.at.x + (l.x * out + f.x * h[1]) * s, him.at.y + (l.y * out + f.y * h[1]) * s, him.at.z + h[2] * s);
}
Vector3 palms(float over = 0) {
    const Vector3 a = palm(0), b = palm(1);
    return vec((a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2 + over);
}

void umbrella(bool open);  // shows.h

void hide() {
    if (him.ped.valid()) {
        ENTITY::SET_ENTITY_VISIBLE(him.ped, FALSE);
        if (him.seat.valid()) dismount();
        else if (him.gait || him.low || him.clip || him.behind) halt();
        unbend();
        umbrella(false);
        if (g_burns) g_burns = 0, FIRE::STOP_ENTITY_FIRE(him.ped, FALSE, FALSE), fade(kLoop, 0, .5f);
    }
    him.shown = him.seen = him.faced = him.away = false;
}

// The first time the giant or the mini comes into the world, a mark on the disk says so, and goes once that went well. Should the
// game not live through it, that one is left out from then on. ElSilbon.dll does the same for himself.
std::wstring markOf(int i) {
    const std::string version = EL_VERSION;
    return g_home + L"ready\\" + kBodies[i].mark + L"_" + std::wstring(version.begin(), version.end()) + L".txt";
}
bool coming(int i) {
    if (!i) return g_went(0), true;
    const std::wstring path = markOf(i);
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return say("the game went down with %s once: delete ElSilbon\\ready\\%ls* to try again", kBodies[i].name, kBodies[i].mark), false;
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return true;
}
void came(int i) { i ? void(DeleteFileW(markOf(i).c_str())) : g_went(1); }

void remove() {
    if (g_mark) mapMarkerRemove(g_mark), g_mark = 0;
    if (there(him.ped)) {
        hide();
        alignas(16) Ped gone = him.ped;
        if (gone == PLAYER::PLAYER_PED_ID()) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&gone));  // never the player's own body
        else ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&gone));
    }
    if (him.own && !him.told) came(him.model);
    him = {};
    g_burns = 0, g_life = -1;
}

void brace() {  // what every body of his needs
    ENTITY::SET_ENTITY_INVINCIBLE(him.ped, TRUE);
    ENTITY::SET_ENTITY_LOD_DIST(him.ped, 9000);
    PED::SET_PED_CAN_RAGDOLL(him.ped, FALSE);
    AUDIO::STOP_PED_SPEAKING(him.ped, TRUE);
}

// He exists from here on, hidden: himself, the giant or the mini, by SIZE. The script waits while his model loads.
bool make(float size = 1) {
    static bool bad[3];
    const int kind = size > 2 ? 1 : size < .5f ? 2 : 0;
    if (there(him.ped) && him.kind == kind) return grow(size), true;
    remove();
    const Vector3 back = ahead(me.yaw + kPi), at = vec(me.at.x + back.x * 40, me.at.y + back.y * 40, me.at.z);
    Ped made{};
    for (const int i : {kind, 0}) {
        if (made.valid() || bad[i] || !g_figure || g_figure() != 1) continue;
        if (!coming(i)) bad[i] = true;
        else if (spawnPed(kBodies[i].model, at, 0, &made)) him.own = true, him.model = i, him.body = kBodies[i].size;
        else made = {}, bad[i] = true, came(i), say("the game would not make the figure of %s", kBodies[i].name);
    }
    if (!made.valid() && !spawnPed(kStandIn, at, 0, &made)) return say("the game would not make the stand-in either"), him = {}, false;
    him.ped = made, him.kind = kind;
    him.made = g_now, him.side = rnd(0, 1) < .5f ? 1.f : -1.f;
    halt(), hide(), grow(size), dress();
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(him.ped, TRUE, TRUE);
    brace();
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(him.ped, TRUE);
    PED::SET_PED_KEEP_TASK(him.ped, TRUE);
    if (him.body != 1) PED::SET_PED_LEG_IK_MODE(him.ped, 0);  // that is made for legs of a man's length
    say("%s is in the world, hidden, %.1f times himself", him.own ? kBodies[him.model].name : "his stand-in", him.size);
    seePlayer();
    return true;
}

// He stands on GROUND from now on, for all to see.
void put(Vector3 ground) {
    static bool measured;
    halt(), unbend();
    ENTITY::SET_ENTITY_COORDS(him.ped, up(ground, g_set.height), FALSE, FALSE, FALSE, FALSE, -1.f);
    him.root = rootOf(him.size);
    if (him.size == 1) {
        const float root = where(him.ped).z - ground.z;
        him.root = root > .4f && root < 2 ? root : 1;
        if (!measured) measured = true, say("his middle is %.2f m over the ground", root);
    } else place(him.ped, up(ground, him.root + g_set.height));
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw = heading(ground, me.at));
    ENTITY::SET_ENTITY_VISIBLE(him.ped, TRUE);
    him.at = him.was = him.firm = ground, him.shown = true, him.away = false, him.dist = him.best = flat(ground, me.at), him.bestAt = g_now;
    him.sight = him.walked = him.asked = him.time = him.fall = him.astray = 0, him.ghostUntil = 0, him.inside = false;
}
void stand(Vector3 feet) { him.at = him.was = feet, place(him.ped, up(feet, him.root)); }

bool floorAt(float x, float y, float like, Vector3* ground, float above = 2, float below = 5);
void settle() {  // out of the middle of a leap: on to the ground under him
    Vector3 ground;
    if (floorAt(him.at.x, him.at.y, him.at.z, &ground, 1, 30)) stand(ground);
}

// One clip on PED, as the game's own scripts play one: the native reads a block of settings.
void playClip(Ped ped, uint32_t dict, uint32_t clip, bool loop, float rate = 1) {
    alignas(16) uint8_t block[0x100] = {};
    auto set = [&](int at, auto v) { memcpy(block + 8 + at, &v, sizeof(v)); };
    set(0, dict), set(4, clip), set(12, rate), set(16, 1.f), set(24, .125f), set(28, .125f), set(32, -1);
    set(48, uint64_t{loop}), set(56, uint64_t{1}), set(64, uint64_t{0x8000}), set(72, -1.f);
    TASK::CLEAR_PED_TASKS(ped, TRUE, FALSE);
    TASK::PLAY_ENTITY_SCRIPTED_ANIM(ped, reinterpret_cast<Any>(block));
}
bool clipReady(uint32_t dict) {
    STREAMING::REQUEST_ANIM_DICT(static_cast<int>(dict));
    return STREAMING::HAS_ANIM_DICT_LOADED(static_cast<int>(dict)) != FALSE;
}

// One of the game's own movements runs on him. FALSE while it is still on its way.
bool dance(uint32_t dict, uint32_t clip, bool loop = true) {
    if (!clipReady(dict)) return false;
    return playClip(him.ped, dict, clip, loop), him.gait = 0, him.clip = true;
}

// ---- A frame ----

void fly();       // tricks.h: what is in the air
void tidy(bool);  // tricks.h: what has to go
void menu();      // menu.h
void live();      // play.h: the player is him
void guard();     // play.h: and what the game must not do then
void panel();     // play.h: and what they can do then
void blood();     // tear.h
void measure();   // metrics.h
void share();     // metrics.h

// He on the map, wherever he is and however far, and how far that is
void mark() {
    static double again;
    const bool about = !g_be && there(him.ped) && (him.shown || him.away);
    g_away = about ? flat(where(him.ped), where(me.ped)) : -1;
    if (about == (g_mark != 0)) return;
    if (!about) return mapMarkerRemove(g_mark), void(g_mark = 0);
    if (g_now < again) return;
    again = g_now + 3;
    if (!(g_mark = mapMarkerAddForEntity(him.ped, VH_MARKER_OBJECTIVE))) return say("the game would not mark him on the map");
    mapMarkerColour(g_mark, VH_MARKER_COLOUR_RED), mapMarkerScale(g_mark, 1.5f);
}

// A model that loads holds the script up, and then nobody paints: this second one goes on meanwhile.
void keepPainting() {
    for (;; WAIT(0)) {
        measure();
        if (!g_painted || seconds() < g_painted + .004) continue;
        mark(), runPicture(), blood(), panel();
        if (g_be) guard();
    }
}

void frame() {
    WAIT(0);
    static double last = seconds();
    const double now = seconds();
    g_dt = static_cast<float>(std::min(.1, now - last));
    g_now += g_dt, last = now;
    mark();
    runSounds();
    runPicture();
    blood();
    panel();
    menu();
    fly();
    tidy(false);
    share();
    if (g_be) live();
    if (him.shown) bend();
    if (him.own && !him.told && g_now > him.made + 5) him.told = true, came(him.model);
    if (him.shown && g_set.light > 0) {  // a little cold light on his face and chest, or he is black on black, and more of it the farther he is; red in his rage
        const Vector3 to = ahead(heading(him.at, g_be ? me.cam : me.at));
        const bool fire = g_now < g_burns, red = fire || g_now < g_rage;
        const float s = std::max(.4f, him.size), more = std::clamp(1 + (g_away - 60) / 90, 1.f, 4.f) * std::max(1.f, s / 3);
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(him.at.x + to.x * 1.5f * s, him.at.y + to.y * 1.5f * s, him.at.z + 1.4f * him.size), red ? 225 : 150, fire ? 120 : red ? 70 : 175, red ? 45 : 215, 4.5f * s,
                                        g_set.light * more * (fire ? rnd(1.6f, 3.f) : 1));
    }
}

// What keeps him from hunting them: a cutscene, a menu, death
uint32_t g_usual;  // what the game says all the time while the player is him
uint32_t busy() {
    static uint32_t stuck = VH_STATE_SWITCHING | VH_STATE_CUTSCENE | VH_STATE_SHOP_MENU;  // ViceHook itself has not proven these
    const uint32_t state = g_state(nullptr) & ~VH_STATE_PHONE & ~g_usual;
    stuck &= state;
    return g_now > 120 ? state & ~stuck : state;  // one that has been on in every frame of two minutes says nothing
}

bool g_summoned, g_hurry;  // by the key or the menu: at any hour, and at a run

bool mission() {
    static double ask;
    static bool runs;
    if (g_now < ask) return runs;
    ask = g_now + .5;
    VhFlow f{};
    return runs = getFlowState(&f) && f.running && !f.ticking;
}

// One more frame of a trick that runs on its own. FALSE: it has to end here.
void soft();  // sack.h
bool g_soft;          // they are high up without a way down: this once the fall does not hurt
float g_softFrom;
double g_softUntil;

bool step() {
    frame();
    seePlayer();
    soft();
    return there(him.ped) && !busy() && g_press < 2 && (g_be ? me.ped == him.ped : g_summoned || !mission());
}

// While one lives a trick runs: the log says so, and the trial world knows that he may do more than walk.
std::map<std::string, int> g_acts;  // how often each
struct Act {
    const char *name, *outer;
    explicit Act(const char* n) : name(n), outer(g_act) { say("trick: %s", n), g_acts[n]++, g_act = n, g_pose = nullptr, g_quick = kQuick; }
    ~Act() {
        say("trick over: %s", name);
        g_act = outer, g_pose = nullptr, g_quick = kQuick, him.shiver = him.lean = 0;
    }
};

// A movement out of poses. AT: the second in which he is there; WAY: kEven starts and ends slowly, kFaster ends fast, as a throw
// does, and kSlower swings out. EACH is asked in every frame, with the seconds gone, and says FALSE when it has to end here. SLOW
// stretches it all. FALSE when it did not come to its end.
enum Way { kEven, kFaster, kSlower };
struct Key {
    float at;
    const Pose* pose;
    Way way = kEven;
};
template <class F>
bool perform(std::initializer_list<Key> keys, float slow, F each) {
    const Pose first = him.bent;
    const Pose* from = &first;
    const double begun = g_now;
    float since = 0;
    for (const Key& k : keys) {
        for (float t; (t = static_cast<float>(g_now - begun) / slow) < k.at;) {
            const float p = std::clamp((t - since) / (k.at - since), 0.f, 1.f);
            between(*from, *k.pose, k.way == kFaster ? p * p : k.way == kSlower ? p * (2 - p) : ease(p));
            g_quick = 0;
            if (!each(t) || !step()) return g_quick = kQuick, false;
        }
        from = k.pose, since = k.at;
    }
    return g_pose = from, g_quick = kQuick, true;
}
bool perform(std::initializer_list<Key> keys, float slow = 1) {
    return perform(keys, slow, [](float) { return true; });
}
// What a throw ends in
void swingOut() { perform({{.3f, &pose::Follow, kSlower}, {.8f, &pose::Stand}}); }

// The light goes out for a tenth of a second, and CHANGE happens in the dark.
template <class F>
void blink(F change) {
    const float was = g_black;
    g_black = 1;
    frame(), frame();
    change();
    for (const double end = g_now + .09; g_now < end;) frame();
    g_black = was;
}

bool glimpsed();
void vanish() {
    if (!him.shown || (flat(him.at, me.at) > 3 && !glimpsed())) return hide();
    blink(hide);
    play(kVoice, "gone", .9f);
}

void breakOff() { busy() ? hide() : vanish(); }  // a trick has to end: a cutscene does not wait for him to go

// ---- What can be seen, and where he can stand ----

// Nothing solid between A and B but him, the player and their car; SLACK: how close to B a hit may be
bool clear(Vector3 a, Vector3 b, float slack = 0) {
    VhRayHit hit{};
    const int got = g_ray(&a, &b, VH_RAY_ALL, me.car.valid() ? me.car : me.ped, VH_RAY_THROUGH_GLASS, &hit);
    static bool told;
    if (got < 0 && !told) told = true, say("a ray could not run");
    return !got || (got == 1 && ((him.ped.valid() && hit.entity == him.ped) || (him.seat.valid() && hit.entity == him.seat) || hit.entity == me.ped || dist(hit.pos, b) < slack));
}

bool onScreen(Vector3 p) {
    float x, y;
    return g_screen(&p, &x, &y) != FALSE;
}

// Would they see him on GROUND right now?
bool inView(Vector3 ground, float size = 1) {
    const Vector3 across = ahead(heading(me.at, ground) + kPi / 2);
    for (const float side : {0.f, -.6f, .6f})
        for (const float h : {.1f, .8f, 1.5f, 2.4f}) {
            const Vector3 p = vec(ground.x + across.x * side * size, ground.y + across.y * side * size, ground.z + h * size);
            if (onScreen(p) && clear(me.cam, p)) return true;
        }
    return false;
}

void watch() {
    him.seen = him.faced = false;
    him.dist = flat(him.at, me.at);
    if (!him.shown) return;
    const Vector3 across = ahead(heading(me.cam, him.at) + kPi / 2);
    constexpr float kPoints[][2] = {{0, 2.2f}, {0, 1.5f}, {0, .5f}, {.7f, 1.5f}, {-.7f, 1.5f}};  // across, over his feet
    for (const auto& k : kPoints) {
        const Vector3 p = vec(him.at.x + across.x * k[0] * him.size, him.at.y + across.y * k[0] * him.size, him.at.z + k[1] * him.size);
        float x, y;
        if (!g_screen(&p, &x, &y) || !clear(me.cam, p, .4f)) continue;
        if (!him.seen) him.seen = true, him.sight += g_dt;
        if (him.dist < 75 * std::max(1.f, him.size) && std::fabs(x - .5f) < .24f && std::fabs(y - .5f) < .4f) return void(him.faced = true);
    }
}

// The least of him in sight, for the moment he goes: finer than watch()
bool glimpsed() {
    const Vector3 across = ahead(heading(me.cam, him.at) + kPi / 2);
    for (float x = -.6f; him.shown && x < .7f; x += .3f)
        for (float z = .3f; z < 2.6f; z += .35f) {
            const Vector3 p = vec(him.at.x + across.x * x * him.size, him.at.y + across.y * x * him.size, him.at.z + z * him.size);
            float sx, sy;
            if (g_screen(&p, &sx, &sy) && clear(me.cam, p, .4f)) return true;
        }
    return false;
}

bool rayDown(float x, float y, float from, float to, VhRayHit* hit, Entity past = him.ped) {
    const Vector3 a = vec(x, y, from), b = vec(x, y, to);
    return g_ray(&a, &b, VH_RAY_ALL, past, VH_RAY_THROUGH_GLASS, hit) == 1;
}

// The ground near the height of LIKE under X Y
bool floorAt(float x, float y, float like, Vector3* ground, float above, float below) {
    VhRayHit hit{};
    if (!rayDown(x, y, like + above, like - below, &hit) || hit.entity.valid() || hit.normal.z < .7f) return false;
    return *ground = hit.pos, true;
}

// The height of the water at X Y; FALSE where there is none. Under the land there may be some too.
bool waterAt(float x, float y, float* level) {
    alignas(16) float water[4] = {};
    const bool is = WATER::GET_WATER_HEIGHT_NO_WAVES(vec(x, y, 500), reinterpret_cast<Any>(water)) != 0;
    return *level = water[0], is;
}
bool deep(Vector3 ground, float most) {
    float level;
    return waterAt(ground.x, ground.y, &level) && level > ground.z + most;
}
// Nothing over GROUND: inside a house a ray down finds the floor, and no walls
bool openSky(Vector3 ground) {
    VhRayHit hit{};
    return !rayDown(ground.x, ground.y, ground.z + 45, ground.z + 3, &hit);
}

// Ground to stand on at X Y, D metres from the player: near their own level first, under roofs and trees, then higher.
bool groundAt(float x, float y, float d, Vector3* ground) {
    const float feet = me.at.z - 1, low = me.indoors ? 1.9f : 2.6f;
    for (const float over : {low, low + d * .25f}) {
        VhRayHit hit{};
        if (over > 3 && d < 25) break;
        if (!rayDown(x, y, feet + over, feet - 3 - d * .3f, &hit) || hit.entity.valid() || hit.normal.z < .7f) continue;
        if (deep(hit.pos, .6f)) return false;
        return *ground = hit.pos, true;
    }
    return false;
}

// Room for him on GROUND: nothing over his head and nothing at his shoulders
bool roomAt(Vector3 ground) {
    const Vector3 chest = up(ground, 1.4f), hat = up(ground, me.indoors ? 2.25f : 2.6f), knee = up(ground, .4f);
    if (!clear(knee, hat)) return false;
    for (int i = 0; i < 4; i++) {
        const Vector3 side = ahead(i * kPi / 2 + .4f);
        if (!clear(chest, vec(chest.x + side.x * .6f, chest.y + side.y * .6f, chest.z)) || !clear(vec(chest.x + side.x * 1.1f, chest.y + side.y * 1.1f, chest.z), chest)) return false;  // and back: a ray does not see the wall it starts in
    }
    return true;
}

// Looks for a place about D metres from the player where he can come into the world unseen: behind their back, in plain view
// once they turn round, or hidden when there is no such place. A few tries a frame; the longer it takes, the farther from D
// and from their back it may be.
bool seek(float d, int& tries, Vector3* out) {
    for (int i = 0; i < 3; i++) {
        const float loose = std::min(1.f, tries++ / 90.f);
        const Vector3 to = ahead(me.yaw + kPi + rnd(-1, 1) * (1.2f + .4f * loose));
        const float away = d * rnd(.85f - .3f * loose, 1.15f);
        Vector3 g;
        if (!groundAt(me.at.x + to.x * away, me.at.y + to.y * away, away, &g) || onScreen(up(g, .3f)) || onScreen(up(g, 2.3f)) || !roomAt(g)) continue;
        if (tries < 150 && !me.indoors && (!clear(me.eyes, up(g, 1.5f)) || !clear(me.eyes, up(g, 2.2f)))) continue;
        return *out = g, true;
    }
    return false;
}

// ---- How he gets about ----

// The ghost's way to GOAL: round what stands there while that gets him nearer, and through it when it does not. A giant turns
// slowly, walks where he looks, and nothing stops him.
void glide(float step, Vector3 goal, float stop) {
    const float far_ = flat(him.at, goal);
    if (far_ < him.best - 1 || g_now > him.bestAt + 7) him.best = far_, him.bestAt = g_now;
    const bool giant = him.size > 2;
    float to = heading(him.at, goal);
    if (giant) {
        const float miss = std::remainder(to - him.yaw, 2 * kPi);
        turnTo(to, 1);
        to = him.yaw, step *= std::clamp(1.3f - std::fabs(miss), .3f, 1.f);
    } else if (g_now < him.bestAt + 3)
        for (const float turn : {0.f, .5f, -.5f, 1.f, -1.f, 1.5f, -1.5f}) {
            const Vector3 way = ahead(to + turn * him.side), chest = up(him.at, 1.2f * him.size);
            if (!clear(chest, vec(chest.x + way.x * 1.8f, chest.y + way.y * 1.8f, chest.z))) continue;
            to += turn * him.side;
            break;
        }
    const Vector3 way = ahead(to);
    step = std::min(step, std::max(0.f, far_ - stop));
    const Vector3 before = up(him.at, 1.2f), after = vec(before.x + way.x * step, before.y + way.y * step, before.z);
    if (him.size == 1) him.inside = (him.inside || !clear(before, after)) && clear(after, before);  // into a wall, and out of it
    him.at.x = after.x, him.at.y = after.y;
    VhRayHit hit{};
    const float low = him.at.z - (giant ? 14 : 3), wade = .9f * him.size;
    bool ground = rayDown(him.at.x, him.at.y, him.at.z + (giant ? 2.5f : 1.7f), low, &hit);
    if (ground && hit.entity.valid()) ground = rayDown(him.at.x, him.at.y, hit.pos.z, low, &hit, hit.entity) && !hit.entity.valid();  // the ground under a car or whatever lies there
    float level = goal.z - him.at.z, water;
    const bool climbs = !giant && far_ < 6 && std::fabs(level) > 2.5f;  // they are on a roof, or in a pit
    if (ground && !climbs) level = hit.pos.z - him.at.z;
    if (giant && waterAt(him.at.x, him.at.y, &water) && him.at.z < water + .5f && (!ground || hit.pos.z < water - wade)) level = water - wade - him.at.z;  // he wades
    him.at.z += std::clamp(level, -9 * g_dt, (climbs ? 3.5f : giant ? 6.f : 9.f) * g_dt);
    place(him.ped, up(him.at, him.root));
    if (!giant) turnTo(to, 7);
    if (him.ghostUntil < g_now + .5 && him.size == 1 && (him.inside || !(ground && std::fabs(hit.pos.z - him.at.z) < .3f && roomAt(him.at)))) him.ghostUntil = g_now + 1;  // not in a wall
}

void haunt(double seconds) { him.ghostUntil = g_now + seconds, him.best = him.dist, him.bestAt = g_now, him.astray = 0; }

// The gait for his pace, and how fast its clip runs then. A mini's legs whirl, a giant's take their time.
int gaitFor(float* rate) {
    const float v = him.pace / him.size;
    int gait = 0;
    while (gait < 3 && v > kGaits[gait + 1].from * (him.gait > gait ? .85f : 1)) gait++;
    *rate = std::min(3.f, v / kGaits[gait].speed);
    return gait;
}
void ghostClip(int gait, float rate) {
    him.rate = rate;
    if (!gait) return halt();
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, FALSE, FALSE, FALSE);
    if (clipReady(kGaits[gait].dict)) playClip(him.ped, kGaits[gait].dict, kMove, true, std::max(.35f, rate));
    else him.rate = 0;  // the clip is still on its way
    him.gait = gait, him.ghost = true, him.given = g_now;
}

// Every frame: on at WANT m/s, 0 to stand. The game walks him as it walks anyone, round the houses and up the stairs. Where it
// does not, he goes as the ghost he is.
void stride(float want, float least, bool low = false) {
    if (him.behind) halt(), haunt(4);  // back from their trail: the game may not have him yet
    if (low && want > 0) {  // on all fours: no clip knows that, so the script does it all
        if (!him.low) halt(), him.low = him.ghost = true;
        him.pace += std::clamp(want - him.pace, -12 * g_dt, 9 * g_dt);
        glide(him.pace * g_dt, up(me.at, -1), 1);
        const bool runs = him.pace > 4;
        const Pose* const way = runs ? pose::Gallop : pose::Pad;  // twelve poses, and the metres they take
        him.paws = std::fmod(him.paws + him.pace * g_dt / (runs ? 3.86f : 1.8f), 1.f);
        const float at = him.paws * 12, t = static_cast<float>(g_now - him.given) / .35f;
        const int i = static_cast<int>(at) % 12;
        between(way[i], way[(i + 1) % 12], at - std::floor(at));
        g_quick = t < 1 ? 11 / (1 - t) : 0, him.was = him.at;
        return;
    }
    if (him.low) halt(), g_pose = nullptr, g_quick = kQuick;
    him.pace = want > 0 ? him.pace + std::clamp(want - him.pace, -12 * g_dt, 6 * g_dt) : 0;
    float rate;
    const int gait = gaitFor(&rate);
    if (gait && him.gait == 0 && him.size == 1 && g_now >= him.ghostUntil && !roomAt(him.at)) him.ghostUntil = g_now + 1;  // the game cannot walk him out of a wall
    const bool ghost = gait && (g_now < him.ghostUntil || him.size != 1);
    const float step = flat(him.at, him.was), nearer = flat(him.was, me.at) - him.dist, drop = him.was.z - him.at.z;
    him.was = him.at;
    const bool other = gait != him.gait || (ghost && std::fabs(rate - him.rate) > .35f);
    if (ghost != him.ghost || (other && (!gait || !him.gait || g_now > him.given + .6)) || (gait && !ghost && g_now > him.given + 5 && step < .5f * him.pace * g_dt)) {
        if (ghost || !gait) ghostClip(gait, rate);
        else {
            ENTITY::FREEZE_ENTITY_POSITION(him.ped, FALSE);
            ENTITY::SET_ENTITY_COLLISION(him.ped, TRUE, TRUE, FALSE);
            TASK::TASK_GO_TO_ENTITY(him.ped, me.ped, -1, .5f, static_cast<float>(gait));
        }
        him.gait = gait, him.ghost = ghost, him.given = g_now;
    }
    if (!gait) return turnTo(heading(him.at, me.at), 2);
    if (ghost) return glide(him.pace * g_dt, up(me.at, -1), 1);
    him.yaw = heading(him.at, me.at);
    PED::SET_PED_MOVE_RATE_OVERRIDE(him.ped, std::clamp(rate * g_trim[gait], .5f, 3.f));

    if (drop < 8 * g_dt) him.fall = 0, him.firm = him.at;
    else if ((him.fall += g_dt) > .5f) {
        say("he fell, at %.0f %.0f %.0f", him.at.x, him.at.y, him.at.z);
        place(him.ped, up(him.firm, him.root));
        him.at = him.was = him.firm, him.fall = 0;
        return haunt(6);
    }
    him.astray = std::max(0.f, him.astray + step - 1.5f * nearer);
    if (him.astray > (him.seen ? 45 : 20)) {
        say("the game finds him no way in from %.0f m: he goes as a ghost", him.dist);
        haunt(6), him.bestAt -= 3;  // straight on
        return;
    }
    if (g_now < him.given + .8 || him.dist < 3) return;
    him.walked += step, him.asked += him.pace * g_dt;
    if ((him.time += g_dt) < 2) return;
    const float part = him.walked / std::max(.1f, him.asked);
    if (part < least) {
        say("the game moves him %.1f m where he should make %.1f: he goes as a ghost", him.walked, him.asked);
        haunt(++g_fails < 3 ? 6 : 600);
    } else g_fails = 0, g_trim[gait] = std::clamp(g_trim[gait] / std::sqrt(part), .6f, 2.f);
    him.walked = him.asked = him.time = 0;
}

// Far off nothing of the world is loaded that could carry him. There he goes the way they went, a ghost over the ground that was
// under them, and is as much there as anywhere else.
void travel(float speed) {
    if (!him.behind) {
        halt(), g_pose = nullptr, him.behind = him.ghost = true;
        const auto next = std::min_element(g_trail.begin(), g_trail.end(), [](Vector3 a, Vector3 b) { return flat(a, him.at) < flat(b, him.at); });
        g_trail.erase(g_trail.begin(), next);
    }
    him.pace += std::clamp(speed - him.pace, -300 * g_dt, 8 * g_dt);  // in sight at once no faster than he can run
    float rate, left = him.pace * g_dt, yaw = him.yaw;
    const int gait = gaitFor(&rate);
    if (gait && (gait != him.gait || std::fabs(rate - him.rate) > .35f) && (!him.gait || g_now > him.given + .3)) ghostClip(gait, rate), him.behind = true;
    while (left > 0 && !g_trail.empty()) {
        const Vector3 to = g_trail.front();
        const float d = dist(him.at, to);
        if (d > .5f) yaw = heading(him.at, to);
        if (d > left) him.at = vec(mix(him.at.x, to.x, left / d), mix(him.at.y, to.y, left / d), mix(him.at.z, to.z, left / d));
        else him.at = to, g_trail.pop_front();
        left -= d;
    }
    if (Vector3 g; floorAt(him.at.x, him.at.y, him.at.z, &g, 2.5f, 5)) him.at.z += std::clamp(g.z - him.at.z, -12 * g_dt, 12 * g_dt);
    him.was = him.firm = him.at, place(him.ped, up(him.at, him.root)), turnTo(yaw, 5);
}

// Every frame of a hunt: nearer to them at WANT m/s, by whichever way there is. In sight he runs no faster than he can.
void come(float want, float least, bool low = false) {
    if (want > 0 && him.dist > (him.behind ? 110 : 140)) return travel(him.seen && him.dist < 500 ? 14.f : std::max(want, std::clamp(him.dist / 22, 7.f, 75.f)));
    if (g_trail.size() > 40) g_trail.erase(g_trail.begin(), g_trail.end() - 40);
    stride(want, least, low);
}

// He goes to GOAL at SPEED, as a trick of its own. FALSE when he does not get there, or it has to end here.
bool walkTo(Vector3 goal, float speed, float stop, double patience) {
    him.best = flat(him.at, goal), him.bestAt = g_now;
    if (!him.ghost) halt();
    for (const double end = g_now + patience; g_now < end;) {
        if (!step()) return halt(), false;
        him.dist = flat(him.at, me.at);
        if (flat(him.at, goal) < stop) return halt(), true;
        him.pace += std::clamp(speed - him.pace, -14 * g_dt, 14 * g_dt);
        float rate;
        const int gait = gaitFor(&rate);
        if (gait && (gait != him.gait || std::fabs(rate - him.rate) > .35f) && (!him.gait || g_now > him.given + .3)) ghostClip(gait, rate);
        glide(him.pace * g_dt, goal, stop * .7f);
    }
    return halt(), false;
}

}  // namespace
