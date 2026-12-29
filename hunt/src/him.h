// The player and him: where they are, what can be seen, his figure, and how he gets about.
#pragma once
#include <atomic>

#include "game.h"

namespace {

HMODULE g_module;
std::atomic<int> g_press;  // the key: 1, with Shift 2

constexpr uint64_t kHim = 0xFB75855BEE950259ull;      // el_silbon
constexpr uint64_t kStandIn = 0xE020EF3A1A48776Full;  // a_m_x_aa_vagrant_mixed_mixed_low_00: when his own figure is not in the game
constexpr uint32_t kUpDict = 0xFC0BAAB5, kUpClip = 0x44E21C90;  // ambient@scenarios@shared@on_ground@getup@fromass@male_a@base, base
constexpr uint32_t kMove = 0xE61DC582;                          // move: the clip of each gait
constexpr struct {
    uint32_t dict;  // gameplay@sports@am_football@proto@loco@male@normal@am_football@walk, run, sprint
    float speed;    // m/s, as the game walks anyone
    float from;     // the pace at which he falls into it
} kGaits[] = {{0, 1, 0}, {0x3EA38A58, 1.55f, .05f}, {0x2A1EE2AA, 3.7f, 2.5f}, {0xA3AFFAB4, 6.5f, 5.1f}};

constexpr float kSwamp[][3] = {{-3990.f, -3000.f, 5.f}, {-5282.f, -2947.3f, 3.5f}, {-4840.1f, -3401.9f, 2.9f}};  // dry ground in Grassrivers

// What his body does on top of the game's own movement: degrees about each bone's X, Y and Z, worked out on his figure with
// the arms hanging down.
constexpr int kBones[] = {14411, 14412, 14413, 14284, 21030, 37873, 46065, 53675, 54187, 34606, 22798, 65478, 6884, 55120, 43312};  // SKEL_Spine1 to 3, Neck1, Head, UpperArm, Forearm, Hand, Thigh, Calf: left, right
constexpr int kJoints = 15, kHead = 4;
struct Pose {
    float v[kJoints][3];
};
constexpr Pose kWounded{{{0, 10, 0}, {0, 10, 0}, {0, 9, 0}, {0, 8, 0}, {0, 12, 0}, {19, -27, 4}, {-26, -14, -13}, {-2, 95, 0}, {16, 76, 0}, {0, 4, 62}, {0, 13, -72}}};  // bent over, both hands on his belly
constexpr Pose kReach{{{0, 10, 0}, {0, 10, 0}, {0, 8, 0}, {0, 0, 0}, {0, -8, 0}, {-9, 75, -32}, {9, 75, 32}, {57, 28, 0}, {-57, 28, 0}, {0, -14, -39}, {0, -14, 39}}};      // both palms out before him
constexpr Pose kLift{{{0, -3, 0}, {0, -3, 0}, {0, 0, 0}, {0, -6, 0}, {0, -14, 0}, {-31, 123, -12}, {31, 123, 12}, {34, 13, 0}, {-34, 13, 0}, {0, -10, -69}, {0, -10, 69}}};  // both palms up, 2.9 m over his feet
constexpr Pose kCrawlA{{{0, 36, 0}, {0, 34, 0}, {0, 30, 0}, {0, -28, 0}, {0, -45, 0}, {31, 35, -70}, {-52, -3, 67}, {-9, -15, 0}, {26, -15, 0}, {0, -4, 0}, {0, 1, 5}, {0, 87, 0}, {0, 37, 0}, {0, -105, 0}, {0, -105, 0}}};  // on all fours: left hand and leg before
constexpr Pose kCrawlB{{{0, 36, 0}, {0, 34, 0}, {0, 30, 0}, {0, -28, 0}, {0, -45, 0}, {52, -3, -67}, {-31, 35, 70}, {-26, -15, 0}, {9, -15, 0}, {0, 1, -5}, {0, -4, 0}, {0, 37, 0}, {0, 87, 0}, {0, -105, 0}, {0, -105, 0}}};  // and the right ones
constexpr Pose kPerchUp{{{0, 12, 0}, {0, 10, 0}, {0, 8, 0}, {0, 0, 0}, {0, 6, 0}, {-8, 63, -70}, {19, 70, 58}, {22, 86, 0}, {-28, 86, 0}, {0, -47, -25}, {0, -46, 22}, {0, 70, 0}, {0, 70, 0}, {0, -115, 0}, {0, -115, 0}}};  // crouched on a roof, both fists up
constexpr Pose kPerchDown{{{0, 26, 0}, {0, 22, 0}, {0, 18, 0}, {0, 0, 0}, {0, -20, 0}, {37, 35, -70}, {-37, 35, 70}, {2, -15, 0}, {-2, -15, 0}, {0, 0, -22}, {0, 0, 22}, {0, 70, 0}, {0, 70, 0}, {0, -115, 0}, {0, -115, 0}}};  // and down
constexpr Pose kHold{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {-9, 0, -7}, {0, 0, 0}, {14, 37, 0}, {0, 0, 0}, {0, 30, -59}}};  // an umbrella in his right hand
constexpr Pose kPick{{{0, 34, 0}, {0, 30, 0}, {0, 26, 0}, {0, -12, 0}, {0, -14, 0}, {0, 0, 0}, {-29, 49, 70}, {0, 0, 0}, {10, -15, 0}, {0, 0, 0}, {0, -10, -4}}};  // picks something up
constexpr Pose kDustA{{{0, 4, 0}, {0, 4, 0}, {0, 4, 0}, {0, 10, 0}, {0, 16, 0}, {-24, 5, 43}, {-21, 35, 37}, {-29, 39, 0}, {-35, 64, 0}, {0, -69, 43}, {0, -16, -20}}};  // the hat in his left hand, and he dusts it with the right
constexpr Pose kDustB{{{0, 4, 0}, {0, 4, 0}, {0, 4, 0}, {0, 10, 0}, {0, 16, 0}, {-24, 5, 43}, {-7, 10, 49}, {-29, 39, 0}, {-28, 65, 0}, {0, -69, 43}, {0, 11, -12}}};
constexpr Pose kFlex{{{0, -4, 0}, {0, -4, 0}, {0, -2, 0}, {0, 0, 0}, {0, -4, 0}, {-10, 76, -8}, {10, 76, 8}, {-34, 69, 0}, {34, 69, 0}, {0, -22, 61}, {0, -22, -61}}};  // shows his arms
constexpr Pose kHips{{{0, -3, 0}, {0, -3, 0}, {0, 0, 0}, {0, 0, 0}, {0, -4, 0}, {25, -25, -18}, {-25, -25, 18}, {45, 50, 0}, {-45, 50, 0}, {0, 33, -18}, {0, 33, 18}}};  // hands on his hips
constexpr Pose kWave{{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {23, 70, 51}, {0, 0, 0}, {-20, 62, 0}, {0, 0, 0}, {0, -17, 17}}};  // waves
constexpr Pose kWind{{{0, -4, 0}, {0, -4, 0}, {0, -4, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {61, 6, 30}, {0, 0, 0}, {13, 92, 0}, {0, 0, 0}, {0, 10, 11}}};  // reaches back to throw
constexpr Pose kThrow{{{0, 14, 0}, {0, 12, 0}, {0, 10, 0}, {0, 0, 0}, {0, -10, 0}, {0, 0, 0}, {-11, 87, 28}, {0, 0, 0}, {-33, -15, 0}, {0, 0, 0}, {0, -4, -3}}};  // and throws
constexpr Pose kGrab{{{0, 24, 0}, {0, 20, 0}, {0, 16, 0}, {0, -10, 0}, {0, -22, 0}, {43, 16, -70}, {-43, 16, 70}, {-6, -15, 0}, {6, -15, 0}, {0, 2, -3}, {0, 2, 3}}};  // both hands on a bumper
constexpr Pose kJuggleA{{{0, -3, 0}, {0, -3, 0}, {0, 0, 0}, {0, -6, 0}, {0, -12, 0}, {-45, 45, 70}, {44, 0, -33}, {-49, 77, 0}, {47, 29, 0}, {0, -55, -13}, {0, -33, -29}}};  // juggles
constexpr Pose kJuggleB{{{0, -3, 0}, {0, -3, 0}, {0, 0, 0}, {0, -6, 0}, {0, -12, 0}, {-44, 0, 33}, {45, 45, -70}, {-47, 29, 0}, {49, 77, 0}, {0, -33, 29}, {0, -55, 13}}};
constexpr Pose kBowlPose{{{0, 28, 0}, {0, 24, 0}, {0, 18, 0}, {0, -14, 0}, {0, -20, 0}, {6, 1, -20}, {-32, 59, 70}, {12, 30, 0}, {35, -15, 0}, {0, -30, 11}, {0, 68, 35}}};  // sends a car on its way
constexpr Pose kKick{{{0, -4, 0}, {0, -4, 0}, {0, 0, 0}, {0, 0, 0}, {0, 8, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 62, 0}, {0, 0, 0}, {0, -8, 0}}};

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
}

// ---- Him ----

int (*g_figure)();      // ElSilbon.dll: 1 when his figure is in the game
void (*g_went)(int);    // ElSilbon.dll: 0 before he is put into the world, 1 when that went well

struct {
    Ped ped;
    bool own, told;      // his own figure, and ElSilbon.dll knows that it went well
    bool shown;          // he is in the world at AT; else he is hidden
    bool seen, faced;    // on the screen with nothing in between; in the middle of it, and near enough to stare
    Vector3 at;          // his feet
    float yaw;
    float root, dist, side = 1, tilt;  // his middle over his feet; metres from the player; his head: which way, how far
    float size = 1;      // times himself: the mini, the giant, and he folded up on a car seat
    float sunk, sink;    // metres his body hangs lower than his bones would have it, and should
    bool shaped;         // his bones are scaled or sunk
    bool bare, light;    // without his hat; without his sack
    Entity seat;         // what he sits in
    bool low;            // on all fours
    float paws;          // how far his hands and feet are in their stride
    double made;
    float sight;         // seconds in sight, for the log
    Pose bent;           // his bones as they are turned now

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
} him;
const Pose* g_pose;      // what his bones go to, null for the game's own movement
Pose g_live;             // a pose that moves
float g_quick = 9;       // how fast they go there, a second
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
    him.gait = 0, him.ghost = him.low = false, him.pace = 0, him.given = g_now;
}
void dismount() {  // out of whatever he sits in
    him.seat = {};
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(him.ped, FALSE, FALSE);
    halt();
}

// Size and sinking. The game scales a bone by 4 at most: a giant grows out of his hips and his back once more.
constexpr int kRootBone = 63798, kHipBone = 56200, kBackBone = 11569;  // SKEL_ROOT, SKEL_Pelvis, SKEL_Spine_Root
bool shape() {
    const float first = std::min(him.size, 4.f), rest = him.size / first;
    if (him.size == 1 && him.sunk < .005f) {
        if (him.shaped)
            for (int b : {kRootBone, kHipBone, kBackBone}) pedBoneTransformClear(him.ped, b);
        return him.shaped = false, true;
    }
    him.shaped = true;
    bool done = pedBoneTransformSet(him.ped, kRootBone, 0, 0, -him.sunk, first, first, first) != FALSE;
    if (rest > 1) done = done && pedBoneTransformSet(him.ped, kHipBone, 0, 0, 0, rest, rest, rest) && pedBoneTransformSet(him.ped, kBackBone, 0, .509f * (rest - 1), 0, rest, rest, rest);
    return done;
}
bool grow(float size) {
    him.size = 1, him.sunk = him.sink = 0, shape();
    him.size = size;
    if (shape()) return true;
    say("his size cannot be changed here");
    him.size = 1, shape();
    return false;
}
float rootOf(float size) { return 1.072f * size - .056f; }  // his middle over his soles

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
    size(kSackBone, him.light ? .1f : 1);
    size(kSantaBone, c == kSanta && !him.bare ? 4.f : 1);
    size(kPumpkinBone, c == kPumpkin ? 4.f : 1);
}

void unbend() {
    g_pose = nullptr, g_quick = 9, him.bent = {}, him.tilt = him.sink = 0;
    pedBoneRotationClear(him.ped, 0);
    if (him.sunk > 0) him.sunk = 0, shape();
}

void turnTo(float to, float speed) {
    if (him.size > 2) speed = std::min(speed, .38f);  // the giant turns slowly, whatever he does
    him.yaw += std::clamp(std::remainder(to - him.yaw, 2 * kPi), -speed * g_dt, speed * g_dt);
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw);
}

// Every frame: his bones a little nearer to where they should be
void bend() {
    const float part = 1 - std::exp(-g_quick * g_dt);
    if (him.sink > 0 || him.sunk > 0) him.sunk = him.sunk + (him.sink - him.sunk) * part, him.sunk = him.sink > 0 || him.sunk > .005f ? him.sunk : 0, shape();
    float most = 0;
    for (int i = 0; i < kJoints; i++)
        for (int k = 0; k < 3; k++) {
            const float want = (g_pose ? g_pose->v[i][k] : 0) + (i == kHead && k == 2 ? him.side * him.tilt : 0);
            him.bent.v[i][k] += (want - him.bent.v[i][k]) * part;
            most = std::max({most, std::fabs(him.bent.v[i][k]), std::fabs(want)});
        }
    if (most < .3f) return most > 0 ? unbend() : void();
    for (int i = 0; i < kJoints; i++) pedBoneRotationSet(him.ped, kBones[i], him.bent.v[i][0], him.bent.v[i][1], him.bent.v[i][2]);
}

// To and fro between two poses, T from 0 to 1
void between(const Pose& a, const Pose& b, float t) {
    for (int i = 0; i < kJoints; i++)
        for (int k = 0; k < 3; k++) g_live.v[i][k] = mix(a.v[i][k], b.v[i][k], t);
    g_pose = &g_live;
}

void umbrella(bool open);  // shows.h

void hide() {
    if (him.ped.valid()) {
        ENTITY::SET_ENTITY_VISIBLE(him.ped, FALSE);
        if (him.seat.valid()) dismount();
        else if (him.gait || him.low) halt();
        unbend();
        umbrella(false);
        if (g_burns) g_burns = 0, FIRE::STOP_ENTITY_FIRE(him.ped, FALSE, FALSE), fade(kLoop, 0, .5f);
    }
    him.shown = him.seen = him.faced = false;
}

void remove() {
    if (there(him.ped)) {
        hide();
        alignas(16) Ped gone = him.ped;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&gone));
    }
    if (him.own && !him.told) g_went(1);
    him = {};
    g_burns = 0, g_life = -1;
}

// He exists from here on, hidden. The script waits while his model loads.
bool make() {
    static bool ownFailed;
    if (there(him.ped)) return true;
    him = {};
    const Vector3 back = ahead(me.yaw + kPi), at = vec(me.at.x + back.x * 40, me.at.y + back.y * 40, me.at.z);
    him.own = !ownFailed && g_figure && g_figure() == 1;
    if (him.own) g_went(0);
    if (him.own && !spawnPed(kHim, at, 0, &him.ped)) {
        say("the game would not make his own figure: a stand-in comes");
        g_went(1);
        ownFailed = true, him = {};
    }
    if (!him.ped.valid() && !spawnPed(kStandIn, at, 0, &him.ped)) return say("the game would not make the stand-in either"), him = {}, false;
    him.made = g_now, him.side = rnd(0, 1) < .5f ? 1.f : -1.f;
    halt(), hide(), dress();
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(him.ped, TRUE, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(him.ped, TRUE);
    ENTITY::SET_ENTITY_LOD_DIST(him.ped, 400);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(him.ped, TRUE);
    PED::SET_PED_CAN_RAGDOLL(him.ped, FALSE);
    PED::SET_PED_KEEP_TASK(him.ped, TRUE);
    AUDIO::STOP_PED_SPEAKING(him.ped, TRUE);
    say("%s is in the world, hidden", him.own ? "he" : "his stand-in");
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
    him.at = him.was = him.firm = ground, him.shown = true, him.dist = him.best = flat(ground, me.at), him.bestAt = g_now;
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

// ---- A frame ----

void fly();       // tricks.h: what is in the air
void tidy(bool);  // tricks.h: what has to go
void menu();      // menu.h

void frame() {
    WAIT(0);
    static double last = seconds();
    const double now = seconds();
    g_dt = static_cast<float>(std::min(.1, now - last));
    g_now += g_dt, last = now;
    runSounds();
    runPicture();
    menu();
    fly();
    tidy(false);
    if (him.shown) bend();
    if (him.shown && g_set.light > 0 && him.dist < 130) {  // a little cold light on his face and chest, or he is black on black; red in his rage
        const Vector3 to = ahead(heading(him.at, me.at));
        const bool fire = g_now < g_burns, red = fire || g_now < g_rage;
        const float s = std::max(.4f, him.size);
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(him.at.x + to.x * 1.5f * s, him.at.y + to.y * 1.5f * s, him.at.z + 1.4f * him.size), red ? 225 : 150, fire ? 120 : red ? 70 : 175, red ? 45 : 215, 4.5f * s,
                                        g_set.light * (fire ? rnd(1.6f, 3.f) : 1));
    }
}

// What keeps him from hunting them: a cutscene, a menu, death
uint32_t busy() {
    static uint32_t stuck = VH_STATE_SWITCHING | VH_STATE_CUTSCENE | VH_STATE_SHOP_MENU;  // ViceHook itself has not proven these
    const uint32_t state = g_state(nullptr) & ~VH_STATE_PHONE;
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

bool step() {
    frame();
    seePlayer();
    soft();
    return there(him.ped) && !busy() && g_press != 2 && (g_summoned || !mission());
}

// While one lives a trick runs: the log says so, and the trial world knows that he may do more than walk.
struct Act {
    const char *name, *outer;
    explicit Act(const char* n) : name(n), outer(g_act) { say("trick: %s", n), g_act = n; }
    ~Act() {
        say("trick over: %s", name);
        g_act = outer, g_pose = nullptr, g_quick = 9, him.sink = 0;
    }
};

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
    for (const float h : {.4f, 1.5f, 2.4f})
        if (onScreen(up(ground, h * size)) && clear(me.cam, up(ground, h * size))) return true;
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
    const float low = him.at.z - (giant ? 9 : 3);
    bool ground = rayDown(him.at.x, him.at.y, him.at.z + (giant ? 2.5f : 1.7f), low, &hit);
    if (ground && hit.entity.valid()) ground = rayDown(him.at.x, him.at.y, hit.pos.z, low, &hit, hit.entity) && !hit.entity.valid();  // the ground under a car or whatever lies there
    float level = goal.z - him.at.z, water;
    const bool climbs = !giant && far_ < 6 && std::fabs(level) > 2.5f;  // they are on a roof, or in a pit
    if (ground && !climbs) level = hit.pos.z - him.at.z;
    if (giant && waterAt(him.at.x, him.at.y, &water) && him.at.z < water + .5f && (!ground || hit.pos.z < water - 5)) level = water - 5 - him.at.z;  // he wades
    him.at.z += std::clamp(level, -9 * g_dt, (climbs ? 3.5f : giant ? 4.f : 9.f) * g_dt);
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
    if (low && want > 0) {  // on all fours: no clip knows that, so the script does it all
        if (!him.low) halt(), him.low = him.ghost = true;
        him.pace += std::clamp(want - him.pace, -12 * g_dt, 9 * g_dt);
        glide(him.pace * g_dt, up(me.at, -1), 1);
        him.paws += him.pace * g_dt / mix(.33f, .80f, std::min(1.f, him.pace / 10));
        between(kCrawlA, kCrawlB, .5f + .5f * std::sin(him.paws));
        g_quick = 20, him.sink = .58f, him.was = him.at;
        return;
    }
    if (him.low) halt(), g_quick = 9, him.sink = 0;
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
