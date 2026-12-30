// The hunt without the game: a stand-in ViceHook.dll with a small world behind it. The real ElSilbon.asi runs in it, night after
// night, against a player who idles, looks round, runs, drives, shoots ... and every frame is looked at by the world itself: he must
// never appear, jump or vanish in plain view, never stand in the air, a car he throws must come down again, and the player must
// always get everything back.
//   world ElSilbon.asi <scene> <seed> [frames.csv]     (nights.py runs many, and knows the scenes)
// Prints what happened; exit 1 when something was wrong.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "../SDK/inc/main.h"
#include "../src/cops.h"

namespace {

constexpr float kPi = 3.14159265f;
const double kStep = 1. / (getenv("FPS") ? atoi(getenv("FPS")) : 60);  // pictures a second
struct Id { uint64_t id; const char* name; };
const Id kNatives[] = {
#include "natives.inc"
    {0x6DEF2C9A2589560Cull, "GET_ENTITY_MODEL"},
};

std::string g_scene;
bool is(const char* list) { return (" " + std::string(list) + " ").find(" " + g_scene + " ") != std::string::npos; }
std::mt19937 g_random;
float rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(g_random); }
double g_time;            // seconds of the world
double g_clock = 20.9;    // hours
constexpr double kHour = 2 * 60;  // seconds an hour of the game takes: as in GTA V

int g_wrong;
std::map<std::string, int> g_count;
void note(const char* kind, const char* format, ...) {
    char text[400];
    va_list a;
    va_start(a, format);
    vsnprintf(text, sizeof(text), format, a);
    va_end(a);
    g_count[kind]++;
    printf("%8.2f %02d:%02d  %-7s %s\n", g_time, static_cast<int>(g_clock), static_cast<int>(g_clock * 60) % 60, kind, text);
}
void wrong(const char* format, ...) {
    char text[400];
    va_list a;
    va_start(a, format);
    vsnprintf(text, sizeof(text), format, a);
    va_end(a);
    if (g_wrong++ < 12) note("WRONG", "%s", text);
}

Vector3 vec(float x, float y, float z) { Vector3 v; v.x = x, v.y = y, v.z = z; return v; }
Vector3 up(Vector3 v, float h) { return vec(v.x, v.y, v.z + h); }
float flat(Vector3 a, Vector3 b) { return std::hypot(a.x - b.x, a.y - b.y); }
Vector3 ahead(float h) { return vec(-std::sin(h), std::cos(h), 0); }
float heading(Vector3 from, Vector3 to) { return std::atan2(from.x - to.x, to.y - from.y); }
float turn(float a) { return std::remainder(a, 2 * kPi); }

// ---- the land ----

struct Box { float x0, y0, z0, x1, y1, z1; };
std::vector<Box> g_boxes;
bool g_flat;
float land(float x, float y) {
    if (x < -2000 && y < -2000) return 3 + .3f * std::sin(x / 9);  // the swamp
    if (x > 1800 && y > 300 && y < 1300) return std::max(-9.f, 3 - std::max(0.f, x - 2150) * .06f);  // the beach, and the sea
    if (std::hypot(x - 592, y - 2498) < 400) return 5 + .2f * std::sin(x / 9);  // the golf course
    return g_flat ? 10 : 10 + 3 * std::sin(x / 70) + 2.5f * std::cos(y / 55) + .8f * std::sin((x + y) / 17);
}
bool g_deep;  // they swim
float water(float x, float y) { return g_deep ? 17.f : x < -2000 && y < -2000 ? 2.95f : x > 1800 && y > 300 && y < 1300 ? 1.f : std::hypot(x - 592, y - 2498) < 400 ? 3.f : 6.2f; }

// What is solid is there only where the game has loaded it: 250 m round the player, some seconds after they got there
Vector3 g_loaded;
double g_loadedAt;
Vector3 g_home;  // where they were at first
float g_loadTime = 3;
bool g_refuses;  // the game does not make the giant and the mini: he is scaled then

struct Body {
    Entity e; uint64_t model; Vector3 at; float heading; bool ped, visible, frozen, solid, safe, alive, clip;
    int gait = 0; float rate = 1, pace = 0; Vector3 way{};  // gait, rate: as the game walks them; way: of what was thrown, m/s
    bool vehicle = false, made = false, kept = false, rolls = false, burns = false, glued = false, spun = false, torn = false;  // made: by the plugin; kept: the plugin answers for it; rolls: it is flying, or sliding; torn: there is only half of them
    double pushed = -9, until = 0, aloft = 0;  // aloft: since when nothing has held it up
    float upright = 1, want = 0;
    int task = 0, health = 200, seat = 0;
    Entity in{}, on{}, foe{};  // what they sit in, hang on, fight or flee
    Vector3 off{}, goal{};
    std::map<int, Entity> seats;
};
enum { kDrives = 1, kWanders, kFlees, kFights };
std::map<uint64_t, Body> g_bodies;
uint64_t g_nextBody = 100;
Entity add(uint64_t model, Vector3 at, bool ped) {
    Entity e;
    e.a = g_nextBody++, e.b = 7;
    g_bodies[e.a] = {e, model, at, 0, ped, true, false, true, false, true, false};
    g_bodies[e.a].aloft = g_time;
    return e;
}
Entity g_me, g_car, g_him, g_dog;
double g_satAt = -9;         // when they got into the car
Entity g_own;                // their own character
Entity g_becomes;            // whom the player becomes with the next picture
bool g_atOnce;               // or at once
bool plays() { return g_me.valid() && g_me == g_him; }  // the player is him
bool g_inCar, g_shot, g_backs;  // g_backs: they try to reverse
std::map<int, Vector3> g_bent;  // his bones as the plugin has turned them
std::map<uint64_t, std::set<int>> g_turns, g_moves;  // and those of other people
std::map<int, double> g_blocked;  // the keys that the game does not get, until
int g_outfits;
std::map<uint32_t, std::pair<int, int>> g_arms;  // what he has been given: the rounds in it, and all of them
uint32_t g_inHand;           // 0 none
double g_mouse, g_giving;    // the clicks are kept from the game until; the plugin waits for a weapon until
bool g_noGuns;               // the game gives him none
Body& me() { return g_bodies[g_me.a]; }
Body* body(Entity e) { auto it = g_bodies.find(e.a); return it == g_bodies.end() || !(it->second.e == e) ? nullptr : &it->second; }

struct Sort { bool car, heli, bike, cycle, big, boat, law; int seats; };
Sort sortOf(uint64_t m) {
    switch (m) {
    case 3: return {false, true, false, false, false, false, false, 4};
    case 4: return {false, false, true, false, false, false, false, 2};
    case 5: return {true, false, false, false, true, false, false, 14};
    case 6: return {true, false, false, false, false, false, true, 4};
    case 0x70D54E4D43616BCBull: case 0xC90B5928E300DA7Full: case 0xC6886898E7AAE4AFull: return {false, false, false, true, false, false, false, 1};
    case 0xCA0D7CD291657C2Aull: case 0x3B2B126772B99471ull: return {false, false, false, false, false, true, false, 4};
    case 0x81641535832FBD74ull: return {true, false, false, false, true, false, false, 2};
    case 0x7859CDC26928CE2Dull: case 0xB961DE72C18EDF77ull: return {true, false, false, false, false, false, false, 2};
    default: return {true, false, false, false, false, false, false, 4};
    }
}
Entity addCar(uint64_t model, Vector3 ground, float yaw) {
    const Entity e = add(model, up(ground, .7f), false);
    g_bodies[e.a].vehicle = true, g_bodies[e.a].heading = yaw;
    return e;
}
float half(const Body& b) { return b.ped ? 1.f : b.vehicle ? .7f : .05f; }
float floorUnder(Vector3 p, float step = .6f) {
    float f = land(p.x, p.y);
    for (const Box& b : g_boxes)
        if (p.x > b.x0 && p.x < b.x1 && p.y > b.y0 && p.y < b.y1 && b.z1 <= p.z + step) f = std::max(f, b.z1);
    return f;
}
void getOut(Body& b) {
    if (Body* v = body(b.in)) v->seats.erase(b.seat);
    b.in = {};
    if (b.e == g_me) g_inCar = false;
}
void sit(Body& b, Body& v, int seat) {
    getOut(b);
    if (v.seats.count(seat)) wrong("seat %d is taken", seat);
    v.seats[seat] = b.e, b.in = v.e, b.seat = seat, b.at = up(v.at, .3f);
    if (b.e == g_me) g_car = v.e, g_inCar = true, g_satAt = g_time;
}

std::vector<std::string> g_tricks;  // what he is at, from his own log
bool g_dying;
double g_calledAt, g_wokeAt;        // from the menu; out of the sack
bool within(const char* trick) { return std::find(g_tricks.begin(), g_tricks.end(), trick) != g_tricks.end(); }
std::map<int, float> g_scale;       // his bones
constexpr struct { uint64_t model; float size; } kFigures[] = {{0xFB75855BEE950259ull, 1}, {0x1A7C36678799BFF7ull, 10}, {0xDF94628884225AD3ull, .27f}};  // his own three
float bodySize() {
    const auto it = g_bodies.find(g_him.a);
    for (const auto& f : kFigures) if (it != g_bodies.end() && f.model == it->second.model) return f.size;
    return 1;  // the stand-in
}
float hisSize() { return bodySize() * (g_scale.count(56200) ? g_scale[56200] : 1); }  // his pelvis carries his legs, and the root of his spine the rest
float rootOf(float size) { const float b = bodySize(), k = size / b; return std::fabs(size - 1) < .01f ? 1 : k * (1.015f * b + .056f) - .056f; }
int g_marker, g_markers;            // he on the map
Entity g_marked;
std::vector<int> g_keys;            // what the player still has to press
bool g_told;                        // how far he is stood on the screen
float g_toldAway;
bool g_excused = true;              // he may be gone: they were in the sack, he is dead, sent away, or it is day
double g_goneSince;

float g_yaw, g_pitch = -.08f;  // of the camera
Vector3 eye() {
    const Vector3 a = ahead(g_yaw), at = g_inCar ? g_bodies[g_car.a].at : me().at;
    return g_inCar ? vec(at.x - a.x * 5.5f, at.y - a.y * 5.5f, at.z + 1.6f) : vec(at.x - a.x * 3.2f, at.y - a.y * 3.2f, at.z + .8f);
}

bool slab(const Vector3& a, const Vector3& d, const Box& b, float* t, Vector3* normal) {
    float t0 = 0, t1 = 1;
    int axis = 0;
    const float o[] = {a.x, a.y, a.z}, w[] = {d.x, d.y, d.z}, lo[] = {b.x0, b.y0, b.z0}, hi[] = {b.x1, b.y1, b.z1};
    for (int i = 0; i < 3; i++) {
        if (std::fabs(w[i]) < 1e-9f) { if (o[i] < lo[i] || o[i] > hi[i]) return false; continue; }
        float u = (lo[i] - o[i]) / w[i], v = (hi[i] - o[i]) / w[i];
        if (u > v) std::swap(u, v);
        if (u > t0) t0 = u, axis = i;
        t1 = std::min(t1, v);
        if (t0 > t1) return false;
    }
    if (t0 <= 0) return false;  // a ray does not see what it starts in
    *t = t0;
    *normal = vec(axis == 0 ? (w[0] > 0 ? -1.f : 1.f) : 0, axis == 1 ? (w[1] > 0 ? -1.f : 1.f) : 0, axis == 2 ? (w[2] > 0 ? -1.f : 1.f) : 0);
    return true;
}

// 1 hit, 0 free. ALL: what is not loaded too, for the world's own eyes
int shoot(Vector3 a, Vector3 b, Entity ignore, VhRayHit* hit, bool all = false) {
    const Vector3 d = vec(b.x - a.x, b.y - a.y, b.z - a.z);
    float best = 2;
    VhRayHit out{};
    const bool there = all || (g_time > g_loadedAt + g_loadTime && flat(g_loaded, a) < 250);
    if (there) {
        const int n = static_cast<int>(std::hypot(d.x, d.y) / .5f) + 1;
        float before = a.z - land(a.x, a.y);
        for (int i = 1; i <= n && before > 0; i++) {
            const float t = static_cast<float>(i) / n, now = a.z + d.z * t - land(a.x + d.x * t, a.y + d.y * t);
            if (now <= 0) {
                float lo = t - 1.f / n, hi = t;
                for (int k = 0; k < 14; k++) { const float m = (lo + hi) / 2; (a.z + d.z * m - land(a.x + d.x * m, a.y + d.y * m) > 0 ? lo : hi) = m; }
                best = hi;
                const float x = a.x + d.x * hi, y = a.y + d.y * hi, sx = land(x + .1f, y) - land(x - .1f, y), sy = land(x, y + .1f) - land(x, y - .1f);
                const float l = std::sqrt(sx * sx + sy * sy + .04f);
                out.normal = vec(-sx / l, -sy / l, .2f / l);
                break;
            }
            before = now;
        }
        for (const Box& box : g_boxes) {
            float t;
            Vector3 normal;
            if (slab(a, d, box, &t, &normal) && t < best) best = t, out.normal = normal;
        }
    }
    for (auto& [id, o] : g_bodies) {
        if (o.e == ignore || !o.solid || o.in.valid() || o.on.valid()) continue;
        const float r = o.ped ? .35f : o.vehicle ? 1.4f : .3f, lo = o.ped ? -1.f : o.vehicle ? -.7f : 0, hi = .8f;
        float t;
        Vector3 normal;
        if (slab(a, d, {o.at.x - r, o.at.y - r, o.at.z + lo, o.at.x + r, o.at.y + r, o.at.z + hi}, &t, &normal) && t < best) best = t, out.normal = normal, out.entity = o.e;
    }
    if (best > 1) return 0;
    out.pos = vec(a.x + d.x * best, a.y + d.y * best, a.z + d.z * best);
    if (hit) *hit = out;
    return 1;
}

bool screen(Vector3 p, float* x, float* y) {
    const Vector3 c = eye(), f = ahead(g_yaw), r = vec(f.y, -f.x, 0);
    const float dx = p.x - c.x, dy = p.y - c.y, dz = p.z - c.z, cp = std::cos(g_pitch), sp = std::sin(g_pitch), along = dx * f.x + dy * f.y;
    const float deep = along * cp + dz * sp, high = dz * cp - along * sp, side = dx * r.x + dy * r.y, k = std::tan(25 * kPi / 180);
    *x = *y = -1;
    if (deep < .1f) return false;
    const float sx = .5f + side / deep / k / (16.f / 9) / 2, sy = .5f - high / deep / k / 2;
    if (sx < 0 || sx > 1 || sy < 0 || sy > 1) return false;
    return *x = sx, *y = sy, true;
}

// How much of him the player can see, by the world's own eyes
int visibleParts(const Body& him) {
    if (!him.visible) return 0;
    int n = 0;
    const float size = hisSize();
    const Vector3 feet = up(him.at, -rootOf(size)), across = ahead(heading(eye(), him.at) + kPi / 2);
    for (float h : {.1f, .6f, 1.2f, 1.8f, 2.4f})
        for (float s : {-.45f, 0.f, .45f}) {
            const Vector3 p = vec(feet.x + across.x * s * size, feet.y + across.y * s * size, feet.z + h * size);
            float x, y;
            n += screen(p, &x, &y) && !shoot(eye(), p, g_inCar ? g_car : g_me, nullptr, true);
        }
    return n;
}

// What flies, falls or slides
void roll(Body& b) {
    const float dt = static_cast<float>(kStep), fast = std::hypot(b.way.x, b.way.y);
    const bool pushed = g_time < b.pushed + 1.5 * kStep;
    if (!pushed) b.way.z -= 9.8f * dt;
    Vector3 to = vec(b.at.x + b.way.x * dt, b.at.y + b.way.y * dt, b.at.z + b.way.z * dt);
    VhRayHit hit{};
    if (fast > .5f && shoot(b.at, vec(to.x + b.way.x * .05f, to.y + b.way.y * .05f, to.z + std::max(0.f, b.way.z) * .05f), b.e, &hit, true) && hit.normal.z < .5f) {
        Body* o = body(hit.entity);
        if (o && o->e == g_me && fast > 5 && !o->safe) g_count["hits on the player"]++, o->health = std::max(100, o->health - 40);
        if (o && !o->ped && !o->vehicle) o->rolls = true, o->way = vec(b.way.x * .6f, b.way.y * .6f, 2), o->upright = .1f;  // a bin
        else b.way.x = b.way.y = 0, to.x = b.at.x, to.y = b.at.y;
    }
    const float ground = std::max(floorUnder(to, b.vehicle ? 1.2f : .6f), sortOf(b.model).boat ? water(to.x, to.y) : -99.f) + half(b);
    if (to.z <= ground) {
        to.z = ground, b.way.z = std::max(0.f, b.way.z);
        if (!pushed) {
            const float slower = std::max(0.f, 1 - 7 * dt / std::max(fast, .01f));
            b.way.x *= slower, b.way.y *= slower;
            if (fast < .3f) b.rolls = false, b.way = {}, b.upright = b.spun && !(b.e == g_car) && rnd(0, 1) < .4f ? -1.f : b.upright, b.spun = false;
        }
        b.aloft = g_time;
    } else if (pushed) b.aloft = g_time;
    else if (g_time > b.aloft + 8) wrong("a thrown thing does not come down"), b.aloft = g_time;
    b.at = to;
}

// ---- ViceHook ----

struct Script { void (*main)(); LPVOID fiber; double wake; };
std::vector<Script> g_scripts;
size_t g_running;
LPVOID g_runner;
void (*g_unload)();
KeyboardHandler g_key;
bool g_shift;
uint32_t g_state;
bool g_mission;
int64_t g_wallet = 12000;
bool g_black, g_wasBlack;
float g_dark, g_edges, g_grain, g_face, g_cloth;
bool g_cam, g_phone;         // a camera of the plugin's looks; the phone is out
int g_cams, g_stars;
float g_rain;
Entity g_shell;              // a grenade
double g_boomAt;
struct Fire { Vector3 at; double until; };
std::vector<Fire> g_fires;
struct Handler { std::string name; VhEventHandler to; void* ctx; };
std::vector<Handler> g_handlers;
struct Heard { std::string name; float volume; double start, length; bool loop; };
std::map<int, Heard> g_sounds;
int g_nextSound = 1;
double g_saves;           // the game's saves are held until then
double g_menuSaves;       // and those of the pause menu
uint32_t g_waiting;       // a save that waits
double g_saveUntil;       // the game writes one
double g_clicks, g_holds; // the left button is down, and G
bool g_sacked;            // somebody is in his sack
std::set<std::string> g_did;  // the first words of what the plugin has logged
FILE* g_csv;

void WINAPI fiberMain(void* n) { g_scripts[reinterpret_cast<size_t>(n)].main(); for (;;) SwitchToFiber(g_runner); }

uint64_t g_native;
std::vector<uint64_t> g_args;
alignas(16) uint64_t g_ret[4];
Entity ent(int i) { Entity e; e.a = g_args.at(i), e.b = g_args.at(i + 1); return e; }
float real(int i) { float f; const uint32_t b = static_cast<uint32_t>(g_args.at(i)); memcpy(&f, &b, 4); return f; }
int whole(int i) { return static_cast<int>(g_args.at(i)); }
Vector3 point(int i) { Vector3 v; memcpy(&v, &g_args.at(i + 1) - 1, 16); return v; }
template <class T> void give(T v) { memcpy(g_ret, &v, sizeof(v)); }

// Where the road is: a long bend through the land
Vector3 road(float s) { return vec(s, 60 * std::sin(s / 140), 0); }
float roadYaw(float s) { return heading({}, vec(1, 60 / 140.f * std::cos(s / 140), 0)); }
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) h += static_cast<uint8_t>(*s), h += h << 10, h ^= h >> 6;
    return h += h << 3, h ^= h >> 11, h + (h << 15);
}

void setCoords(Body& b, Vector3 p, float over) {
    if (b.e == g_me && flat(b.at, p) > 60) g_loaded = p, g_loadedAt = g_time;
    b.at = vec(p.x, p.y, p.z + over);
}

using Native = void (*)();
const std::unordered_map<std::string, Native>& natives() {
    auto must = [](int i) -> Body& {
        static Body none{};
        Body* b = body(ent(i));
        if (!b) wrong("a native was called for something that does not exist"), b = &none;
        return *b;
    };
    static auto need = must;
    static const std::unordered_map<std::string, Native> all = {
        {"PLAYER_PED_ID", [] { give(g_me); }}, {"GET_PLAYER_INDEX", [] { give<int>(3); }},
        {"VI_CHANGE_PLAYER_PED", [] {
            const Body& b = need(1);
            if (whole(0) != 3 || whole(3) || !whole(4) || whole(5) || b.in.valid() || me().in.valid() || !b.alive) wrong("the player is changed wrongly");
            if (is("benever")) return give<int>(0);
            if (g_inHand) wrong("they go with a gun in his hand");
            g_atOnce ? g_me = b.e : g_becomes = b.e;
            give<int>(1), g_count["changes"]++;
        }},
        {"ADD_EXPLOSION", [] { if (whole(2) || !(real(3) >= 0 && real(3) <= 1) || (whole(5) && real(3) > 0)) wrong("an explosion's numbers are not in their places"); g_count["shocks"]++; }},
        {"EXPLODE_VEHICLE", [] { Body& b = need(0); need(4); if (!b.vehicle || !whole(2) || whole(3)) wrong("something else is blown up"); for (auto& [seat, who] : b.seats) if (Body* w = body(who)) w->alive = false, w->health = 0; g_count["bursts"]++; }},
        {"GET_PED_IN_VEHICLE_SEAT", [] { const Body& v = need(0); const auto it = v.seats.find(whole(2)); give(it == v.seats.end() ? Entity{} : it->second); }},
        {"IS_ENTITY_A_VEHICLE", [] { give<int>(need(0).vehicle); }}, {"CLEAR_PLAYER_WANTED_LEVEL", [] { if (!(ent(0) == g_me)) wrong("somebody else is forgiven"); g_stars = 0; }},
        {"HAS_PED_GOT_WEAPON", [] { need(0); give<int>(g_arms.count(static_cast<uint32_t>(g_args.at(2))) != 0); }},
        {"SET_CURRENT_PED_WEAPON", [] {
            const uint32_t key = static_cast<uint32_t>(g_args.at(2));
            if (!(need(0).e == g_him) || whole(3) != 1 || whole(4) || (key != 0xA2719263 && !g_arms.count(key))) wrong("he draws what he has not got: %x", key);
            g_inHand = key == 0xA2719263 ? 0 : key;
        }},
        {"IS_PED_IN_ANY_VEHICLE", [] { give<int>(need(0).in.valid()); }},
        {"GET_VEHICLE_PED_IS_USING", [] { give(need(0).in); }},
        {"GET_ENTITY_COORDS", [] { give(need(0).at); }},
        {"GET_GAMEPLAY_CAM_COORD", [] { give(eye()); }},
        {"GET_GAMEPLAY_CAM_ROT", [] { give(vec(g_pitch, 0, turn(g_yaw))); }},
        {"GET_CLOCK_HOURS", [] { give(static_cast<int>(g_clock)); }},
        {"GET_CLOCK_MINUTES", [] { give(static_cast<int>(g_clock * 60) % 60); }},
        {"GET_MILLISECONDS_PER_GAME_MINUTE", [] { give(static_cast<int>(kHour * 1000 / 60)); }},
        {"SET_CLOCK_TIME", [] { g_clock = whole(0) + whole(1) / 60. + 1e-6; }},
        {"GET_INTERIOR_FROM_ENTITY", [] { need(0); give<int>(is("room house") && flat(me().at, g_home) < 60 ? 5 : 0); }},
        {"GET_ENTITY_HEIGHT_ABOVE_GROUND", [] { const Vector3 p = need(0).at; give(p.z - floorUnder(p)); }},
        {"IS_ENTITY_IN_WATER", [] { const Vector3 p = need(0).at; give<int>(p.z - .75f < water(p.x, p.y)); }},
        {"IS_PED_SWIMMING", [] { const Vector3 p = need(0).at; give<int>(land(p.x, p.y) < water(p.x, p.y) - 1.2f); }},
        {"GET_WATER_HEIGHT_NO_WAVES", [] { const Vector3 p = point(0); *reinterpret_cast<float*>(g_args.at(2)) = water(p.x, p.y); give<int>(1); }},
        {"DOES_ENTITY_EXIST", [] { give<int>(body(ent(0)) != nullptr); }},
        {"IS_ENTITY_DEAD", [] { give<int>(!need(0).alive); }},
        {"GET_ENTITY_MODEL", [] { give(need(0).model); }},
        {"SET_ENTITY_COORDS", [] { Body& b = need(0); getOut(b), setCoords(b, point(2), 1); }},
        {"SET_ENTITY_COORDS_NO_OFFSET", [] { setCoords(need(0), point(2), 0); }},
        {"SET_ENTITY_HEADING", [] { need(0).heading = real(2); }},
        {"FREEZE_ENTITY_POSITION", [] { need(0).frozen = whole(2) != 0; }},
        {"SET_ENTITY_VISIBLE", [] { need(0).visible = whole(2) != 0; }},
        {"SET_ENTITY_COLLISION", [] { need(0).solid = whole(2) != 0; }},
        {"SET_ENTITY_INVINCIBLE", [] { need(0).safe = whole(2) != 0; }},
        {"SET_ENTITY_AS_MISSION_ENTITY", [] { need(0).kept = true; }}, {"SET_ENTITY_LOD_DIST", [] { need(0); }},
        {"SET_BLOCKING_OF_NON_TEMPORARY_EVENTS", [] { need(0); }}, {"SET_PED_CAN_RAGDOLL", [] { need(0); }}, {"SET_PED_KEEP_TASK", [] { need(0); }}, {"SET_PED_LEG_IK_MODE", [] { need(0); }}, {"STOP_PED_SPEAKING", [] { need(0); }},
        {"TASK_STAND_STILL", [] { need(0).gait = need(0).task = 0; }},
        {"CLEAR_PED_TASKS", [] { need(0).clip = false, need(0).gait = 0; }},
        {"CLEAR_PED_TASKS_IMMEDIATELY", [] { Body& b = need(0); b.clip = false, b.gait = b.task = 0, getOut(b); }},
        {"TASK_GO_TO_ENTITY", [] {
            const float gait = real(6);
            if (!(ent(2) == g_me) || whole(4) != -1 || real(5) != .5f || !(gait == 1 || gait == 2 || gait == 3)) wrong("he is sent somewhere else");
            need(0).gait = static_cast<int>(gait), need(0).clip = false;
        }},
        {"SET_PED_MOVE_RATE_OVERRIDE", [] { if (!(real(2) >= .5f && real(2) <= 3)) wrong("a pace of %f", real(2)); need(0).rate = real(2); }},
        {"IS_PED_SHOOTING", [] { need(0); give<int>(g_shot); }},
        {"IS_PED_MALE", [] { need(0); give<int>(1); }},
        {"SET_ENTITY_VELOCITY", [] {
            Body& b = need(0);
            b.way = point(2);
            if (b.frozen || b.ped || !(std::fabs(b.way.x) + std::fabs(b.way.y) + std::fabs(b.way.z) < 90)) wrong("something is pushed wrongly: %.0f %.0f %.0f", b.way.x, b.way.y, b.way.z);
            b.pushed = g_time, b.rolls = true;
            if (within("lift") && !b.seats.empty() && b.at.z - land(b.at.x, b.at.y) > 2.5f) g_count["frames with people overhead"]++;
        }},
        {"SET_ENTITY_ANGULAR_VELOCITY", [] { const Vector3 v = point(2); Body& b = need(0); if (!(std::hypot(v.x, v.y) < (b.e == g_car && g_inCar ? 4 : 9))) wrong("something is turned wrongly"); b.spun = true; g_count["throws"]++; }},
        {"DELETE_ENTITY", [] {
            const Entity e = *reinterpret_cast<Entity*>(g_args.at(0));
            Body* b = body(e);
            if (!b || !(b->made || b->torn)) return wrong("deleted something else");
            if (g_turns.count(e.a) || g_moves.count(e.a)) wrong("the bones of what is gone stay turned");
            if (e == g_me) return wrong("the player is deleted");
            getOut(*b);
            for (auto& [seat, who] : std::map<int, Entity>(b->seats)) if (Body* w = body(who)) getOut(*w);
            g_bodies.erase(e.a);
            if (e == g_him) g_him = {}, g_scale.clear(), g_arms.clear(), g_inHand = 0;
        }},
        {"REQUEST_ANIM_DICT", [] {}},
        {"HAS_ANIM_DICT_LOADED", [] { give<int>(g_time > 2); }},
        {"PLAY_ENTITY_SCRIPTED_ANIM", [] {
            const char* b = reinterpret_cast<const char*>(g_args.at(2));
            if (!(*reinterpret_cast<const float*>(b + 0x14) > .3f && *reinterpret_cast<const float*>(b + 0x14) <= 3) || *reinterpret_cast<const float*>(b + 0x18) != 1 || *reinterpret_cast<const int*>(b + 0x28) != -1 || *reinterpret_cast<const uint64_t*>(b + 0x48) != 0x8000) wrong("a clip's settings are not in their places");
            need(0).clip = true;
        }},
        {"REQUEST_COLLISION_AT_COORD", [] {}},
        {"HAS_COLLISION_LOADED_AROUND_ENTITY", [] { need(0); give<int>(g_time > g_loadedAt + g_loadTime); }},
        {"GET_CLOSEST_VEHICLE_NODE_WITH_HEADING", [] {
            const Vector3 p = point(0);
            Vector3 best = road(p.x);
            for (float s = p.x - 40; s < p.x + 40; s += 2) if (flat(road(s), p) < flat(best, p)) best = road(s);
            best.z = land(best.x, best.y);
            *reinterpret_cast<Vector3*>(g_args.at(2)) = best, *reinterpret_cast<float*>(g_args.at(3)) = roadYaw(best.x);
            give<int>(1);
        }},
        {"DRAW_LIGHT_WITH_RANGE", [] { if (!(real(5) > 0 && real(6) > 0 && whole(2) <= 255)) wrong("a light's numbers are not in their places"); }},
        {"SET_ENTITY_AS_NO_LONGER_NEEDED", [] { if (Body* b = body(*reinterpret_cast<Entity*>(g_args.at(0)))) b->kept = false; else wrong("let go of what is not there"); }},
        {"SET_ENTITY_DYNAMIC", [] { need(0); }}, {"PLAY_PAIN", [] { need(0); g_count["screams"]++; }}, {"SET_CONTROL_SHAKE", [] {}}, {"SET_VEHICLE_ENGINE_ON", [] { need(0); }}, {"SET_VEHICLE_ON_GROUND_PROPERLY", [] { need(0); }},
        {"CREATE_CAMERA_WITH_PARAMS", [] { g_cams++; give<int>(7); }}, {"DESTROY_CAM", [] { g_cams--; if (whole(0) != 7) wrong("another camera is destroyed"); }}, {"RENDER_SCRIPT_CAMS", [] { g_cam = whole(0) != 0; }},
        {"SET_CAM_COORD", [] { const Vector3 p = point(1); if (whole(0) != 7 || p.z < land(p.x, p.y) + .2f) wrong("the camera is under the ground"); }}, {"POINT_CAM_AT_COORD", [] { if (whole(0) != 7) wrong("another camera is turned"); }},
        {"ATTACH_ENTITY_TO_ENTITY", [] { Body& b = need(0); need(2); if (b.vehicle) wrong("a car hangs on somebody: with people in it that takes the game down"); b.on = ent(2), b.off = point(5); }}, {"DETACH_ENTITY", [] { need(0).on = {}; }},
        {"GET_ENTITY_HEADING", [] { give(need(0).heading); }}, {"GET_ENTITY_HEALTH", [] { give(need(0).health); }}, {"GET_ENTITY_MAX_HEALTH", [] { need(0); give<int>(200); }}, {"GET_ENTITY_UPRIGHT_VALUE", [] { give(need(0).upright); }},
        {"GET_ENTITY_SPEED", [] { const Body& b = need(0); give(b.rolls ? std::hypot(b.way.x, b.way.y) : b.pace); }},
        {"SET_ENTITY_HEALTH", [] { Body& b = need(0); b.health = whole(2); if (b.health <= 0) b.alive = false; if ((b.e == g_me || b.e == g_own) && b.health < 100) wrong("a kick kills the player"); }},
        {"SET_ENTITY_ROTATION", [] { need(0).heading = point(2).z; }},
        {"GET_NUMBER_OF_FIRES_IN_RANGE", [] { const Vector3 p = point(0); int n = 0; for (const Fire& f : g_fires) n += g_time < f.until && flat(f.at, p) < real(2) + .6f; give(n); }},
        {"IS_ENTITY_ON_FIRE", [] { give<int>(need(0).burns); }}, {"START_ENTITY_FIRE", [] { need(0).burns = true; }}, {"STOP_ENTITY_FIRE", [] { need(0).burns = false; }},
        {"IS_EXPLOSION_IN_SPHERE", [] { give<int>(0); }}, {"GET_RAIN_LEVEL", [] { give(g_rain); }},
        {"IS_PROJECTILE_IN_AREA", [] { const Vector3 a = point(0), b = point(2); const Body* s = body(g_shell); give<int>(s && s->at.x > a.x && s->at.y > a.y && s->at.z > a.z && s->at.x < b.x && s->at.y < b.y && s->at.z < b.z); }},
        {"GET_PROJECTILE_OF_PROJECTILE_TYPE_WITHIN_DISTANCE", [] {
            const Body* s = body(g_shell);
            const bool is_ = s && static_cast<uint32_t>(g_args.at(2)) == joaat("weapon_thrown_grenade") && flat(s->at, need(0).at) < real(3);
            if (is_) *reinterpret_cast<Vector3*>(g_args.at(4)) = s->at, *reinterpret_cast<Entity*>(g_args.at(5)) = s->e;
            give<int>(is_);
        }},
        {"IS_PED_HUMAN", [] { give<int>(need(0).model != 0xD824844D21A18524ull && !(ent(0) == g_dog)); }}, {"SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE", [] { need(0).glued = whole(2) == 1; }},
        {"SET_PED_INTO_VEHICLE", [] { Body &b = need(0), &v = need(2); if (!v.vehicle || whole(4) >= sortOf(v.model).seats - 1) wrong("there is no such seat"); if (b.frozen) wrong("a frozen one is seated"); sit(b, v, whole(4)); }},
        {"GET_PLAYER_WANTED_LEVEL", [] { need(0); give(g_stars); }},
        {"TASK_COMBAT_PED", [] { Body& b = need(0); need(2); if (plays() && (ent(2) == g_me || ent(2) == g_own)) wrong("somebody is set on the player"); b.task = kFights, b.foe = ent(2); }}, {"TASK_FLEE_PED", [] { Body& b = need(0); need(2); b.task = kFlees, b.foe = ent(2), b.until = g_time + 12, g_count["people flee"]++; }},
        {"TASK_VEHICLE_DRIVE_TO_COORD", [] { Body& b = need(0); if (!(b.in == ent(2)) || !(real(6) > 3 && real(6) < 40)) wrong("he drives what he does not sit in"); b.task = kDrives, b.goal = point(4), b.want = real(6); }},
        {"TASK_VEHICLE_DRIVE_WANDER", [] { Body& b = need(0); if (!(b.in == ent(2))) wrong("they drive what they do not sit in"); b.task = kWanders; }},
        {"IS_THIS_MODEL_A_CAR", [] { give<int>(sortOf(g_args.at(0)).car); }}, {"IS_THIS_MODEL_A_HELI", [] { give<int>(sortOf(g_args.at(0)).heli); }}, {"IS_THIS_MODEL_A_QUADBIKE", [] { give<int>(0); }},
        {"IS_THIS_MODEL_A_BICYCLE", [] { give<int>(sortOf(g_args.at(0)).cycle); }}, {"IS_THIS_MODEL_A_BIKE", [] { give<int>(sortOf(g_args.at(0)).bike); }},
        {"IS_VEHICLE_SEAT_FREE", [] { const Body& v = need(0); give<int>(!v.seats.count(whole(2)) && whole(2) < sortOf(v.model).seats - 1); }}, {"VI_GET_VEHICLE_SEAT_COUNT", [] { give(sortOf(need(0).model).seats); }},
        {"SET_VEHICLE_ALARM", [] { need(0); }}, {"START_VEHICLE_ALARM", [] { need(0); g_count["alarms"]++; }}, {"SET_VEHICLE_DOOR_BROKEN", [] { need(0); }}, {"SMASH_VEHICLE_WINDOW", [] { need(0); g_count["windows"]++; }}, {"VI_SOUND_VEHICLE_HORN", [] { need(0); }},
        {"VI_IS_BIG_VEHICLE", [] { give<int>(sortOf(need(0).model).big); }}, {"VI_IS_LAW_VEHICLE", [] { give<int>(sortOf(need(0).model).law); }}, {"VI_GET_PED_PHONE_STATE", [] { need(0); give<int>(g_phone ? 3 : 0); }},
    };
    return all;
}

}  // namespace

VH_API void scriptRegister(HMODULE, void (*main)()) { g_scripts.push_back({main, nullptr, 0}); }
VH_API void scriptRegisterAdditionalThread(HMODULE m, void (*main)()) { scriptRegister(m, main); }
VH_API void scriptUnregister(HMODULE) {}
VH_API void scriptWait(DWORD ms) { g_scripts[g_running].wake = g_time + ms / 1000.; SwitchToFiber(g_runner); }
VH_API void nativeInit(uint64_t id) { g_native = id, g_args.clear(); }
VH_API void nativePush64(uint64_t v) { g_args.push_back(v); }
VH_API uint64_t* nativeCall() {
    static std::unordered_map<uint64_t, Native> by;
    if (by.empty())
        for (const Id& n : kNatives) {
            auto it = natives().find(n.name);
            if (it != natives().end()) by[n.id] = it->second;
            else printf("the world has no %s\n", n.name), g_wrong++;
        }
    memset(g_ret, 0, sizeof(g_ret));
    g_args.reserve(16);
    by.at(g_native)();
    return g_ret;
}
VH_API void keyboardHandlerRegister(KeyboardHandler k) { g_key = k; }
VH_API void keyboardHandlerUnregister(KeyboardHandler) {}
VH_API void unloadHandlerRegister(HMODULE, void (*u)()) { g_unload = u; }
VH_API uint32_t getHookVersion() { return 0x002500; }
VH_API void showNotification(const char* t) {
    note("notice", "%s", t), g_calledAt = 0;
    if (strstr(t, "Get into a car")) g_keys.push_back(VK_F4);  // the menu is still open
}
VH_API int hudHint(const char* title, const char* t, float) { note("hint", "%s: %s", title, t); return strlen(t) < 256 ? 1 : (wrong("a hint is too long"), 0); }
VH_API int raycast(const Vector3* a, const Vector3* b, int, Entity ignore, int, VhRayHit* hit) { if (hit) *hit = {}; g_count["rays"]++; return shoot(*a, *b, ignore, hit); }
VH_API BOOL worldToScreen(const Vector3* p, float* x, float* y) { return screen(*p, x, y); }
VH_API uint32_t gameState(uint32_t*) { return g_state | (g_phone ? VH_STATE_PHONE : 0); }
VH_API BOOL getFlowState(VhFlow* f) { *f = {}; f->running = TRUE, f->ticking = !g_mission; return TRUE; }
VH_API int worldGetNear(int kind, const Vector3* p, float r, Entity* out, int cap) {
    std::vector<std::pair<float, Entity>> found;
    for (auto& [id, b] : g_bodies) {
        const float d = std::hypot(flat(b.at, *p), b.at.z - p->z);
        if (d < r && (kind == VH_WORLD_PEDS ? b.ped : kind == VH_WORLD_VEHICLES ? b.vehicle : !b.ped && !b.vehicle)) found.push_back({d, b.e});
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < found.size() && i < static_cast<size_t>(cap); i++) out[i] = found[i].second;
    return static_cast<int>(found.size());
}
void loads(uint64_t model) {
    static std::set<uint64_t> had;
    const double wait = had.insert(model).second ? .7 : .03;
    if (plays()) g_giving = g_time + wait + .1;  // the menu opens only after that
    scriptWait(static_cast<DWORD>(wait * 1000));
}
Entity brought(uint64_t model, Vector3 at, bool ped) {
    const Entity e = add(model, at, ped);
    Body& b = g_bodies[e.a];
    b.made = b.kept = b.rolls = true;
    float x, y;
    const Body* h = body(g_him);
    if (!g_black && !(h && h->visible && flat(h->at, at) < 4.5f) && screen(up(at, .5f), &x, &y) && !shoot(eye(), up(at, .5f), g_inCar ? g_car : g_me, nullptr, true)) wrong("something pops up in plain view, %.0f m from the player", flat(at, me().at));
    g_count["most things"] = std::max(g_count["most things"], static_cast<int>(std::count_if(g_bodies.begin(), g_bodies.end(), [](auto& o) { return o.second.made; })));
    return e;
}
VH_API BOOL spawnPed(uint64_t model, Vector3 at, float, Ped* out) {
    const bool own = std::any_of(std::begin(kFigures), std::end(kFigures), [&](auto& f) { return f.model == model; });
    if (own && (g_scene == "lost" || (g_refuses && model != kFigures[0].model))) return scriptWait(1500), FALSE;
    loads(model);
    if (!own && model != 0xE020EF3A1A48776Full) return *out = brought(model, at, true), TRUE;
    if (g_him.valid()) wrong("there are two of him");
    *out = g_him = add(model, at, true);
    g_bodies[g_him.a].made = true;
    return TRUE;
}
VH_API BOOL spawnVehicle(uint64_t model, Vector3 at, float yaw, Vehicle* out) { loads(model); *out = brought(model, at, false); g_bodies[out->a].vehicle = true, g_bodies[out->a].heading = yaw; return TRUE; }
VH_API BOOL spawnObject(uint64_t model, Vector3 at, Object* out) { loads(model); *out = brought(model, at, false); return TRUE; }
VH_API int mapMarkerAddForEntity(Entity e, uint32_t style) {
    if (!body(e) || !(e == g_him) || g_marker || style != VH_MARKER_OBJECTIVE) wrong("a mark on the map for something else");
    return g_marked = e, g_marker = ++g_markers + 40;
}
VH_API BOOL mapMarkerRemove(int id) { if (id != g_marker || !id) wrong("another mark is removed"); return g_marker = 0, TRUE; }
VH_API BOOL mapMarkerColour(int id, uint32_t c) { if (id != g_marker || c != VH_MARKER_COLOUR_RED) wrong("another mark is coloured"); return TRUE; }
VH_API BOOL mapMarkerScale(int id, float s) { if (id != g_marker || !(s > 0 && s <= 10)) wrong("a mark is scaled wrongly"); return TRUE; }
VH_API BOOL keyIsDown(int vk) { return vk == 'S' ? g_backs : vk == VK_LBUTTON ? g_time < g_clicks : vk == 'G' ? g_time < g_holds : FALSE; }
VH_API BOOL holdGamePad(HMODULE m, const char* owner, uint32_t mask) { if (!m || !owner || (g_time > g_giving && (mask & ~0x8000u) != (g_inHand && g_tricks.empty() ? 0x628Eu : 0x628F | VH_PADMASK_RT)) || ((mask & 0x8000) && g_tricks.empty() && !g_black && !g_wasBlack) || (me().in.valid() && g_time > g_satAt + 2.5 * kStep)) wrong("other buttons are held: %x", mask); return TRUE; }
VH_API BOOL holdPauseSave(DWORD ms, const char* why) { if (why && strlen(why) > 58) wrong("the line about saving is too long"); return g_menuSaves = g_time + ms / 1000., TRUE; }
VH_API void dropHeldSaves(uint32_t bits) { g_waiting &= ~bits, g_count["dropped saves"]++; }
VH_API int autosaveRunning() { return g_time < g_saveUntil; }
VH_API BOOL getPadState(VhPad*) { return FALSE; }
VH_API void blockGameKey(int vk) { g_blocked[vk] = g_time + 1.5 * kStep; }
VH_API void blockGameInput(uint32_t what) { if (what & VH_BLOCK_MOUSE) g_mouse = g_time + 1.5 * kStep; }
VH_API BOOL giveWeapon(Ped p, uint32_t key) {
    if (!plays() || !(p == g_him) || !g_tricks.empty()) wrong("a weapon for somebody else");
    const double wait = rnd(.02f, .4f);
    g_giving = g_time + wait + .1, scriptWait(static_cast<DWORD>(wait * 1000));
    if (g_noGuns || !body(p) || rnd(0, 1) < .12f) return FALSE;
    return g_arms[key] = {12, 24}, g_inHand = key, TRUE;
}
VH_API int pedAmmo(Ped p, VhAmmo* out, int cap) {  // only what is out
    const auto a = g_arms.find(g_inHand);
    if (!body(p) || a == g_arms.end() || cap < 1) return body(p) ? 0 : -1;
    return out[0] = {a->first, 12, a->second.first, a->second.second}, 1;
}
VH_API BOOL pedAmmoSet(Ped p, uint32_t key, int rounds, int total) {
    if (!(p == g_him) || key != g_inHand || rounds < 0 || rounds > 12 || rounds > total || total > 100000) return wrong("ammo that cannot be: %d of %d", rounds, total), FALSE;
    return g_arms[key] = {rounds, total}, TRUE;
}
VH_API uint32_t outfitSave(Ped p) { if (!body(p) || !body(p)->ped) wrong("the clothes of nobody"); return g_outfits++, 77; }
VH_API void outfitRelease(uint32_t id) { if (id != 77 || --g_outfits < 0) wrong("clothes are given back twice"); }
VH_API BOOL spawnPedOutfit(uint64_t model, Vector3 at, float, uint32_t clothes, Ped* out) {
    if (clothes != 77) wrong("clothes that nobody saved");
    const float luck = rnd(0, 1);
    scriptWait(static_cast<DWORD>(luck < .8f ? rnd(60, 900) : rnd(900, 4000)));
    if (luck > .92f) return FALSE;
    return *out = brought(model, at, true), luck < .75f;
}
VH_API int pedBonesSet(Ped p, VhBonePose* b, int n, int stride) {
    Body* who = body(p);
    if (!who || !who->ped || p == g_him || n < 1 || n > 1024 || stride != sizeof(VhBonePose)) return wrong("the bones of nobody"), 0;
    for (int i = 0; i < n; i++) {
        bool ok = b[i].tag && b[i].flags >= 1 && b[i].flags <= 3;
        for (int k = 0; k < 3; k++) ok = ok && std::fabs(b[i].rot[k]) <= 180.1f && std::fabs(b[i].pos[k]) <= 1 && (!(b[i].flags & 2) || (b[i].scale[k] >= .1f && b[i].scale[k] <= 4));
        if (!ok) wrong("bone %d of somebody: %.0f %.0f %.0f, %.2f %.2f %.2f, %.2f", b[i].tag, b[i].rot[0], b[i].rot[1], b[i].rot[2], b[i].pos[0], b[i].pos[1], b[i].pos[2], b[i].scale[0]);
        if (b[i].flags & 1) g_turns[p.a].insert(b[i].tag);
        if (b[i].flags & 2) g_moves[p.a].insert(b[i].tag), who->torn |= b[i].scale[0] < .11f;
        b[i].result = 1;
    }
    std::set<std::pair<uint64_t, int>> all;
    for (auto& of : {g_turns, g_moves}) for (auto& [id, tags] : of) for (int t : tags) all.insert({id, t});
    if (all.size() + g_bent.size() > 512) wrong("%d bones are turned at once", static_cast<int>(all.size() + g_bent.size()));
    g_count["most bones"] = std::max(g_count["most bones"], static_cast<int>(all.size() + g_bent.size()));
    return n;
}
VH_API void drawTextFont(const char* t, float x, float y, float, uint32_t, int, int) { if (!*t || !(x >= 0 && x <= 1 && y >= 0 && y <= 1)) wrong("a line of text is off the screen: '%s' %.2f %.2f", t, x, y); g_count["lines of text"]++;
    if (const char* n = strstr(t, "SILB\xC3\x93N   ")) g_told = true, g_toldAway = static_cast<float>(atof(n + 9)) * (strstr(n, "km") ? 1000 : 1); }
VH_API uint32_t hudSubtitle(const char* t, int) { note("says", "%s", t); return 1; }
VH_API BOOL vehicleHandlingSet(Vehicle v, uint32_t, float) { if (!body(v)) wrong("no such vehicle"); g_count["held cars"]++; return TRUE; }
VH_API void vehicleHandlingReset(Vehicle) { g_count["held cars"]--; }
VH_API int pedWorn(Ped, VhWornPiece* out, int) { out[0] = {1, 2}, out[1] = {3, 4}; return 2; }
VH_API BOOL phoneScreenOpen() { return g_phone; }
VH_API uint32_t phoneFocusedApp() { return 0; }
VH_API int eventSubscribe(HMODULE, const char* name, VhEventHandler to, void* ctx) { g_handlers.push_back({name, to, ctx}); return 1; }
VH_API int audioPlayAt(const wchar_t* path, Vector3, float range, float volume, BOOL) {
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES || !(range > 1) || !(volume >= 0 && volume <= 1)) return wrong("no sound %ls", path), 0;
    return g_nextSound++;
}
VH_API BOOL pedBoneTransformSet(Ped p, int bone, float x, float y, float z, float sx, float sy, float sz) {
    if (!(p == g_him) || !(std::max({std::fabs(x), std::fabs(y), std::fabs(z)}) <= 1) || !(sx >= .1f && sx <= 4) || sx != sy || sx != sz) wrong("a bone is scaled wrongly");
    if (bone == 63798) return wrong("ViceHook refuses to move SKEL_ROOT"), FALSE;
    return g_scale[bone] = sx, TRUE;
}
VH_API void pedBoneTransformClear(Ped p, int bone) { g_moves.count(p.a) ? void(g_moves.erase(p.a)) : bone ? void(g_scale.erase(bone)) : g_scale.clear(); }
VH_API BOOL pedBoneRotationSet(Ped p, int bone, float x, float y, float z) {
    const float most = std::max({std::fabs(x), std::fabs(y), std::fabs(z)});
    if (!(p == g_him) || !body(p) || !(most <= 180.1f) || (bone == 21030 && most > 80)) wrong("bone %d is turned wrongly: %.0f %.0f %.0f", bone, x, y, z);
    if ((bone == 53675 || bone == 54187 || bone == 55120 || bone == 43312) && std::fabs(y) > 1) wrong("an elbow or a knee bends sideways");
    g_bent[bone] = vec(x, y, z);
    return TRUE;
}
VH_API void pedBoneRotationClear(Ped p, int bone) { g_turns.count(p.a) ? void(g_turns.erase(p.a)) : bone ? void(g_bent.erase(bone)) : g_bent.clear(); }
VH_API uint32_t holdGameSaves(DWORD ms) { g_saves = g_time + ms / 1000.; return is("benosave") ? 0xFFFFFFFF : g_waiting; }
VH_API int64_t moneyGet(int) { return g_wallet; }
VH_API BOOL moneyAdd(int, int64_t n) { if (g_wallet + n < 0) return FALSE; g_wallet += n; g_count["money"]++; return TRUE; }
VH_API int createTextureFromPixels(const uint32_t*, int, int) { static int n = 0; return n++; }
VH_API int createTexture(const char* path) { wchar_t wide[1000]; if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1000) == 0 || GetFileAttributesW(wide) == INVALID_FILE_ATTRIBUTES) wrong("no picture %s", path); return 50; }
VH_API void drawImage(int id, float, float, float w, float, float o) {
    if (id == 50) g_face = w, g_count["face"]++;
    else if (id == 5) g_cloth = o;
    else if (id > 5) g_count["blood on the lens"]++;
    else (id ? g_grain : g_edges) = o;
}
VH_API void drawLine(float x, float y, float u, float v, float width, uint32_t) { if (!(std::max({std::fabs(x), std::fabs(y), std::fabs(u), std::fabs(v)}) <= 1.3f) || !(width > 0 && width <= .05f)) wrong("a line is drawn wrongly"); g_count["blood"]++; }
VH_API void drawRect(float x, float y, float w, float h, uint32_t c) { if (x <= 0 && y <= 0 && w >= 1 && h >= 1 && (c & 255)) g_dark = (c & 255) / 255.f, g_black = g_dark == 1; }
VH_API int audioPlay(const wchar_t* path, float volume, BOOL loop) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return wrong("no sound %ls", path), 0;
    const double length = wcsstr(path, L".mp3") ? 12 : (GetFileSize(f, nullptr) - 44) / 128000.;
    CloseHandle(f);
    std::wstring w(path);
    w = w.substr(w.find_last_of(L'\\') + 1);
    char name[64];
    snprintf(name, sizeof(name), "%ls", w.substr(0, w.size() - 4).c_str());
    g_sounds[g_nextSound] = {name, volume, g_time, length, loop != FALSE};
    if (g_csv) fprintf(g_csv, "S,%.3f,%d,%ls,%d\n", g_time, g_nextSound, w.c_str(), loop);
    return g_nextSound++;
}
VH_API int audioError(char* out, int) { return *out = 0; }
VH_API BOOL audioVolume(int id, float v) {
    if (!(v >= 0 && v <= 1)) wrong("a volume of %f", v);
    auto it = g_sounds.find(id);
    if (it != g_sounds.end()) it->second.volume = v;
    return it != g_sounds.end();
}
VH_API BOOL audioStop(int id) { if (g_csv) fprintf(g_csv, "E,%.3f,%d\n", g_time, id); return g_sounds.erase(id) != 0; }
VH_API int audioPlaying(int id) { auto it = g_sounds.find(id); return it == g_sounds.end() ? -1 : it->second.loop || g_time < it->second.start + it->second.length; }

// ElSilbon.dll is this world too: his figure is in the game, except in the scene "lost"
int g_starts, g_ends;
extern "C" __declspec(dllexport) int ElSilbon_Figure() { return 1; }
extern "C" __declspec(dllexport) void ElSilbon_Went(int well) { (well ? g_ends : g_starts)++; }
bool g_agreed, g_noAddress;  // they said yes to the performance data; there is no address for it
std::wstring g_folder;       // the plugin's
extern "C" __declspec(dllexport) int ElSilbon_Report(const char* json) {
    if (!json) return !g_noAddress;
    if (g_noAddress || !g_agreed) wrong("data is sent without %s", g_agreed ? "an address" : "a yes");
    note("sends", "%zu bytes", strlen(json)), g_count["reports"]++;
    if (FILE* f = _wfopen((g_folder + L"reports.txt").c_str(), L"ab")) fprintf(f, "%s\n", json), fclose(f);  // nights.py looks at them
    return 1;
}
VH_API int getPluginCount() { return 3; }
VH_API int getPluginInfo(int i, char* name, int cap, uint32_t* error) {
    const char* const all[] = {"ViceMenu.asi", "ElSilbon.asi", "Other \"mod\".asi"};
    return *error = 0, i < 0 || i > 2 ? -1 : snprintf(name, static_cast<size_t>(cap), "%s", all[i]);
}
VH_API float getPluginTime(int i, float* most) { return *most = 2.5f, i == 1 ? .25f : 9; }
VH_API int getGameBuildName(char* out, int cap) { return snprintf(out, static_cast<size_t>(cap), "Trial World 1.0"); }
VH_API int getLayerName(char* out, int cap) { return snprintf(out, static_cast<size_t>(cap), "larp (larp.exe; game image larp-image-0123456789abcdef0123456789abcdef.dll)"); }

namespace {

// ---- the plugin's clocks are the world's ----

HMODULE WINAPI fakeModule(const wchar_t* name) { return GetModuleHandleW(name && !wcscmp(name, L"ElSilbon.dll") ? L"ViceHook.dll" : name); }
ULONGLONG WINAPI fakeTicks() { return 1000000 + static_cast<ULONGLONG>(g_time * 1000); }
BOOL WINAPI fakeCounter(LARGE_INTEGER* v) { v->QuadPart = static_cast<LONGLONG>(g_time * 1e7) + 5000; return TRUE; }
BOOL WINAPI fakeRate(LARGE_INTEGER* v) { v->QuadPart = 10000000; return TRUE; }
SHORT WINAPI fakeKey(int) { return static_cast<SHORT>(g_shift ? -32768 : 0); }
BOOL WINAPI fakeWrite(HANDLE f, const void* text, DWORD n, DWORD* done, OVERLAPPED* o) {  // the plugin's log, with the world's time
    if (n > 23) {
        const std::string line(static_cast<const char*>(text) + 21, n - 23);
        note("log", "%s", line.c_str());
        if (!line.rfind("he is here", 0) || !line.rfind("trick: ", 0)) g_calledAt = 0;
        if (!line.rfind("they wake up", 0)) g_wokeAt = g_time;
        g_did.insert(line.substr(0, 14));
        if (!line.rfind("in the sack", 0)) g_sacked = true, g_count["snatched"]++;
        if (!line.rfind("one flies out", 0) || line.find("out of the sack") != std::string::npos) g_sacked = false;
        if (!line.rfind("he is here", 0)) g_excused = false;
        for (const char* end : {"caught: ", "sent away", "the mini is dead", "the giant falls", "he has to wait", "dawn", "called", "he sunbathes", "the player becomes", "they are themselves"}) if (!line.rfind(end, 0)) g_excused = true;
        if (line == "trick over: sack" && (!me().visible || me().frozen || me().safe || g_cam || g_cams)) wrong("the player is not free after the sack");
        if (!line.rfind("they agree to send", 0)) g_agreed = true;
        if (!line.rfind("they do not want to send", 0)) g_agreed = false;
        if (line == "trick: smack" && g_inHand) wrong("he slaps with a gun in his hand");
        if (!line.rfind("trick: ", 0)) {
            g_tricks.push_back(line.substr(7)), g_dying = false;
            if (g_tricks.back() == "sack" && within("mini")) wrong("the mini caught them");
            if (g_tricks.back() == "sack" && within("giant") && is("house")) wrong("the giant reached into the house");
        } else if (!line.rfind("trick over: ", 0)) {
            if (g_tricks.empty() || g_tricks.back() != line.substr(12)) wrong("the tricks are not nested");
            else g_tricks.pop_back();
            g_dying = false;
        } else if (line == "the giant falls") g_dying = true;
    }
    return WriteFile(f, text, n, done, o);
}
void redirect(HMODULE m) {
    char* base = reinterpret_cast<char*>(m);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) {
        auto names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk), at = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, at++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const char* n = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            void* to = !strcmp(n, "GetTickCount64") ? reinterpret_cast<void*>(fakeTicks) : !strcmp(n, "QueryPerformanceCounter") ? reinterpret_cast<void*>(fakeCounter)
                     : !strcmp(n, "QueryPerformanceFrequency") ? reinterpret_cast<void*>(fakeRate) : !strcmp(n, "GetAsyncKeyState") ? reinterpret_cast<void*>(fakeKey)
                     : !strcmp(n, "WriteFile") ? reinterpret_cast<void*>(fakeWrite) : !strcmp(n, "GetModuleHandleW") ? reinterpret_cast<void*>(fakeModule) : nullptr;
            DWORD was;
            if (to && VirtualProtect(at, 8, PAGE_READWRITE, &was)) at->u1.Function = reinterpret_cast<ULONGLONG>(to), VirtualProtect(at, 8, was, &was);
        }
    }
}

// ---- the player ----

bool rushHeard(float* side) {
    float l = -1, r = -1;
    for (auto& [id, s] : g_sounds) {
        if (s.name == "rush_l") l = s.volume;
        if (s.name == "rush_r") r = s.volume;
    }
    return *side = r - l, l >= 0 && r >= 0 && l + r > .2f;
}

double g_nextKey;
void send(int vk, bool shift = false) {
    g_shift = shift;
    if (vk == VK_F4 || vk == VK_RETURN) note("presses", vk == VK_F4 ? "F4" : "Enter");
    if (g_key) g_key(vk, 1, 0, FALSE, FALSE, FALSE, FALSE), g_key(vk, 1, 0, FALSE, FALSE, TRUE, TRUE);
}
void choose(int n) {  // line N of the menu
    static int line;
    const int lines = g_noAddress ? 5 : 6;
    g_keys.push_back(VK_F4), g_keys.insert(g_keys.end(), (n - line + lines) % lines, VK_DOWN), g_keys.push_back(VK_RETURN), line = n;
}
void call(int n) {  // line N of "call him now"
    static int line;
    choose(1);
    g_keys.insert(g_keys.end(), (n - line + 12) % 12, VK_DOWN);
    g_keys.push_back(VK_RETURN), line = n;
    g_calledAt = g_time + 3;
    note("calls", "%d", n);
}

uint64_t g_ride;  // what they drive, 0 on foot
bool g_drives;    // along the road
void goHome() {
    Body& p = me();
    getOut(p);
    setCoords(p, vec(g_home.x, g_home.y, floorUnder(up(g_home, -.4f)) + 1), 0);
    if (!g_ride) return;
    const Vector3 at = g_drives ? road(g_home.x) : p.at;
    const Entity c = addCar(g_ride, vec(at.x, at.y, land(at.x, at.y)), g_drives ? roadYaw(at.x) : 0);
    sit(p, *body(c), -1);
}

bool did(const std::string& what) { return std::any_of(g_did.begin(), g_did.end(), [&](const std::string& d) { return !d.rfind(what, 0); }); }

double g_stays;  // they stay in the car until then
bool g_hush;     // and press nothing of their own while he is at no trick

// They are him: they look at people and cars, go there, and press whatever there is
void playHim() {
    static Entity goal;
    static double again, next;
    static float fall, pitch;
    static bool pad;
    static double drives, walks;
    static const double begun = g_time;
    const float dt = static_cast<float>(kStep);
    Body& p = me();
    if (Body* c = body(p.in)) {  // he drives like anyone, and whatever else he presses there does nothing
        const Vector3 a = ahead(c->heading), at = vec(c->at.x + a.x * 9 * dt, c->at.y + a.y * 9 * dt, 0);
        if (!shoot(c->at, vec(c->at.x + a.x * 4, c->at.y + a.y * 4, c->at.z + .3f), c->e, nullptr, true) && water(at.x, at.y) < land(at.x, at.y)) c->at = vec(at.x, at.y, land(at.x, at.y) + .7f);
        else c->heading += dt;
        g_yaw = c->heading, p.pace = 9;
        for (const int vk : std::initializer_list<int>{'E', 'G', 'T', 'Q', 'R', 'X', 'F', VK_SPACE}) if (g_time > drives - 5 && g_blocked[vk] > g_time) wrong("the key %d is not the game's in a car", vk);
        if (g_time > next && g_keys.empty()) next = g_time + .7, send("EGTQRX"[static_cast<int>(rnd(0, 5.99f))]);
        if (!g_tricks.empty()) wrong("he is at his tricks in a car");
        if (g_time > drives && g_time > g_stays) getOut(p), p.at = vec(c->at.x + 2.4f, c->at.y, land(c->at.x + 2.4f, c->at.y) + 1), walks = g_time + 25, g_count["rides"]++;
        return;
    }
    if (is("be besave") && (did("the car flies") || (is("besave") && did("in the sack"))) && g_time > walks && g_tricks.empty() && !p.frozen && g_blocked['F'] < g_time)
        for (auto& [id, b] : g_bodies)
            if (b.vehicle && b.seats.empty() && !b.rolls && !b.frozen && b.upright > .7f && flat(b.at, p.at) < 7) {  // F, as ever
                drives = g_time + 6, note("does", "gets into a car");
                return sit(p, b, -1);
            }
    const Body* to = body(goal);
    if (g_time > again || !to || !to->alive || !to->visible) {
        again = g_time + rnd(1.5f, 4), goal = {};
        float best = 70;
        const bool hunts = is("bedrive") && did("in the sack") && !g_count["frames with people overhead"];  // a car with people in it
        const bool car = did("in the sack") && (!did("the car flies") || rnd(0, 1) < .45f);
        for (auto& [id, b] : g_bodies) {
            if (hunts ? !b.vehicle || b.seats.empty() || b.pace > 1 || b.rolls : !(car ? b.vehicle : b.ped) || !b.alive || !b.visible || b.e == g_me || b.on.valid() || b.model == 0xD824844D21A18524ull || b.e == g_dog) continue;
            if (const float d = flat(b.at, p.at) + rnd(0, 25); d < best) best = d, goal = b.e;
        }
        to = body(goal), pitch = rnd(0, 1) < .3f ? rnd(0, .6f) : 0;
    }
    const float look = to ? heading(eye(), to->at) : g_yaw + .5f;
    g_yaw += std::clamp(turn(look - g_yaw), -4 * dt, 4 * dt);
    g_pitch = pitch > 0 || !to ? pitch : std::atan2(to->at.z - eye().z, std::max(1.f, flat(to->at, eye())));
    if (g_time > next && g_keys.empty() && !(g_hush && g_tricks.empty())) {  // not while they are in the menu
        next = g_time + rnd(.5f, 1.8f);
        const float gap = to ? flat(to->at, p.at) : 99, dice = rnd(0, 1);
        constexpr int kAll[] = {'E', 'G', 'T', 'Q', VK_SPACE, VK_LBUTTON, 'R', 'X', 'C'}, kPad[] = {0xC4, 0xCE, 0xC7, 0xCD, 0xC5, 0xCA, 0xCB, 0xCC, 0xD2};
        int which = static_cast<int>(rnd(0, 7.99f));
        if (within("lift")) which = dice < .6f ? 2 : 5;
        else if (within("ride")) which = dice < .4f ? 0 : dice < .6f ? 5 : dice < .7f ? 2 : 4;
        else if (gap < 5 && dice < .35f) which = 5;
        else if (g_sacked && dice < .5f) which = 1;
        else if (to && to->ped && gap < 9 && dice < .8f) which = 0;
        else if (to && to->vehicle && gap < 8 && (dice < .5f || !did("the car flies"))) which = 2;
        else if (gap > 12 && dice < .5f) which = 4;
        else if (!did("an alligator f") && dice > .75f) which = 3;
        const bool ready = did("one flies out") && did("a slap") && did("an alligator f"), late = g_time > begun + 90 && !did("a weapon in hi") && !did("the game gives");
        if (g_tricks.empty() && (late || (ready && rnd(0, 1) < (g_inHand ? .15f : .25f)))) which = 8;  // a gun, another one, or away with it
        if (to && gap < (to->ped ? 3 : 4.2f) && (did("in the sack") || g_clock > 14) && !did("a slap")) which = 5;
        if (is("bedrive") && to && gap < 8 && !to->seats.empty() && !g_count["frames with people overhead"] && !within("ride")) which = 2;
        if (kAll[which] == 'G') g_holds = g_time + (dice < .5f ? 2.5 : 0);
        pad = rnd(0, 1) < .3f;
        if (!pad && kAll[which] == VK_LBUTTON) g_clicks = g_time + .1;
        else send(pad ? kPad[which] : kAll[which]);
    }
    if (const auto a = g_arms.find(g_inHand); a != g_arms.end() && g_mouse < g_time && g_tricks.empty() && std::fmod(g_time, .2) < kStep) {  // the game shoots, and loads
        auto& [rounds, all] = a->second;
        if (all < 1) wrong("he has run out");
        else rounds--, all--, g_count["shots as him"]++;
        if (rounds < 1) rounds = std::min(12, all);
    }
    if (p.frozen || p.on.valid()) return void(fall = 0);
    if (!p.solid) wrong("the player falls through the ground");
    const Vector3 a = ahead(g_yaw), way = vec(p.at.x + a.x * 3.6f * p.rate * dt, p.at.y + a.y * 3.6f * p.rate * dt, p.at.z);
    if (!shoot(p.at, vec(p.at.x + a.x, p.at.y + a.y, p.at.z), g_me, nullptr, true) && water(way.x, way.y) < land(way.x, way.y)) p.at.x = way.x, p.at.y = way.y, p.heading = g_yaw;
    const float floor = floorUnder(p.at, -.4f) + 1;
    if (p.at.z > floor + .05f) fall += 9.8f * dt, p.at.z = std::max(floor, p.at.z - fall * dt);
    else p.at.z = floor, fall = 0;
    p.rate = 1;
}

void play() {
    if (plays()) return playHim();
    static float target, speed, walk = .7f, off, fall, high;
    static double lookAgain, heardAt = -1, shotAt, since, threw, afoot, phoneFrom;
    static std::string doing;
    static int bumps;
    const float dt = static_cast<float>(kStep);
    Body& p = me();
    const Body* him = body(g_him);
    const std::string now = g_tricks.empty() ? "" : g_tricks.back();
    if (now != doing) doing = now, since = g_time, bumps += now == "bumper";
    g_shot = g_backs = false;
    if (is("escape") && within("escape") && std::fmod(g_time, .12) < kStep) send('E');
    if (p.frozen) return void(speed = fall = 0);

    const bool careful = !is("idle dog pause key swim lost menu stuck walks");
    float side, rate = 2.2f;
    const bool rush = rushHeard(&side), sees = him && visibleParts(*him) > 3;
    const float gap = him ? flat(him->at, p.at) : 1e9f;
    const auto aim = [&](float h, float beside, double every) {  // H: over his feet, for one of size 1
        const float size = hisSize(), d = std::max(.1f, flat(eye(), him->at));
        target = heading(eye(), him->at) - std::atan(beside * size / d), rate = 5;
        g_pitch = std::atan2(him->at.z - rootOf(size) + h * size - eye().z, d);
        if (std::fabs(turn(target - g_yaw)) < .08f / d && g_time > shotAt) g_shot = true, shotAt = g_time + every, g_count["shots"]++;
    };
    if (!rush) heardAt = -1;
    else if (heardAt < 0) heardAt = g_time;
    if (careful) {
        if (sees && is("shooter shots mini giant hat arm")) aim(is("hat") ? 2.25f : 1.35f, is("arm") ? .32f : 0, is("giant") ? .1 : .5);
        else if (sees && (g_edges > .1f || is("photo"))) target = heading(eye(), him->at), rate = 4;               // there he is: keep looking
        else if (rush && g_time > heardAt + .45) target = g_yaw + (side > 0 ? -1.f : 1.f) * 1.4f, rate = 4.6f;  // turn to the louder ear
        else if (g_time > lookAgain) target = g_yaw + rnd(-2.6f, 2.6f), lookAgain = g_time + rnd(2, 6), g_pitch = -.08f;
        if (g_drives && g_inCar && !rush) target = heading(p.at, road(p.at.x + 25)) + (now == "back seat" && std::fmod(g_time - since, 14) > 11 ? kPi : 0);
        g_yaw += std::clamp(turn(target - g_yaw), -rate * dt, rate * dt);
    }

    if (is("photo")) {
        if (!g_phone && sees && gap < 45 && g_time > phoneFrom && g_tricks.empty()) {
            g_phone = true, phoneFrom = g_time + 14;
            char json[80];
            snprintf(json, sizeof(json), "{\"focused\":%d,\"home\":true}", static_cast<int>(joaat("camera")));
            for (const Handler& h : g_handlers) if (h.name == "phone_select") h.to("phone_select", json, h.ctx);
        } else if (g_phone && g_time > phoneFrom) g_phone = false, phoneFrom = g_time + 40;
    }
    if (is("fire") && sees && gap < 35 && g_time > threw + 60) threw = g_time, g_fires.push_back({him->at, g_time + 4}), note("does", "sets fire to him");
    if (is("grenade")) {
        if (Body* s = body(g_shell)) {
            if (g_time > g_boomAt) g_bodies.erase(s->e.a), g_shell = {};
        } else if (sees && gap < 28 && gap > 8 && g_time > threw + 45) {
            threw = g_time, g_boomAt = g_time + 3.5;
            g_shell = add(20, up(p.at, .6f), false);
            Body& n = g_bodies[g_shell.a];
            n.way = vec(him->at.x - n.at.x, him->at.y - n.at.y, him->at.z - n.at.z + 4.9f), n.rolls = true;
            note("does", "throws a grenade, %.0f m", gap);
        }
    }

    Body* c = body(p.in);
    if (c && (p.seat != -1 || sortOf(c->model).boat)) speed = 0;  // taken along
    else if (c && now == "bumper" && g_time > since + 3) {
        if (bumps % 4 == 1) g_backs = true;
        else if (bumps % 4 == 2 && sees) aim(1.3f, 0, .3);
        else if (bumps % 4 == 3) getOut(p), p.at = vec(c->at.x + 2.4f, c->at.y, land(c->at.x + 2.4f, c->at.y) + 1);
    } else if (c && is("heli")) {
        if (g_time < c->pushed + .3) high = c->at.z - .7f - land(c->at.x, c->at.y);
        else c->rolls = false, high += std::clamp((std::fmod(g_time, 70) < 25 ? 0 : 6) - high, -2 * dt, 2.5f * dt), c->at.z = land(c->at.x, c->at.y) + .7f + high;
    } else if (c && c->rolls) {
        speed = 0, off = c->at.y - road(c->at.x).y;
        g_count["highest car, dm"] = std::max(g_count["highest car, dm"], static_cast<int>((c->at.z - .7f - land(c->at.x, c->at.y)) * 10));
    } else if (c && g_drives) {
        speed += std::clamp((g_time < c->pushed + 6 ? 0 : 24) - speed, -5 * dt, 4 * dt);
        if (is("swerve") && now == "car roof") off = 6 * std::sin(1.7f * static_cast<float>(g_time - since));
        else off -= std::clamp(off, -3 * dt, 3 * dt) * (speed > 1);  // back to the road
        const Vector3 r = road(c->at.x + speed * dt / std::sqrt(1 + std::pow(60 / 140.f * std::cos(c->at.x / 140), 2.f))), to = vec(r.x, r.y + off, land(r.x, r.y + off) + .7f);
        if (flat(to, c->at) > .03f) c->heading = heading(c->at, to);
        c->at = to, c->pace = speed;
        for (auto& [id, b] : g_bodies)  // what stands at the roadside goes along
            if (b.model == 2 && !b.kept && !b.rolls && b.seats.empty() && b.at.x < p.at.x - 170) b.at = road(p.at.x + 190 + static_cast<float>(id % 7) * 9), b.at = vec(b.at.x, b.at.y - 5, land(b.at.x, b.at.y - 5) + .7f), b.heading = roadYaw(b.at.x);
    } else if (!c) {
        const bool flees = is("giant") && him && him->visible && gap < 70;
        if (is("runner walks") || flees) {
            if (flees) walk = heading(him->at, p.at) + off;
            else if (g_time > lookAgain - .02) walk += rnd(-.4f, .4f);
            if (!careful && g_time > lookAgain) lookAgain = g_time + rnd(2, 6);
            const Vector3 a = ahead(walk), to = vec(p.at.x + a.x * 5 * dt, p.at.y + a.y * 5 * dt, p.at.z);
            if (!shoot(p.at, vec(p.at.x + a.x, p.at.y + a.y, p.at.z), g_me, nullptr, true) && water(to.x, to.y) < land(to.x, to.y)) p.at.x = to.x, p.at.y = to.y;
            else (flees ? off : walk) += 1;
        }
        if (p.at.z > 150 && g_time > g_wokeAt + 6) p.at.x += 4 * dt;  // off the skyscraper
        const float floor = floorUnder(p.at, -.4f) + 1;
        if (p.at.z > floor + .05f) {
            if (!fall && p.at.z - floor > 3 && p.at.z < 150) wrong("the player falls %.0f m", p.at.z - floor);
            fall += 9.8f * dt, p.at.z = std::max(floor, p.at.z - fall * dt);
            if (p.at.z == floor && fall > 14 && !p.safe) wrong("the fall kills the player");
        } else p.at.z = floor, fall = 0;
        afoot = afoot ? afoot : g_time;
    }
    if (c || !g_ride) afoot = 0;
    if (!within("sack") && ((g_wokeAt && g_time > g_wokeAt + 30) || (afoot && g_time > afoot + 45))) {
        if (!c && p.safe) wrong("a fall never hurts again");
        g_wokeAt = afoot = 0, off = 0, goHome();
    }
}

// ---- everything else that moves ----

void drive(Body& d) {
    Body* v = body(d.in);
    if (!v || v->rolls || v->frozen || v->on.valid() || !d.alive) return;
    const float dt = static_cast<float>(kStep);
    if (d.task == kWanders) {
        const Vector3 r = road(v->at.x + 11 * dt);
        const float y = v->at.y + std::clamp(r.y - v->at.y, -11 * dt, 11 * dt);  // on to the road first
        v->heading = roadYaw(r.x), v->at = vec(r.x, y, land(r.x, y) + .7f), v->pace = 13;
    } else if (d.task == kDrives) {
        const float gap = flat(v->at, d.goal);
        v->pace += std::clamp((gap < 3 ? 0 : std::min(d.want, gap * 1.2f)) - v->pace, -9 * dt, 5 * dt);
        float to = heading(v->at, d.goal);
        for (const float a : {0.f, .4f, -.4f, .9f, -.9f, 1.5f, -1.5f, 2.2f}) {
            const Vector3 way = ahead(to + a);
            VhRayHit hit{};
            if (shoot(v->at, vec(v->at.x + way.x * 6, v->at.y + way.y * 6, v->at.z + .2f), v->e, &hit, true) && !(hit.entity == g_me) && !(hit.entity == g_car)) continue;
            to += a;
            break;
        }
        v->heading += std::clamp(turn(to - v->heading), -2.5f * dt, 2.5f * dt);
        const Vector3 way = ahead(v->heading);
        v->at.x += way.x * v->pace * dt, v->at.y += way.y * v->pace * dt, v->at.z = land(v->at.x, v->at.y) + .7f;
    }
}

void move() {
    const float dt = static_cast<float>(kStep);
    for (auto& [id, b] : g_bodies) {
        if (b.frozen || !b.rolls) b.aloft = g_time;
        if (b.in.valid() || b.on.valid() || b.frozen || b.e == g_him) continue;
        if (b.rolls && !(b.e == g_me)) roll(b);
        else if (b.task == kFlees && g_time < b.until) {
            const Body* foe = body(b.foe);
            const Vector3 way = ahead(foe ? heading(foe->at, b.at) : 0), to = vec(b.at.x + way.x * 4 * dt, b.at.y + way.y * 4 * dt, 0);
            if (!shoot(b.at, vec(b.at.x + way.x, b.at.y + way.y, b.at.z), b.e, nullptr, true)) b.at = vec(to.x, to.y, land(to.x, to.y) + 1);
        }
    }
    for (auto& [id, b] : g_bodies) if (b.in.valid() && b.task) drive(b);
}
void rideAlong() {  // who sits in something, and what hangs on something
    for (auto& [id, b] : g_bodies) {
        if (const Body* v = body(b.in)) b.at = up(v->at, .3f), b.heading = v->heading;
        else if (const Body* o = body(b.on)) {
            const Vector3 f = ahead(o->heading);
            b.at = vec(o->at.x + f.y * b.off.x + f.x * b.off.y, o->at.y - f.x * b.off.x + f.y * b.off.y, o->at.z + b.off.z), b.heading = o->heading;
        }
    }
}

// ---- he, as the game walks him ----

void walkHim() {
    Body* h = body(g_him);
    const float dt = static_cast<float>(kStep);
    if (plays()) return;
    if (!h || h->frozen || h->in.valid() || h->on.valid()) return h ? void(h->pace = 0) : void();
    if (!h->solid) wrong("he falls through the ground");
    constexpr float kSpeed[] = {0, 1.4f, 3.4f, 6.2f};
    const float gap = flat(h->at, me().at), want = g_scene == "ghost" || gap < .9f ? 0 : kSpeed[h->gait] * h->rate;
    h->pace += std::clamp(want - h->pace, -20 * dt, 9 * dt);
    const float to = heading(h->at, me().at);
    for (const float a : {0.f, .3f, -.3f, .7f, -.7f, 1.2f, -1.2f, 1.7f, -1.7f, 2.4f}) {
        const Vector3 way = ahead(to + a), chest = up(h->at, -.2f);
        VhRayHit hit{};
        if (shoot(chest, vec(chest.x + way.x * 1.1f, chest.y + way.y * 1.1f, chest.z), g_him, &hit, true) && !(hit.entity == g_me)) continue;
        h->at.x += way.x * h->pace * dt, h->at.y += way.y * h->pace * dt, h->heading = to + a;
        break;
    }
    h->at.z = land(h->at.x, h->at.y) + 1;
    h->rate = 1;  // for one frame, as in GTA V
}

// ---- what must hold in every frame ----

void lookPlayed() {
    static double since, bare;
    static Entity who;
    const Body &h = me(), *own = body(g_own);
    if (g_time > bare + .5 || !(std::exchange(who, g_me) == g_me)) since = g_time;  // they are him from now on
    bare = g_time, g_excused = true, g_goneSince = 0;
    if (g_marker) wrong("the player is marked on the map");
    if (g_told) wrong("the screen says how far they are from themselves");
    if (g_time < since + .6 || g_state || g_black) return void(g_black = false);
    g_black = false;
    if (!own || own->visible || !own->frozen || own->solid || !own->safe || flat(own->at, h.at) > 60) wrong("their own character is not out of the way: %.0f m from him at %.0f %.0f", own ? flat(own->at, h.at) : -1, h.at.x, h.at.y);
    if (!is("benosave") && (g_saves < g_time || g_menuSaves < g_time)) wrong("the game could save while they are him");
    if (!h.safe || !h.visible || (h.solid == h.frozen && !h.on.valid() && !h.in.valid())) wrong("he can be hurt, or is not there");
    if (h.in.valid() && g_scale.count(56200) && std::fabs(g_scale[56200] - .74f) > .01f) wrong("he does not fit into the car");
    static double hands, click;  // since when that has not been as it should
    hands = g_inHand && !g_tricks.empty() && !within("whistle") ? hands ? hands : g_time : 0;
    if (hands && g_time > hands + .1) wrong("he is at his tricks with a gun in his hand"), hands = 0;
    const bool free = g_mouse < g_time && g_blocked['R'] < g_time;  // the clicks and R are the game's
    click = !h.in.valid() && (free || g_time > g_giving) && free != (g_inHand && g_tricks.empty()) ? click ? click : g_time : 0;
    if (click && g_time > click + .1) wrong(free ? "a click is the game's, and he has no gun" : "he has a gun, and cannot shoot"), click = 0;
    static double air;
    air = within("leap") || h.on.valid() || h.in.valid() || !h.frozen || shoot(h.at, vec(h.at.x, h.at.y, h.at.z - 1.9f), g_me, nullptr, true) ? 0 : air ? air : g_time;
    if (air && g_time > air + .6) wrong("he stands in the air, %.1f m up", h.at.z - 1 - floorUnder(h.at)), air = 0;
    g_count["frames played"]++;
}

void look() {
    static Body was;
    static bool had;
    static double blackSince, airSince, glides;
    if (plays() || (is("beswap") && g_mission)) return had = false, blackSince = airSince = glides = 0, plays() ? lookPlayed() : void();
    const Body* him = body(g_him);
    const bool dark = g_black || g_wasBlack || g_state, rides = him && (him->in.valid() || him->on.valid());
    static int shown;  // how much of him the last picture had
    const int parts = him ? visibleParts(*him) : 0, before = std::exchange(shown, parts);
    const float moved = him && had ? flat(him->at, was.at) : 0, most = static_cast<float>((rides || within("car roof") || within("helicopter") ? 75 : 36) * kStep);
    if (had && was.visible && !dark && flat(was.at, me().at) < 480 && (!him || !him->visible || moved > most)) {
        const int still = std::min(before, visibleParts(was));  // seen a moment ago, and they still look there
        if (still > (flat(was.at, me().at) < 75 ? 2 : 4)) wrong("he %s in plain view, %.0f m from the player, %d of 15 seen, from %.1f %.1f %.1f to %.1f %.1f %.1f", him && him->visible ? "jumped" : "went", flat(was.at, me().at), still, was.at.x, was.at.y, was.at.z, him ? him->at.x : 0, him ? him->at.y : 0, him ? him->at.z : 0);
    }
    if (him && parts > 2 && !dark && !(had && was.visible && moved <= most) && flat(him->at, me().at) < 105) wrong("he appeared in plain view, %.0f m from the player, %d of 15 seen", flat(him->at, me().at), parts);
    if (him && him->visible && !rides) {
        const bool fresh = !had || !was.visible, walks = !him->frozen, lifted = within("toss") || within("hurl") || within("helicopter") || within("car roof") || g_dying;
        const float size = hisSize(), feet = him->at.z - rootOf(size), wade = water(him->at.x, him->at.y) - (size > 2 ? .9f * size : 1.3f), floor_ = land(him->at.x, him->at.y), over = wade > floor_ && std::fabs(feet - wade) < std::fabs(feet - floor_) ? feet - wade : feet - floor_, slack = walks || fresh ? .1f : .6f * std::max(1.f, size);
        bool on = over < slack && over > (size > 2 ? -.8f * size : -slack), in = false;  // a giant who stoops sinks into the ground, and his bones do not
        for (const Box& b : g_boxes) {
            if (him->at.x < b.x0 || him->at.x > b.x1 || him->at.y < b.y0 || him->at.y > b.y1) continue;
            on |= std::fabs(feet - b.z1) < .6f, in |= him->at.z > b.z0 && him->at.z < b.z1;
        }
        airSince = on || lifted || flat(him->at, me().at) < 8 || flat(him->at, g_loaded) > 230 ? 0 : airSince ? airSince : g_time;
        if ((walks && !on) || (airSince && g_time > airSince + 2)) wrong("he is in the air, %.1f m over the ground", over), airSince = 0;
        if (in && walks && flat(him->at, was.at) > .01f) wrong("the game walks him in a wall at %.1f %.1f", him->at.x, him->at.y);
        if (in) g_count["frames in walls"]++;
        if (fresh && water(him->at.x, him->at.y) > feet + (size > 2 ? .9f * size + .2f : 1.5f)) wrong("he comes up in deep water");
        if (!him->safe || him->solid == him->frozen) wrong("he can be hurt, or pushed, or he falls");
        const bool crawls = g_bent.count(55120) && std::fabs(g_bent[55120].z) > 20, stoops = within("giant") && std::fabs(g_bent[11569].z) > .3, may = crawls || lifted || stoops || within("bumper") || within("roofs") || (within("mini") && moved > 10 * kStep);
        glides = him->frozen && was.frozen && !fresh && moved > .01f && !him->clip && !may && !dark ? glides + kStep : 0;
        if (glides > .15) wrong("he glides without his clip"), glides = 0;
        static double spare;  // half a radian in a second, and a tenth of a second of that at once when a load held the script up
        spare = std::min(.05, spare + .5 * kStep);
        if (within("giant") && !lifted && !fresh && !within("sack") && (spare -= std::fabs(turn(him->heading - was.heading))) < 0) wrong("the giant turns fast");
        if (is("xmas") && !dark && (g_scale[63320] != 4 || g_scale[60761] != .1f)) wrong("he is not dressed for Christmas");
        g_count[walks ? "frames walked" : him->clip ? "frames as a ghost" : "frames standing"]++;
    } else if (!rides && !g_bent.empty() && had && !was.visible) wrong("his bones stay turned");
    static double unmarked;
    const float away = him ? flat(him->at, me().at) : 0;
    const bool about = him && him->visible && had && was.visible;
    unmarked = about && !is("benever") && !(g_marker && g_marked == him->e) ? unmarked ? unmarked : g_time : 0;
    if (unmarked && g_time > unmarked + .5) wrong("he is not on the map, %.0f m away", away), unmarked = 0;
    static Vector3 stood;
    const bool taken = flat(std::exchange(stood, me().at), me().at) > 3;  // the player is somewhere else at once
    if (about && !dark && !g_dark && !taken && moved <= most && (!g_told || std::fabs(g_toldAway - away) > std::max(4.f, away * .06f))) wrong("the screen says he is %.0f m away, and he is %.0f", g_told ? g_toldAway : -1, away);
    g_told = false;
    g_goneSince = g_excused || g_marker || within("sack") || g_state || g_mission ? 0 : g_goneSince ? g_goneSince : g_time;  // he never just goes
    if (g_goneSince && g_time > g_goneSince + 12) wrong("he is gone, and nobody knows why"), g_excused = true;
    if (him && him->visible) g_count["farthest, m"] = std::max(g_count["farthest, m"], static_cast<int>(away));
    if (g_black) blackSince = blackSince ? blackSince : g_time;
    else blackSince = 0;
    if (blackSince && g_time - blackSince > 90) wrong("black for too long"), blackSince = g_time;
    if (g_black && blackSince && g_time > blackSince + 1.5 && g_saves < g_time) wrong("the game could save in the sack");
    if (g_calledAt && g_time > g_calledAt + 70) wrong("a call brings nobody"), g_calledAt = 0;
    had = him != nullptr;
    if (him) was = *him;
}

void tick() {
    if (g_becomes.valid()) g_me = std::exchange(g_becomes, Entity{});
    if (g_waiting && g_saves <= g_time) {  // nobody holds it any more
        if (!(g_me == g_own)) wrong("a save is made while they are him");
        g_waiting = 0, g_saveUntil = g_time + 3, g_count["saves"]++;
    }
    play(), move(), rideAlong(), walkHim(), rideAlong();
    if (flat(me().at, g_loaded) > 100) g_loaded = me().at;  // the land loads along the way
    g_wasBlack = g_black, g_black = false, g_dark = g_edges = g_grain = g_face = g_cloth = 0;
    if (!g_keys.empty() && g_time > g_nextKey && g_time > g_giving) send(g_keys[0]), g_keys.erase(g_keys.begin()), g_nextKey = g_time + .08;
    for (g_running = 0; g_running < g_scripts.size(); g_running++)
        if (g_time >= g_scripts[g_running].wake) SwitchToFiber(g_scripts[g_running].fiber);
    rideAlong(), look();
    if (g_csv) {
        const Body* h = body(g_him);
        const bool shown = h && h->visible;
        fprintf(g_csv, "F,%.3f,%.4f,%.3f,%.3f,%.3f,%.4f,%.4f,%d,%d,%.3f,%.3f,%.3f,%.3f,%.2f,%d,%.3f,%.3f,%.3f,%.3f", g_time, g_clock, me().at.x, me().at.y, me().at.z, g_yaw, g_pitch, g_inCar, shown,
                shown ? h->at.x : 0, shown ? h->at.y : 0, shown ? h->at.z : 0, shown ? h->heading : 0, g_bent.count(21030) ? g_bent[21030].z : 0.f, shown && (h->clip || !h->frozen), g_dark, g_edges, g_grain, g_face);
        for (auto& [id, s] : g_sounds) fprintf(g_csv, ",%d:%.3f", id, s.volume);
        if (const Body* c = body(g_car)) fprintf(g_csv, "\nC,%.3f,%.3f,%.3f,%.3f", g_time, c->at.x, c->at.y, c->at.z);
        if (!g_bent.empty()) fprintf(g_csv, "\nB,%.3f", g_time);
        for (auto& [bone, v] : g_bent) fprintf(g_csv, ",%d:%.2f:%.2f:%.2f", bone, v.x, v.y, v.z);
        if (g_shot) fprintf(g_csv, "\nP,%.3f", g_time);
        fprintf(g_csv, "\n");
    }
    g_time += kStep;
    g_clock += kStep / kHour;
    if (g_clock >= 24) g_clock -= 24;
}

// What they call from the menu, one after the other
struct Plan { const char* scenes; std::vector<int> calls; double every; };
const Plan kPlans[] = {
    {"calls walks shots", {0, 1, 2, 3, 7, 8, 9, 10, 11}, 100}, {"town", {4, 3, 9, 10, 7, 8, 5, 4}, 90}, {"trips swerve", {6, 5, 1, 2, 3, 0, 5, 6}, 110}, {"mini", {1, 1, 1}, 110}, {"giant", {2, 2}, 260}, {"house", {2, 2}, 150}, {"bumper", {0, 0, 0, 0, 0, 0, 0, 0}, 80}};

}  // namespace

extern "C" __declspec(dllexport) int world_run(int count, wchar_t** words) {
    if (count < 4) return printf("world ElSilbon.asi <scene> <seed> [frames.csv]\n"), 2;
    const int seed = _wtoi(words[3]);
    for (const wchar_t* c = words[2]; *c; c++) g_scene += static_cast<char>(*c);
    g_random.seed(static_cast<unsigned>(seed) * 7919);
    g_refuses = seed % 4 == 3, g_noGuns = seed % 5 == 4, g_noAddress = seed % 3 == 0 && !is("share");
    g_time = seed * 13.7;  // another start for the plugin's own dice
    const double start = g_time;
    if (count > 4) g_csv = _wfopen(words[4], L"w");
    setvbuf(stdout, nullptr, _IOFBF, 1 << 16);

    const Plan* plan = nullptr;
    for (const Plan& p : kPlans) if (is(p.scenes)) plan = &p;
    const bool as = is("be bedrive besave beswap bedie bereload benever benosave");  // they are him, by day
    const bool day = plan || as || is("key five beach"), streets = is("city town parked bumper bus bike") || (as && !is("bedrive")), inside = is("room house");
    g_atOnce = seed % 2 != 0;
    g_flat = inside, g_deep = is("swim"), g_drives = is("driver trips swerve");
    g_ride = is("bike") ? 4 : is("bus") ? 5 : is("heli") ? 3 : g_drives || is("parked bumper") ? 2 : 0;
    g_home = streets ? vec(-1, 31, 0) : is("beach") ? vec(2130, 780, 0) : g_drives ? vec(0, 0, 0) : vec(30, 20, 0);
    g_home.z = is("roof") ? 23 : land(g_home.x, g_home.y) + 1;
    g_me = g_own = add(1, g_home, true);
    if (streets)
        for (int i = -7; i < 8; i++)
            for (int j = -7; j < 8; j++) {
                const float x = i * 46.f + 8, y = j * 46.f + 40;
                g_boxes.push_back({x, y, 0, x + 28, y + 28, is("town") ? land(x + 14, y + 14) + rnd(6, 12) : 10 + rnd(6, 40)});
                g_boxes.push_back({x - 4, y + 5, 0, x - 3.6f, y + 5.4f, 16});  // a lamp post
            }
    else if (inside) {
        for (const Box& b : {Box{20, 10, 9, 20.2f, 32, 13}, {44, 10, 9, 44.2f, 32, 13}, {20, 10, 9, 44, 10.2f, 13}, {20, 32, 9, 44, 32.2f, 13}, {20, 10, 12.8f, 44, 32, 13.2f}, {33, 10, 9, 33.2f, 24, 13}}) g_boxes.push_back(b);
    } else if (is("roof")) g_boxes.push_back({25, 15, 0, 35, 25, 22});
    else if (!g_deep && !g_drives && !is("beach"))
        for (int i = 0; i < 260; i++) {  // trees
            const float x = rnd(-350, 350), y = rnd(-350, 350);
            if (flat(vec(x, y, 0), me().at) > 3 && std::fabs(y - road(x).y) > 6) g_boxes.push_back({x - .3f, y - .3f, 0, x + .3f, y + .3f, 25});
        }
    for (const Vector3& t : {vec(.7f, -903.1f, 183.5f), vec(-14.8f, -929.2f, 184.75f), vec(-9.6f, -940.9f, 193.4f)}) g_boxes.push_back({t.x - 5, t.y - 5, 0, t.x + 5, t.y + 5, t.z});  // skyscrapers
    const auto park = [](uint64_t model, float x, float y, float yaw) { addCar(model, vec(x, y, land(x, y)), yaw); };
    for (int i = 0; i < 16 && !g_deep; i++) {
        const float s = (g_drives ? 30 : -190) + i * (g_drives ? 21.f : 25.f);
        if (streets) park(2, (i % 4 - 2) * 46 + 39.f, (i / 4 - 2) * 46 + rnd(2, 36), 0);
        else if (!inside || std::fabs(s - 32) > 20) park(2, s, road(s).y - 5, roadYaw(s));
    }
    for (int i = 0; i < 12 && streets; i++) { const float x = static_cast<float>(i % 4 - 2) * 46 + 45, y = static_cast<float>(i / 4 - 1) * 46 + rnd(-10, 30); add(10, vec(x, y, land(x, y) + 1), true); }  // people
    for (int i = 0; i < 40 && (as || is("benight")); i++) {
        const float x = rnd(-90, 90), y = rnd(-90, 90);
        if (floorUnder(vec(x, y, 60)) == land(x, y)) add(10, vec(x, y, land(x, y) + 1), true);
    }
    for (int i = 0; i < 8 && is("bedrive"); i++) {  // traffic
        const Vector3 at = road(-160 + i * 41.f);
        const Entity c = addCar(i % 4 == 3 ? 5 : 2, vec(at.x, at.y, land(at.x, at.y)), roadYaw(at.x)), d = add(10, at, true);
        sit(*body(d), *body(c), -1), body(d)->task = kWanders;
    }
    for (int i = 0; i < 4 && is("bedrive"); i++) {  // and some who wait at the roadside
        const Entity c = addCar(2, vec(18 + i * 9.f, 34, land(18 + i * 9.f, 34)), 0);
        for (int seat = -1; seat < i % 3; seat++) sit(*body(add(10, vec(0, 0, 0), true)), *body(c), seat);
    }
    if (is("police five")) {
        for (int i = 0; i < 5; i++) { const Vector3 a = ahead(i * 1.3f); add(kCops[i], vec(30 + a.x * 13, 20 + a.y * 13, land(30 + a.x * 13, 20 + a.y * 13) + 1), true); }
        park(6, 22, 4, 0), park(6, 46, 30, 1), park(6, 16, 34, 2);
    }
    if (g_ride) goHome();
    g_loaded = me().at, g_loadedAt = g_time - 10;
    if (day) g_clock = 13;
    if (is("rain")) g_rain = .6f;
    if (g_scene == "lost") g_loadTime = 1e9f, g_loadedAt = g_time - 2e9;  // where they are is loaded; nowhere else ever will be

    g_folder = words[1], g_folder = g_folder.substr(0, g_folder.find_last_of(L"\\/") + 1);
    HMODULE plugin = LoadLibraryW(words[1]);
    if (!plugin) return printf("%ls did not load (%lu)\n", words[1], GetLastError()), 2;
    redirect(plugin);
    g_runner = ConvertThreadToFiber(nullptr);
    for (size_t i = 0; i < g_scripts.size(); i++) g_scripts[i].fiber = CreateFiber(1 << 20, fiberMain, reinterpret_cast<void*>(i));

    const std::wstring live = g_folder + L"now.txt";
    ULONGLONG told = 0;
    const double nights = plan ? plan->calls.size() * plan->every + 20 : is("key five") ? 200 : is("beach") ? 160 : is("be bedrive") ? 200 : as ? 160 : 8.2 * kHour;
    double nextKey = start + 12;
    size_t calls = 0;
    for (int keys = 0; g_time < start + nights || ((within("sack") || (g_wokeAt && g_time < g_wokeAt + 14)) && g_time < start + nights + 80);) {
        const double t = g_time - start;
        if (GetTickCount64() > told + 250) {  // for whoever watches from outside
            told = GetTickCount64();
            if (FILE* f = _wfopen(live.c_str(), L"w")) fprintf(f, "%.4f;%s;%d", t / nights, !g_tricks.empty() ? g_tricks.back().c_str() : body(g_him) && body(g_him)->visible ? "hunt" : "-", g_wrong), fclose(f);
        }
        if (plan) {
            const double due = 8 + calls * plan->every;
            if (calls && t > due - 3 && t < due - 3 + kStep) send(VK_DELETE, true);  // away with him, whatever he is at
            if (t > due && calls < plan->calls.size() && !within("sack")) call(plan->calls[(calls + seed - 1) % plan->calls.size()]), calls++;
            if (t > nights - 3 && t < nights - 3 + kStep) send(VK_DELETE, true);
        }
        const auto at = [&](double s) { return t >= s && t < s + kStep; };
        if (as && at(8)) choose(0);
        if (is("benosave benever") && at(14)) choose(0);
        if (as && !is("beswap bereload") && at(nights - 48)) choose(0);
        if (is("be") && at(30)) send(VK_DELETE);
        if (is("be") && seed % 2 && at(nights - 75)) g_stays = start + nights - 30;  // they become themselves again in a car, should they be in one
        if (is("be") && at(20)) g_stars = 4;
        if (is("benight") && (at(200) || at(280) || at(520) || (t > 560 && plays() && std::fmod(t, 10.) < kStep))) choose(0);
        if (is("besave") && (at(35) || at(70))) g_waiting |= t < 50 ? 4 : 1;
        if (is("beswap") && at(60)) g_waiting = 4, g_mission = true, g_me = add(0xFBF1DAE41545B75Dull, vec(me().at.x, me().at.y, floorUnder(me().at) + 1), true), g_becomes = {};
        if (is("beswap") && at(90)) g_mission = false;
        if (is("bedie") && at(50) && plays()) me().alive = false, g_state = VH_STATE_DEAD;
        if (is("bedie") && at(54) && plays()) {
            const Entity e = add(kFigures[0].model, g_home, true);
            g_bodies[e.a].made = true, g_him = g_me = e, g_scale.clear(), g_bent.clear(), g_state = 0, g_arms.clear(), g_inHand = 0, g_giving = g_time + .1;
        }
        if (is("bedrive"))
            for (auto& [id, b] : g_bodies) if (b.vehicle && !b.kept && !b.rolls && !b.seats.empty() && b.at.x > me().at.x + 160) b.at.x -= 320, b.at.z = land(b.at.x, b.at.y) + .7f;
        static double steps;
        if (is("be bedrive") && t > 80 && did("in the sack") && !did("a slap") && g_time > steps && plays() && g_tricks.empty()) {  // somebody in his way
            const Vector3 a = ahead(g_yaw);
            steps = g_time + 5;
            add(10, vec(me().at.x + a.x * 1.5f, me().at.y + a.y * 1.5f, me().at.z), true), g_clicks = g_time + .1;
        }
        static double stops, still;
        g_hush = is("bedrive") && t > 50 && !g_count["frames with people overhead"] && g_time > stops && plays() && !me().in.valid();
        still = g_hush && g_tricks.empty() ? still ? still : g_time : 0;
        if (still && g_time > still + .3) {  // a car with people in it stops before him
            const Vector3 a = ahead(g_yaw), spot = vec(me().at.x + a.x * 6, me().at.y + a.y * 6, 0);
            const Entity c = addCar(2, vec(spot.x, spot.y, land(spot.x, spot.y)), 0);
            for (int seat = -1; seat < 1; seat++) sit(*body(add(10, spot, true)), *body(c), seat);
            send('T'), stops = g_time + 12;
        }
        if (is("five")) g_stars = t > 15 && t < 110 ? 5 : 0;
        if (g_scene == "dog") {
            if (t > 70 && t < 260 && !g_dog.valid()) g_dog = add(0x696AD784718503C1ull, vec(33, 24, land(33, 24) + 1), true);
            if (t > 260 && g_dog.valid()) g_bodies.erase(g_dog.a), g_dog = {};
        }
        if (is("share") && (at(8) || at(300) || at(380))) choose(5), g_keys.insert(g_keys.end(), {VK_RETURN, VK_BACK, VK_BACK});  // yes, no, yes
        if (is("share") && ++keys % 50 == 0) g_time += .05 - kStep;  // a slow picture now and then
        if (g_scene == "mission") g_mission = std::fmod(t, 160) > 110;
        if (g_scene == "stuck") g_state = VH_STATE_CUTSCENE;  // a bit that is never off
        if (g_scene == "menu") g_state = std::fmod(t, 45) > 38 ? 4096u : std::fmod(t, 60) < .2 ? 0x80000000u : 0;
        if (g_scene == "key" && g_time > nextKey) send(VK_DELETE, ++keys == 9), nextKey = g_time + (keys == 5 ? 60 : keys == 6 ? 20 : 2.5);
        if (g_scene == "pause" && t > 60 && std::fmod(t, 50) < kStep) {  // the pause menu: no frames, and nothing to be heard
            for (int i = 0; i < 6; i++) g_time += .3, Sleep(50);
            for (auto& [id, s] : g_sounds) if (s.volume > 0) wrong("%s goes on in the pause menu", s.name.c_str());
            g_count["pauses"]++;
        }
        tick();
    }
    const Body* him = body(g_him);
    if (as) {
        std::vector<const char*> must = {"the player is ", "in the sack: 1", "he leaps", "he comes down", "an alligator f"};
        if (is("be bedrive")) must.insert(must.end(), {"the car flies ", "the car bursts", "one flies out ", "a slap: "});
        if (is("bedrive")) must.push_back("he is on the r");
        if (is("be bedrive")) must.push_back(g_noGuns ? "the game gives" : "a weapon in hi");
        if (is("be bedrive") && !g_noGuns && !g_count["shots as him"]) wrong("he never shoots");
        if (is("bedrive") && !g_count["frames with people overhead"]) wrong("no car goes up with people in it");
        if (g_count["snatched"] > 3) must.push_back("torn in two");
        if (g_count["rides"]) must.push_back("he sits in a c");
        if (is("besave") && g_count["saves"] != 1) wrong("%d saves were made", g_count["saves"]);
        if (is("bedie")) must.push_back("the game has g");
        if (is("benever")) must = {"they do not be"};
        if (is("beswap")) must = {"the player is ", "the game has m"};
        for (const char* m : must) if (!did(m)) wrong("never: %s", m);
    }
    if (is("bereload")) {
        if (!plays()) wrong("they are not him at the end");
        g_unload(), g_unload = nullptr;
        if (g_becomes.valid()) g_me = std::exchange(g_becomes, Entity{});
        if (Body* h = body(g_him)) h->visible || h->kept ? wrong("he is left behind") : void(g_bodies.erase(g_him.a)), g_him = {}, g_bent.clear();
        him = nullptr;
    }
    if (!is("key beach") && him) wrong("he is still there by day");
    if (g_scene != "key" && (me().frozen || (me().safe && me().at.z < 100))) wrong("the player is left held or invincible");
    if (g_scene != "key" && (g_black || g_edges > 0)) wrong("the picture is left dark");
    for (auto& [id, s] : g_sounds) if (g_scene != "key" && s.loop && s.volume > 0) wrong("a sound is left playing");
    if (g_unload) g_unload();
    if (body(g_him) || me().frozen || me().safe || !me().visible || !g_bent.empty() || g_cam || g_cams || g_marker) wrong("something is left behind when the plugins reload");
    if (g_count["held cars"]) wrong("the grip of a car stays changed");
    if (!g_turns.empty() || !g_moves.empty() || g_outfits) wrong("somebody's bones stay turned, or clothes are left");
    for (auto& [id, b] : g_bodies) {
        if (b.kept) wrong("%s %d is left behind", b.made ? "his thing" : "the game's", static_cast<int>(b.model));
        if (!b.made && (b.frozen || !b.solid || !b.visible || b.safe)) wrong("the game's %d is left frozen", static_cast<int>(b.model));
        if (!b.on.valid() && !b.in.valid() && !b.ped && b.at.z - half(b) - floorUnder(b.at, 1.2f) > .2f && !sortOf(b.model).boat && !sortOf(b.model).heli && !b.rolls) wrong("%d hangs in the air", static_cast<int>(b.model));
    }
    if (is("share") && g_count["reports"] < 3) wrong("%d reports", g_count["reports"]);
    if (g_starts && g_ends < g_starts) wrong("ElSilbon.dll was not told that it went well");
    if (g_csv) fclose(g_csv);
    printf("%s %d: %d wrong;", g_scene.c_str(), seed, g_wrong);
    for (auto& [k, n] : g_count) printf(" %s %d", k.c_str(), n);
    printf("\n");
    fflush(stdout);
    ExitProcess(g_wrong ? 1 : 0);  // the plugin's fiber never returns
}
