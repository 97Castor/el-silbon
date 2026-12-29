// The hunt without the game: a stand-in ViceHook.dll with a small world behind it. The real ElSilbon.asi runs in it, night after
// night, against a player who idles, looks round, runs, drives, shoots ... and every frame is looked at by the world itself: he must
// never appear, jump or vanish in plain view, never stand in the air, a car he throws must come down again, and the player must
// always get everything back.
//   world ElSilbon.asi <scene> <seed> [frames.csv]     (nights.py runs many)     scenes: idle careful runner shooter ghost city room roof driver parked dog mission pause key swim lost menu stuck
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
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "../SDK/inc/main.h"

namespace {

constexpr float kPi = 3.14159265f;
const double kStep = 1. / (getenv("FPS") ? atoi(getenv("FPS")) : 60);  // pictures a second
struct Id { uint64_t id; const char* name; };
const Id kNatives[] = {
#include "natives.inc"
    {0x6DEF2C9A2589560Cull, "GET_ENTITY_MODEL"},
};

std::string g_scene;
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
float land(float x, float y) {
    if (x < -2000) return 3 + .3f * std::sin(x / 9);  // the swamp
    if (g_scene == "room" || g_scene == "city" || g_scene == "parked") return 10;
    return 10 + 3 * std::sin(x / 70) + 2.5f * std::cos(y / 55) + .8f * std::sin((x + y) / 17);
}
float water(float x, float) { return g_scene == "swim" ? 17.f : x < -2000 ? 2.95f : 6.2f; }

// What is solid is there only where the game has loaded it: 250 m round the player, some seconds after they got there
Vector3 g_loaded;
double g_loadedAt;
float g_loadTime = 3;

struct Body { Entity e; uint64_t model; Vector3 at; float heading; bool ped, visible, frozen, solid, safe, alive, clip; int gait = 0; float rate = 1, pace = 0; Vector3 way{}; };  // gait, rate: as the game walks them; way: a thrown car's, m/s
std::map<uint64_t, Body> g_bodies;
uint64_t g_nextBody = 100;
Entity add(uint64_t model, Vector3 at, bool ped) {
    Entity e;
    e.a = g_nextBody++, e.b = 7;
    g_bodies[e.a] = {e, model, at, 0, ped, true, false, true, false, true, false};
    return e;
}
Entity g_me, g_car, g_him, g_dog;
bool g_inCar, g_shot;
double g_heldAt = -9;     // when the plugin last pushed the car
bool g_flying;            // the car is off the ground
std::map<int, Vector3> g_bent;  // his bones as the plugin has turned them
Body& me() { return g_bodies[g_me.a]; }
Body* body(Entity e) { auto it = g_bodies.find(e.a); return it == g_bodies.end() || !(it->second.e == e) ? nullptr : &it->second; }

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
        if (o.e == ignore || !o.solid || (o.e == g_me && g_inCar && ignore == g_car)) continue;
        const float r = o.ped ? .35f : 1.4f, lo = o.ped ? -1.f : -.7f, hi = o.ped ? .8f : .8f;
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
    const Vector3 feet = up(him.at, -1), across = ahead(heading(eye(), him.at) + kPi / 2);
    for (float h : {.1f, .6f, 1.2f, 1.8f, 2.4f})
        for (float s : {-.45f, 0.f, .45f}) {
            const Vector3 p = vec(feet.x + across.x * s, feet.y + across.y * s, feet.z + h);
            float x, y;
            n += screen(p, &x, &y) && !shoot(eye(), p, g_inCar ? g_car : g_me, nullptr, true);
        }
    return n;
}

// ---- ViceHook ----

struct Script { void (*main)(); LPVOID fiber; double wake; } g_script{};
LPVOID g_runner;
void (*g_unload)();
KeyboardHandler g_key;
bool g_shift;
uint32_t g_state;
bool g_mission;
int64_t g_wallet = 12000;
bool g_black, g_wasBlack;
float g_dark, g_edges, g_grain, g_face;
struct Heard { std::string name; float volume; double start, length; bool loop; };
std::map<int, Heard> g_sounds;
int g_nextSound = 1;
double g_saves;           // the game's saves are held until then
FILE* g_csv;

void WINAPI fiberMain(void*) { g_script.main(); for (;;) SwitchToFiber(g_runner); }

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
        {"PLAYER_PED_ID", [] { give(g_me); }},
        {"IS_PED_IN_ANY_VEHICLE", [] { give<int>(g_inCar); }},
        {"GET_VEHICLE_PED_IS_USING", [] { give(g_inCar ? g_car : Entity{}); }},
        {"GET_ENTITY_COORDS", [] { give(need(0).at); }},
        {"GET_GAMEPLAY_CAM_COORD", [] { give(eye()); }},
        {"GET_GAMEPLAY_CAM_ROT", [] { give(vec(g_pitch, 0, turn(g_yaw))); }},
        {"GET_CLOCK_HOURS", [] { give(static_cast<int>(g_clock)); }},
        {"GET_CLOCK_MINUTES", [] { give(static_cast<int>(g_clock * 60) % 60); }},
        {"GET_MILLISECONDS_PER_GAME_MINUTE", [] { give(static_cast<int>(kHour * 1000 / 60)); }},
        {"SET_CLOCK_TIME", [] { g_clock = whole(0) + whole(1) / 60. + 1e-6; }},
        {"GET_INTERIOR_FROM_ENTITY", [] { need(0); give<int>(g_scene == "room" ? 5 : 0); }},
        {"GET_ENTITY_HEIGHT_ABOVE_GROUND", [] { const Vector3 p = need(0).at; give(p.z - land(p.x, p.y)); }},
        {"IS_ENTITY_IN_WATER", [] { const Vector3 p = need(0).at; give<int>(p.z - .7f < water(p.x, p.y)); }},
        {"IS_PED_SWIMMING", [] { const Vector3 p = need(0).at; give<int>(land(p.x, p.y) < water(p.x, p.y) - 1.2f); }},
        {"GET_WATER_HEIGHT_NO_WAVES", [] { const Vector3 p = point(0); *reinterpret_cast<float*>(g_args.at(2)) = water(p.x, p.y); give<int>(1); }},
        {"DOES_ENTITY_EXIST", [] { give<int>(body(ent(0)) != nullptr); }},
        {"IS_ENTITY_DEAD", [] { give<int>(!need(0).alive); }},
        {"GET_ENTITY_MODEL", [] { give(need(0).model); }},
        {"SET_ENTITY_COORDS", [] { Body& b = need(0); setCoords(b, point(2), 1); if (b.e == g_me) g_inCar = false; }},
        {"SET_ENTITY_COORDS_NO_OFFSET", [] { setCoords(need(0), point(2), 0); }},
        {"SET_ENTITY_HEADING", [] { need(0).heading = real(2); }},
        {"FREEZE_ENTITY_POSITION", [] { need(0).frozen = whole(2) != 0; }},
        {"SET_ENTITY_VISIBLE", [] { need(0).visible = whole(2) != 0; }},
        {"SET_ENTITY_COLLISION", [] { need(0).solid = whole(2) != 0; }},
        {"SET_ENTITY_INVINCIBLE", [] { need(0).safe = whole(2) != 0; }},
        {"SET_ENTITY_AS_MISSION_ENTITY", [] { need(0); }}, {"SET_ENTITY_LOD_DIST", [] { need(0); }},
        {"SET_BLOCKING_OF_NON_TEMPORARY_EVENTS", [] { need(0); }}, {"SET_PED_CAN_RAGDOLL", [] { need(0); }}, {"SET_PED_KEEP_TASK", [] { need(0); }}, {"STOP_PED_SPEAKING", [] { need(0); }},
        {"TASK_STAND_STILL", [] { need(0).gait = 0; }},
        {"CLEAR_PED_TASKS", [] { need(0).clip = false, need(0).gait = 0; }},
        {"CLEAR_PED_TASKS_IMMEDIATELY", [] { need(0).clip = false; if (ent(0) == g_me) g_inCar = false; }},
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
            if (!(b.e == g_car) || !(std::fabs(b.way.x) + std::fabs(b.way.y) + std::fabs(b.way.z) < 80)) wrong("the car is pushed wrongly");
            g_heldAt = g_time, g_flying = true;
        }},
        {"SET_ENTITY_ANGULAR_VELOCITY", [] { const Vector3 v = point(2); if (!(ent(0) == g_car) || !(std::hypot(v.x, v.y) < 4)) wrong("the car is turned wrongly"); g_count["throws"]++; }},
        {"DELETE_ENTITY", [] {
            Entity e = *reinterpret_cast<Entity*>(g_args.at(0));
            if (e == g_me || !g_bodies.erase(e.a)) wrong("deleted something else");
            g_him = {};
        }},
        {"REQUEST_ANIM_DICT", [] {}},
        {"HAS_ANIM_DICT_LOADED", [] { give<int>(g_time > 2); }},
        {"PLAY_ENTITY_SCRIPTED_ANIM", [] {
            const char* b = reinterpret_cast<const char*>(g_args.at(2));
            if (!(*reinterpret_cast<const float*>(b + 0x14) > .3f && *reinterpret_cast<const float*>(b + 0x14) < 3) || *reinterpret_cast<const float*>(b + 0x18) != 1 || *reinterpret_cast<const int*>(b + 0x28) != -1 || *reinterpret_cast<const uint64_t*>(b + 0x48) != 0x8000) wrong("a clip's settings are not in their places");
            need(0).clip = true;
        }},
        {"REQUEST_COLLISION_AT_COORD", [] {}},
        {"HAS_COLLISION_LOADED_AROUND_ENTITY", [] { need(0); give<int>(g_time > g_loadedAt + g_loadTime); }},
        {"GET_CLOSEST_VEHICLE_NODE_WITH_HEADING", [] {
            const Vector3 p = point(0);
            Vector3 best = road(p.x);
            for (float s = p.x - 40; s < p.x + 40; s += 2) if (flat(road(s), p) < flat(best, p)) best = road(s);
            best.z = land(best.x, best.y);
            *reinterpret_cast<Vector3*>(g_args.at(2)) = best;
            give<int>(1);
        }},
        {"DRAW_LIGHT_WITH_RANGE", [] { if (!(real(5) > 0 && real(6) > 0 && whole(2) <= 255)) wrong("a light's numbers are not in their places"); }},
    };
    return all;
}

}  // namespace

VH_API void scriptRegister(HMODULE, void (*main)()) { g_script.main = main; }
VH_API void scriptUnregister(HMODULE) {}
VH_API void scriptWait(DWORD ms) { g_script.wake = g_time + ms / 1000.; SwitchToFiber(g_runner); }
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
VH_API void showNotification(const char* t) { note("notice", "%s", t); }
VH_API int hudHint(const char* title, const char* t, float) { note("hint", "%s: %s", title, t); return strlen(t) < 256 ? 1 : (wrong("a hint is too long"), 0); }
VH_API int raycast(const Vector3* a, const Vector3* b, int, Entity ignore, int, VhRayHit* hit) { if (hit) *hit = {}; g_count["rays"]++; return shoot(*a, *b, ignore, hit); }
VH_API BOOL worldToScreen(const Vector3* p, float* x, float* y) { return screen(*p, x, y); }
VH_API uint32_t gameState(uint32_t*) { return g_state; }
VH_API BOOL getFlowState(VhFlow* f) { *f = {}; f->running = TRUE, f->ticking = !g_mission; return TRUE; }
VH_API int worldGetNear(int, const Vector3* p, float r, Entity* out, int cap) {
    int n = 0;
    for (auto& [id, b] : g_bodies)
        if (b.ped && flat(b.at, *p) < r && n++ < cap) out[n - 1] = b.e;
    return n;
}
VH_API BOOL spawnPed(uint64_t model, Vector3 at, float, Ped* out) {
    if (g_scene == "lost" && model == 0xFB75855BEE950259ull) return scriptWait(1500), FALSE;
    scriptWait(700);
    if (g_him.valid()) wrong("there are two of him");
    *out = g_him = add(model, at, true);
    return TRUE;
}
VH_API BOOL pedBoneRotationSet(Ped p, int bone, float x, float y, float z) {
    const float most = std::max({std::fabs(x), std::fabs(y), std::fabs(z)});
    if (!(p == g_him) || !body(p) || !(most < 130) || (bone == 21030 && most > 31)) wrong("a bone is turned wrongly");
    g_bent[bone] = vec(x, y, z);
    return TRUE;
}
VH_API void pedBoneRotationClear(Ped, int bone) { bone ? void(g_bent.erase(bone)) : g_bent.clear(); }
VH_API uint32_t holdGameSaves(DWORD ms) { g_saves = g_time + ms / 1000.; return 0; }
VH_API int64_t moneyGet(int) { return g_wallet; }
VH_API BOOL moneyAdd(int, int64_t n) { if (g_wallet + n < 0) return FALSE; g_wallet += n; g_count["money"]++; return TRUE; }
VH_API int createTextureFromPixels(const uint32_t*, int, int) { static int n = 0; return n++; }
VH_API int createTexture(const char* path) { wchar_t wide[1000]; if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1000) == 0 || GetFileAttributesW(wide) == INVALID_FILE_ATTRIBUTES) wrong("no picture %s", path); return 50; }
VH_API void drawImage(int id, float, float, float w, float, float o) {
    if (id == 50) g_face = w, g_count["face"]++;
    else (id ? g_grain : g_edges) = o;
}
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

namespace {

// ---- the plugin's clocks are the world's ----

HMODULE WINAPI fakeModule(const wchar_t* name) { return GetModuleHandleW(name && !wcscmp(name, L"ElSilbon.dll") ? L"ViceHook.dll" : name); }
ULONGLONG WINAPI fakeTicks() { return 1000000 + static_cast<ULONGLONG>(g_time * 1000); }
BOOL WINAPI fakeCounter(LARGE_INTEGER* v) { v->QuadPart = static_cast<LONGLONG>(g_time * 1e7) + 5000; return TRUE; }
BOOL WINAPI fakeRate(LARGE_INTEGER* v) { v->QuadPart = 10000000; return TRUE; }
SHORT WINAPI fakeKey(int) { return static_cast<SHORT>(g_shift ? -32768 : 0); }
BOOL WINAPI fakeWrite(HANDLE f, const void* text, DWORD n, DWORD* done, OVERLAPPED* o) {  // the plugin's log, with the world's time
    if (n > 23) note("log", "%.*s", static_cast<int>(n) - 23, static_cast<const char*>(text) + 21);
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

void play() {
    static float target, speed, walk = .7f, off;
    static double lookAgain, heardAt = -1, shotAt;
    const float dt = static_cast<float>(kStep);
    Body& p = me();
    const Body* him = body(g_him);
    g_shot = false;
    if (p.frozen) return;
    const bool careful = g_scene == "careful" || g_scene == "shooter" || g_scene == "ghost" || g_scene == "roof" || g_scene == "runner" || g_scene == "city" || g_scene == "room" || g_scene == "parked" || g_scene == "driver" || g_scene == "mission";
    float side, rate = 2.2f;
    const bool rush = rushHeard(&side), sees = him && visibleParts(*him) > 3;
    if (!rush) heardAt = -1;
    else if (heardAt < 0) heardAt = g_time;
    if (careful) {
        if (sees && g_scene == "shooter") {  // aims at his chest, and shoots
            target = heading(eye(), him->at), rate = 5;
            g_pitch = std::atan2(him->at.z + .3f - eye().z, flat(eye(), him->at));
            if (std::fabs(turn(target - g_yaw)) < .02f && g_time > shotAt) g_shot = true, shotAt = g_time + .5, g_count["shots"]++;
        } else if (sees && g_edges > .1f) target = heading(eye(), him->at), rate = 4;                      // there he is: keep looking
        else if (rush && g_time > heardAt + .45) target = g_yaw + (side > 0 ? -1.f : 1.f) * 1.4f, rate = 4.6f;  // turn to the louder ear
        else if (g_time > lookAgain) target = g_yaw + rnd(-2.6f, 2.6f), lookAgain = g_time + rnd(2, 6);
        if (g_scene == "driver" && g_inCar && !rush) target = ahead(0).x + heading(p.at, road(p.at.x + 25));
    }
    const float miss = turn(target - g_yaw);
    if (careful) g_yaw += std::clamp(miss, -rate * dt, rate * dt);

    if (g_inCar) {
        Body& c = g_bodies[g_car.a];
        if (g_flying) {  // where he pushes it, and then as a stone
            speed = 0;
            if (g_time > g_heldAt + 1.5 * dt) c.way.z -= 9.8f * dt;
            const Vector3 to = vec(c.at.x + c.way.x * dt, c.at.y + c.way.y * dt, c.at.z + c.way.z * dt);
            if (shoot(c.at, vec(to.x + c.way.x * .05f, to.y + c.way.y * .05f, to.z + std::max(0.f, c.way.z) * .1f), g_car, nullptr, true) && c.at.z > land(c.at.x, c.at.y) + 1) c.way.x = c.way.y = 0, c.at.z = std::min(c.at.z, to.z);
            else c.at = to;
            const float ground = land(c.at.x, c.at.y) + .7f;
            g_count["highest car, dm"] = std::max(g_count["highest car, dm"], static_cast<int>((c.at.z - ground) * 10));
            if (c.at.z <= ground) {
                c.at.z = ground;
                if (g_time > g_heldAt + 1) g_flying = false, c.way = {}, off = c.at.y - road(c.at.x).y;
            }
            if (g_flying && g_time > g_heldAt + 8) wrong("the car does not come down");
            p.at = up(c.at, .3f);
            if (flat(p.at, g_loaded) > 100) g_loaded = p.at;
            return;
        }
        const float want = g_scene == "parked" || g_time < g_heldAt + 6 ? 0.f : 24.f;
        speed += std::clamp(want - speed, -5 * dt, 4 * dt);
        off -= std::clamp(off, -3 * dt, 3 * dt) * (speed > 1);  // back to the road
        const float s = c.at.x + speed * dt / std::sqrt(1 + std::pow(60 / 140.f * std::cos(c.at.x / 140), 2.f));
        const Vector3 r = road(s);
        if (g_scene != "parked") c.at = vec(r.x, r.y + off, land(r.x, r.y + off) + .7f);
        p.at = up(c.at, .3f);
        if (flat(p.at, g_loaded) > 100) g_loaded = p.at;  // the land loads along the way
        return;
    }
    if (g_scene == "runner") {
        if (g_time > lookAgain - .02) walk += rnd(-.4f, .4f);
        const Vector3 a = ahead(walk);
        const Vector3 to = vec(p.at.x + a.x * 5 * dt, p.at.y + a.y * 5 * dt, p.at.z);
        if (!shoot(p.at, vec(p.at.x + a.x, p.at.y + a.y, p.at.z), g_me, nullptr, true) && water(to.x, to.y) < land(to.x, to.y)) p.at.x = to.x, p.at.y = to.y;
        else walk += 1;
        if (flat(p.at, g_loaded) > 100) g_loaded = p.at;
    }
    const float floor = (g_scene == "roof" && std::fabs(p.at.x - 30) < 5 && std::fabs(p.at.y - 20) < 5 ? 22 : land(p.at.x, p.at.y)) + 1;
    if (p.at.z - floor > 3) wrong("the player falls %.0f m", p.at.z - floor);
    p.at.z = floor;
}

// ---- he, as the game walks him ----

void walkHim() {
    Body* h = body(g_him);
    const float dt = static_cast<float>(kStep);
    if (!h || h->frozen) return h ? void(h->pace = 0) : void();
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

void look() {
    static Body was;
    static bool had;
    static double blackSince, airSince;
    const Body* him = body(g_him);
    const bool dark = g_black || g_wasBlack || g_state, carries = g_time < g_heldAt + .1;
    const int parts = him ? visibleParts(*him) : 0;
    const float moved = him && had ? flat(him->at, was.at) : 0;
    if (had && was.visible && !dark && (!him || !him->visible || moved > 36 * kStep)) {
        const int still = visibleParts(was);  // where he was a moment ago, seen from where they look now
        if (still > (flat(was.at, me().at) < 75 ? 2 : 4)) wrong("he %s in plain view, %.0f m from the player, %d of 15 seen", him && him->visible ? "jumped" : "went", flat(was.at, me().at), still);
    }
    if (him && parts > 2 && !dark && !(had && was.visible && moved <= 36 * kStep) && flat(him->at, me().at) < 105) wrong("he appeared in plain view, %.0f m from the player, %d of 15 seen", flat(him->at, me().at), parts);
    if (him && him->visible) {
        const bool fresh = !had || !was.visible, walks = !him->frozen;
        const float over = him->at.z - 1 - land(him->at.x, him->at.y);
        bool on = std::fabs(over) < (walks || fresh ? .1f : .6f), in = false;
        for (const Box& b : g_boxes) {
            if (him->at.x < b.x0 || him->at.x > b.x1 || him->at.y < b.y0 || him->at.y > b.y1) continue;
            on |= std::fabs(him->at.z - 1 - b.z1) < .6f, in |= him->at.z > b.z0 && him->at.z < b.z1;
        }
        airSince = on || carries || flat(him->at, me().at) < 8 ? 0 : airSince ? airSince : g_time;
        if ((walks && !on) || (airSince && g_time > airSince + 2)) wrong("he is in the air, %.1f m over the ground", over), airSince = 0;
        if (in && walks && flat(him->at, was.at) > .01f) wrong("the game walks him in a wall");
        if (in) g_count["frames in walls"]++;
        if (fresh && water(him->at.x, him->at.y) > him->at.z - .3f) wrong("he comes up in deep water");
        if (!him->safe || him->solid == him->frozen) wrong("he can be hurt, or pushed, or he falls");
        if (him->frozen && was.frozen && !fresh && moved > .01f && !him->clip && !carries && !dark) wrong("he glides without his clip");
        g_count[walks ? "frames walked" : him->clip ? "frames as a ghost" : "frames standing"]++;
    } else if (!g_bent.empty() && had && !was.visible) wrong("his bones stay turned");
    if (g_black) blackSince = blackSince ? blackSince : g_time;
    else blackSince = 0;
    if (blackSince && g_time - blackSince > 90) wrong("black for too long"), blackSince = g_time;
    if (g_black && blackSince && g_time > blackSince + 1.5 && g_saves < g_time) wrong("the game could save in the sack");
    had = him != nullptr;
    if (him) was = *him;
}

void press(bool shift) {
    g_shift = shift;
    if (g_key) g_key(VK_DELETE, 1, 0, FALSE, FALSE, FALSE, FALSE), g_key(VK_DELETE, 1, 0, FALSE, FALSE, TRUE, TRUE);
}

void tick() {
    play();
    walkHim();
    g_wasBlack = g_black, g_black = false, g_dark = g_edges = g_grain = g_face = 0;
    if (g_time >= g_script.wake) SwitchToFiber(g_script.fiber);
    look();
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

}  // namespace

extern "C" __declspec(dllexport) int world_run(int count, wchar_t** words) {
    if (count < 4) return printf("world ElSilbon.asi <scene> <seed> [frames.csv]\n"), 2;
    const int seed = _wtoi(words[3]);
    for (const wchar_t* c = words[2]; *c; c++) g_scene += static_cast<char>(*c);
    g_random.seed(static_cast<unsigned>(seed) * 7919);
    g_time = seed * 13.7;  // another start for the plugin's own dice
    const double start = g_time;
    if (count > 4) g_csv = _wfopen(words[4], L"w");
    setvbuf(stdout, nullptr, _IOFBF, 1 << 16);

    const bool streets = g_scene == "city" || g_scene == "parked";
    g_me = add(1, streets ? vec(-1, 31, land(-1, 31) + 1) : vec(30, 20, land(30, 20) + 1), true);
    if (streets)
        for (int i = -7; i < 8; i++)
            for (int j = -7; j < 8; j++) {
                const float x = i * 46.f + 8, y = j * 46.f + 40;
                g_boxes.push_back({x, y, 0, x + 28, y + 28, 10 + rnd(6, 40)});
                g_boxes.push_back({x - 4, y + 5, 0, x - 3.6f, y + 5.4f, 16});  // a lamp post
            }
    else if (g_scene == "room") {
        for (const Box& b : {Box{20, 10, 9, 20.2f, 32, 13}, {44, 10, 9, 44.2f, 32, 13}, {20, 10, 9, 44, 10.2f, 13}, {20, 32, 9, 44, 32.2f, 13}, {20, 10, 12.8f, 44, 32, 13.2f}, {33, 10, 9, 33.2f, 24, 13}}) g_boxes.push_back(b);
    } else if (g_scene == "roof") {
        g_boxes.push_back({25, 15, 0, 35, 25, 22});
        me().at = vec(30, 20, 23);
    } else if (g_scene != "swim")
        for (int i = 0; i < 260; i++) {  // trees
            const float x = rnd(-350, 350), y = rnd(-350, 350);
            if (flat(vec(x, y, 0), me().at) > 3 && std::fabs(y - road(x).y) > 6) g_boxes.push_back({x - .3f, y - .3f, 0, x + .3f, y + .3f, 25});
        }
    if (g_scene == "driver" || g_scene == "parked") {
        g_car = add(2, g_scene == "driver" ? vec(0, 0, land(0, 0) + .7f) : up(me().at, -.3f), false);
        g_inCar = true;
    }
    if (g_scene == "driver") g_boxes.clear();
    g_loaded = me().at, g_loadedAt = g_time - 10;
    if (g_scene == "key") g_clock = 13;
    if (g_scene == "lost") g_loadTime = 1e9f, g_loadedAt = g_time - 2e9;  // where they are is loaded; nowhere else ever will be

    HMODULE plugin = LoadLibraryW(words[1]);
    if (!plugin) return printf("%ls did not load (%lu)\n", words[1], GetLastError()), 2;
    redirect(plugin);
    g_runner = ConvertThreadToFiber(nullptr);
    g_script.fiber = CreateFiber(1 << 20, fiberMain, nullptr);

    const double nights = g_scene == "key" ? 200 : 8.2 * kHour;
    double nextKey = start + 12;
    for (int keys = 0; g_time < start + nights;) {
        const double t = g_time - start;
        if (g_scene == "dog") {
            if (t > 70 && t < 260 && !g_dog.valid()) g_dog = add(0x696AD784718503C1ull, vec(33, 24, land(33, 24) + 1), true);
            if (t > 260 && g_dog.valid()) g_bodies.erase(g_dog.a), g_dog = {};
        }
        if (g_scene == "mission") g_mission = std::fmod(t, 160) > 110;
        if (g_scene == "stuck") g_state = VH_STATE_CUTSCENE;  // a bit that is never off
        if (g_scene == "menu") g_state = std::fmod(t, 45) > 38 ? 4096u : std::fmod(t, 60) < .2 ? 0x80000000u : 0;
        if (g_scene == "key" && g_time > nextKey) press(++keys == 9), nextKey = g_time + (keys == 5 ? 60 : keys == 6 ? 20 : 2.5);
        if (g_scene == "pause" && t > 60 && std::fmod(t, 50) < kStep) {  // the pause menu: no frames, and nothing to be heard
            const double was = g_time;
            for (int i = 0; i < 6; i++) g_time += .3, Sleep(50);
            for (auto& [id, s] : g_sounds) if (s.volume > 0) wrong("%s goes on in the pause menu", s.name.c_str());
            g_count["pauses"]++;
            (void)was;
        }
        tick();
    }
    const Body* him = body(g_him);
    if (g_scene != "key" && him) wrong("he is still there by day");
    if (g_scene != "key" && (me().frozen || me().safe)) wrong("the player is left held or invincible");
    if (g_car.valid() && (g_flying || std::fabs(g_bodies[g_car.a].at.z - .7f - land(g_bodies[g_car.a].at.x, g_bodies[g_car.a].at.y)) > .1f)) wrong("the car is left in the air");
    if (g_scene != "key" && (g_black || g_edges > 0)) wrong("the picture is left dark");
    for (auto& [id, s] : g_sounds) if (g_scene != "key" && s.loop && s.volume > 0) wrong("a sound is left playing");
    if (g_unload) g_unload();
    if (body(g_him) || me().frozen || me().safe || !g_bent.empty()) wrong("something is left behind when the plugins reload");
    if (g_starts && g_ends < g_starts) wrong("ElSilbon.dll was not told that it went well");
    if (g_csv) fclose(g_csv);
    printf("%s %d: %d wrong;", g_scene.c_str(), seed, g_wrong);
    for (auto& [k, n] : g_count) printf(" %s %d", k.c_str(), n);
    printf("\n");
    fflush(stdout);
    ExitProcess(g_wrong ? 1 : 0);  // the plugin's fiber never returns
}
