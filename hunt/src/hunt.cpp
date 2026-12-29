// El Silbon hunts: ElSilbon.asi, a plugin for ViceHook 0.32 or newer. ElSilbon.dll beside it puts his figure into the game.
//
// From nine in the evening to four in the morning he comes for the player on his own two feet, always a little faster than
// they go. The nearer he is, the quieter he whistles; at the end there is no sound at all, and he runs. A bullet makes him
// clutch his wounds and limp, and then he comes much faster than before. A car with them in it he lifts over his head and
// throws. Whom he gets hold of goes into the sack.
#include <atomic>

#include "dogs.h"
#include "game.h"

namespace {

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

// What his back, head and arms do on top of the game's own movement: degrees about each bone's X, Y and Z, worked out on
// his figure with the arms hanging down.
constexpr int kBones[] = {14411, 14412, 14413, 14284, 21030, 37873, 46065, 53675, 54187, 34606, 22798};  // SKEL_Spine1 to 3, Neck1, Head, UpperArm, Forearm, Hand: left, right
constexpr int kHead = 4;
struct Pose {
    float v[11][3];
};
constexpr Pose kWounded{{{0, 10, 0}, {0, 10, 0}, {0, 9, 0}, {0, 8, 0}, {0, 12, 0}, {19, -27, 4}, {-26, -14, -13}, {-2, 95, 0}, {16, 76, 0}, {0, 4, 62}, {0, 13, -72}}};  // bent over, both hands on his belly
constexpr Pose kReach{{{0, 10, 0}, {0, 10, 0}, {0, 8, 0}, {0, 0, 0}, {0, -8, 0}, {-9, 75, -32}, {9, 75, 32}, {57, 28, 0}, {-57, 28, 0}, {0, -14, -39}, {0, -14, 39}}};      // both palms out before him
constexpr Pose kLift{{{0, -3, 0}, {0, -3, 0}, {0, 0, 0}, {0, -6, 0}, {0, -14, 0}, {-31, 123, -12}, {31, 123, 12}, {34, 13, 0}, {-34, 13, 0}, {0, -10, -69}, {0, -10, 69}}};  // both palms up, 2.9 m over his feet

const char* tr(const char* english, const char* hungarian) {
    static const bool hu = GetUserDefaultUILanguage() == 0x040E;
    return hu ? hungarian : english;
}
void tell(const char* text) {
    if (!hudHint("El Silbón", text, 9)) showNotification(text);
}

// ---- The player ----

constexpr uint64_t kJason = 0x6B13B6B43F959856ull, kLucia = 0xFBF1DAE41545B75Dull;  // player_story000_00 and _01

struct {
    Ped ped;
    Entity car;          // the one they sit in, none on foot
    Vector3 at, eyes;    // the middle of the body, 1 m over the feet
    Vector3 cam, way;    // the camera, and how they move, m/s
    float yaw, pitch, speed;  // where the camera looks
    bool indoors, adrift;  // adrift: in the air or on the water, where he cannot stand
} me;

void seePlayer() {
    static double ask, last;
    const double now = seconds();
    const float dt = static_cast<float>(now - last);  // not g_dt: a model that loads holds the script up, not the player
    last = now;
    me.ped = PLAYER::PLAYER_PED_ID();
    me.car = PED::IS_PED_IN_ANY_VEHICLE(me.ped, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(me.ped, FALSE) : Entity{};
    const Vector3 was = me.at;
    me.at = ENTITY::GET_ENTITY_COORDS(me.ped, FALSE);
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
    if (g_now < ask) return;
    ask = g_now + .3;
    const Entity body = me.car.valid() ? me.car : me.ped;
    me.indoors = INTERIOR::GET_INTERIOR_FROM_ENTITY(me.ped) != 0;
    me.adrift = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(body, FALSE) > 12 || (me.car.valid() ? ENTITY::IS_ENTITY_IN_WATER(me.car) : PED::IS_PED_SWIMMING(me.ped));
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
    double made;
    float sight;         // seconds in sight, for the log
    Pose bent;           // his bones as they are turned now

    int gait;            // 0 stands, 1 to 3: kGaits
    bool ghost;          // the script moves him, not the game
    float pace, rate;    // m/s; how fast the clip of the ghost runs
    double given, ghostUntil;
    Vector3 was, firm;   // a frame ago; where he last had ground under his feet
    float walked, asked, time, fall;  // metres he made, and should have made, in TIME seconds; seconds he has been falling
    float astray;        // metres he has walked that brought him no nearer
    float best;          // the nearest the ghost has come, and when
    double bestAt;
} him;
const Pose* g_pose;      // what his bones go to, null for the game's own movement
double g_rage;           // he runs as he never did, until
float g_trim[4] = {1, 1, 1, 1};  // what the game's gaits are out by here
int g_fails;             // how often in a row the game did not move him

// He stands: nothing moves him, and nothing can push him.
void halt() {
    TASK::CLEAR_PED_TASKS(him.ped, TRUE, FALSE);
    TASK::TASK_STAND_STILL(him.ped, -1);
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, FALSE, FALSE, FALSE);
    him.gait = 0, him.ghost = false, him.pace = 0, him.given = g_now;
}

void unbend() {
    g_pose = nullptr, him.bent = {}, him.tilt = 0;
    pedBoneRotationClear(him.ped, 0);
}

void turnTo(float to, float speed) {
    him.yaw += std::clamp(std::remainder(to - him.yaw, 2 * kPi), -speed * g_dt, speed * g_dt);
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw);
}

// Every frame: his bones a little nearer to where they should be
void bend() {
    const float part = 1 - std::exp(-9 * g_dt);
    float most = 0;
    for (int i = 0; i < 11; i++)
        for (int k = 0; k < 3; k++) {
            const float want = (g_pose ? g_pose->v[i][k] : 0) + (i == kHead && k == 2 ? him.side * him.tilt : 0);
            him.bent.v[i][k] += (want - him.bent.v[i][k]) * part;
            most = std::max({most, std::fabs(him.bent.v[i][k]), std::fabs(want)});
        }
    if (most < .3f) return most > 0 ? unbend() : void();
    for (int i = 0; i < 11; i++) pedBoneRotationSet(him.ped, kBones[i], him.bent.v[i][0], him.bent.v[i][1], him.bent.v[i][2]);
}

void hide() {
    if (him.ped.valid()) {
        ENTITY::SET_ENTITY_VISIBLE(him.ped, FALSE);
        if (him.gait) halt();
        unbend();
    }
    him.shown = him.seen = him.faced = false;
}

void remove() {
    if (him.ped.valid() && ENTITY::DOES_ENTITY_EXIST(him.ped)) {
        hide();
        alignas(16) Ped gone = him.ped;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&gone));
    }
    if (him.own && !him.told) g_went(1);
    him = {};
}

// He exists from here on, hidden. The script waits while his model loads.
bool make() {
    static bool ownFailed;
    if (him.ped.valid() && ENTITY::DOES_ENTITY_EXIST(him.ped)) return true;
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
    halt(), hide();
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(him.ped, TRUE, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(him.ped, TRUE);
    ENTITY::SET_ENTITY_LOD_DIST(him.ped, 300);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(him.ped, TRUE);
    PED::SET_PED_CAN_RAGDOLL(him.ped, FALSE);
    PED::SET_PED_KEEP_TASK(him.ped, TRUE);
    AUDIO::STOP_PED_SPEAKING(him.ped, TRUE);
    say("%s is in the world, hidden", him.own ? "he" : "his stand-in");
    seePlayer();
    return true;
}

void put(Vector3 ground) {
    static bool measured;
    halt(), unbend();
    ENTITY::SET_ENTITY_COORDS(him.ped, up(ground, g_set.height), FALSE, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw = heading(ground, me.at));
    ENTITY::SET_ENTITY_VISIBLE(him.ped, TRUE);
    const float root = ENTITY::GET_ENTITY_COORDS(him.ped, FALSE).z - ground.z;
    him.root = root > .4f && root < 2 ? root : 1;
    him.at = him.was = him.firm = ground, him.shown = true, him.dist = him.best = flat(ground, me.at), him.bestAt = g_now;
    him.sight = him.walked = him.asked = him.time = him.fall = him.astray = 0, him.ghostUntil = 0;
    if (!measured) measured = true, say("his middle is %.2f m over the ground", root);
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

void frame() {
    WAIT(0);
    static double last = seconds();
    const double now = seconds();
    g_dt = static_cast<float>(std::min(.1, now - last));
    g_now += g_dt, last = now;
    runSounds();
    runPicture();
    if (him.shown) bend();
    if (him.shown && g_set.light > 0 && him.dist < 130) {  // a little cold light on his face and chest, or he is black on black; red in his rage
        const Vector3 to = ahead(heading(him.at, me.at));
        const bool red = g_now < g_rage;
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(him.at.x + to.x * 1.5f, him.at.y + to.y * 1.5f, him.at.z + 1.4f), red ? 225 : 150, red ? 70 : 175, red ? 45 : 215, 4.5f, g_set.light);
    }
}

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

void vanish() {
    if (!him.seen) return hide();
    blink(hide);
    play(kVoice, "gone", .9f);
}

// ---- What can be seen, and where he can stand ----

// Nothing solid between A and B but him, the player and their car; SLACK: how close to B a hit may be
bool clear(Vector3 a, Vector3 b, float slack = 0) {
    VhRayHit hit{};
    const int got = g_ray(&a, &b, VH_RAY_ALL, me.car.valid() ? me.car : me.ped, VH_RAY_THROUGH_GLASS, &hit);
    static bool told;
    if (got < 0 && !told) told = true, say("a ray could not run");
    return !got || (got == 1 && ((him.ped.valid() && hit.entity == him.ped) || hit.entity == me.ped || dist(hit.pos, b) < slack));
}

bool onScreen(Vector3 p) {
    float x, y;
    return g_screen(&p, &x, &y) != FALSE;
}

// Would they see him on GROUND right now?
bool inView(Vector3 ground) {
    for (const float h : {.4f, 1.5f, 2.4f})
        if (onScreen(up(ground, h)) && clear(me.cam, up(ground, h))) return true;
    return false;
}

void watch() {
    him.seen = him.faced = false;
    him.dist = flat(him.at, me.at);
    if (!him.shown) return;
    const Vector3 across = ahead(heading(me.cam, him.at) + kPi / 2);
    constexpr float kPoints[][2] = {{0, 2.2f}, {0, 1.5f}, {0, .5f}, {.7f, 1.5f}, {-.7f, 1.5f}};  // across, over his feet
    for (const auto& k : kPoints) {
        const Vector3 p = vec(him.at.x + across.x * k[0], him.at.y + across.y * k[0], him.at.z + k[1]);
        float x, y;
        if (!g_screen(&p, &x, &y) || !clear(me.cam, p, .4f)) continue;
        if (!him.seen) him.seen = true, him.sight += g_dt;
        if (him.dist < 75 && std::fabs(x - .5f) < .24f && std::fabs(y - .5f) < .4f) return void(him.faced = true);
    }
}

bool rayDown(float x, float y, float from, float to, VhRayHit* hit) {
    const Vector3 a = vec(x, y, from), b = vec(x, y, to);
    return g_ray(&a, &b, VH_RAY_ALL, him.ped, VH_RAY_THROUGH_GLASS, hit) == 1;
}

// Ground to stand on at X Y, D metres from the player: near their own level first, under roofs and trees, then higher.
bool groundAt(float x, float y, float d, Vector3* ground) {
    const float feet = me.at.z - 1, low = me.indoors ? 1.9f : 2.6f;
    for (const float over : {low, low + d * .25f}) {
        VhRayHit hit{};
        if (over > 3 && d < 25) break;
        if (!rayDown(x, y, feet + over, feet - 3 - d * .3f, &hit) || hit.entity.valid() || hit.normal.z < .7f) continue;
        alignas(16) float water[4] = {};
        if (WATER::GET_WATER_HEIGHT_NO_WAVES(vec(x, y, 500), reinterpret_cast<Any>(water)) && water[0] > hit.pos.z + .6f) return false;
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
        if (!clear(chest, vec(chest.x + side.x * .6f, chest.y + side.y * .6f, chest.z))) return false;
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

// The ghost's way: at them, round what stands there while that gets him nearer, and through it when it does not
void glide(float step) {
    if (him.dist < him.best - 1 || g_now > him.bestAt + 7) him.best = him.dist, him.bestAt = g_now;
    float to = heading(him.at, me.at);
    if (g_now < him.bestAt + 3)
        for (const float turn : {0.f, .5f, -.5f, 1.f, -1.f, 1.5f, -1.5f}) {
            const Vector3 way = ahead(to + turn * him.side), chest = up(him.at, 1.2f);
            if (!clear(chest, vec(chest.x + way.x * 1.8f, chest.y + way.y * 1.8f, chest.z))) continue;
            to += turn * him.side;
            break;
        }
    const Vector3 way = ahead(to);
    step = std::min(step, std::max(0.f, him.dist - 1));
    him.at.x += way.x * step, him.at.y += way.y * step;
    VhRayHit hit{};
    const bool ground = rayDown(him.at.x, him.at.y, him.at.z + 1.7f, him.at.z - 3, &hit) && !hit.entity.valid();
    const float level = me.at.z - 1 - him.at.z;
    const bool climbs = him.dist < 6 && std::fabs(level) > 2.5f;  // they are on a roof, or in a pit
    him.at.z += std::clamp(ground && !climbs ? hit.pos.z - him.at.z : level, -9 * g_dt, (climbs ? 3.5f : 9.f) * g_dt);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(him.ped, up(him.at, him.root), FALSE, FALSE, FALSE, 0.f);
    turnTo(to, 7);
    if (him.ghostUntil < g_now + .5 && !(ground && std::fabs(hit.pos.z - him.at.z) < .3f && roomAt(him.at))) him.ghostUntil = g_now + 1;  // not in a wall
}

void haunt(double seconds) { him.ghostUntil = g_now + seconds, him.best = him.dist, him.bestAt = g_now, him.astray = 0; }

// Every frame: on at WANT m/s, 0 to stand. The game walks him as it walks anyone, round the houses and up the stairs. Where it
// does not, he goes as the ghost he is.
void stride(float want, float least) {
    him.pace = want > 0 ? him.pace + std::clamp(want - him.pace, -12 * g_dt, 6 * g_dt) : 0;
    int gait = 0;
    while (gait < 3 && him.pace > kGaits[gait + 1].from * (him.gait > gait ? .85f : 1)) gait++;
    const bool ghost = gait && g_now < him.ghostUntil;
    const float rate = him.pace / kGaits[gait].speed;
    const float step = flat(him.at, him.was), nearer = flat(him.was, me.at) - him.dist, drop = him.was.z - him.at.z;
    him.was = him.at;
    const bool other = gait != him.gait || (ghost && std::fabs(rate - him.rate) > .35f);
    if (ghost != him.ghost || (other && (!gait || !him.gait || g_now > him.given + .6)) || (gait && !ghost && g_now > him.given + 5 && step < .5f * him.pace * g_dt)) {
        him.rate = rate;
        if (!gait) halt();
        else {
            ENTITY::FREEZE_ENTITY_POSITION(him.ped, ghost);
            ENTITY::SET_ENTITY_COLLISION(him.ped, !ghost, !ghost, FALSE);
            if (!ghost) TASK::TASK_GO_TO_ENTITY(him.ped, me.ped, -1, .5f, static_cast<float>(gait));
            else if (clipReady(kGaits[gait].dict)) playClip(him.ped, kGaits[gait].dict, kMove, true, rate);
            else him.rate = 0;  // the clip is still on its way
        }
        him.gait = gait, him.ghost = ghost, him.given = g_now;
    }
    if (!gait) return turnTo(heading(him.at, me.at), 2);
    if (ghost) return glide(him.pace * g_dt);
    him.yaw = heading(him.at, me.at);
    PED::SET_PED_MOVE_RATE_OVERRIDE(him.ped, std::clamp(rate * g_trim[gait], .5f, 3.f));

    if (drop < 8 * g_dt) him.fall = 0, him.firm = him.at;
    else if ((him.fall += g_dt) > .5f) {
        say("he fell, at %.0f %.0f %.0f", him.at.x, him.at.y, him.at.z);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(him.ped, up(him.firm, him.root), FALSE, FALSE, FALSE, 0.f);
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

// ---- The hunt ----

enum class Mode { Away, Wait, Hunt } g_mode = Mode::Away;  // Wait: not here, he comes at g_next
double g_next, g_until;     // g_until: when he has had enough of it, if he is not near
double g_whistleAt, g_bonesAt, g_breathAt;
float g_whistleFrom, g_whistleLoud, g_bonesLoud;  // the heading it seems to come from
double g_hurtFrom, g_hurt;  // shot at, and wounded until; 0 when he is not
double g_burst, g_tired;    // he runs at them until; he has to walk until
double g_rest;              // he stands and watches where the car went, until
int g_tries, g_lost, g_tosses;  // looks for a place; how often tonight they got away; cars he threw since he is here
bool g_summoned, g_hurry;   // by the key: at any hour, and at a run
double g_tonight;           // when he sets out this night, 0 by day
bool g_held;                // the player is held still in the sack

bool isNight() {
    const int h = CLOCK::GET_CLOCK_HOURS();
    return g_set.from < g_set.to ? h >= g_set.from && h < g_set.to : h >= g_set.from || h < g_set.to;
}

// How much of the night is gone, 0 to 1. He is slow in the evening and fast before dawn.
float late() {
    if (!isNight()) return .3f;
    const float length = static_cast<float>((g_set.to - g_set.from + 24) % 24);
    return length > 0 ? std::clamp(((CLOCK::GET_CLOCK_HOURS() - g_set.from + 24) % 24 + CLOCK::GET_CLOCK_MINUTES() / 60.f) / length, 0.f, 1.f) : .5f;
}

// Peace after they got rid of him: some seven to eleven visits a night, however fast the game's clock runs
float relief() {
    const int minute = CLOCK::GET_MILLISECONDS_PER_GAME_MINUTE();
    const float night = ((g_set.to - g_set.from + 24) % 24) * 60 * (minute > 100 && minute < 60000 ? minute : 2000) / 1000.f;
    return std::clamp(night / mix(7, 11, late()) - 45, 20.f, 240.f) * rnd(.8f, 1.2f);
}

// Everything as it was without him
void leave() {
    remove();
    quiet(1.5f);
    g_fear = 0;
    g_mode = Mode::Away;
    g_summoned = g_hurry = false;
}

// The dark at the edges and the drone that grow with him
void feel(float want) {
    g_fear += std::clamp(want - g_fear, -.8f * g_dt, 1.4f * g_dt);
    if (g_fear > .02f && !playing(kStare)) play(kStare, "stare", 0, true);
    fade(kStare, g_fear * .8f, .05f);
}

// How loud each ear hears what comes from the heading FROM
void ears(float from, float* left, float* right) {
    const float r = -std::sin(from - me.yaw);
    *left = std::sqrt(std::max(.02f, (1 - r) / 2)), *right = std::sqrt(std::max(.02f, (1 + r) / 2));
}
// A sound with a file for each ear, on LEFT and the channel after it; and the same later, when they have turned
void both(Channel left, const std::string& name, float from, float loud) {
    float l, r;
    ears(from, &l, &r);
    play(left, name + "_l", loud * l), play(static_cast<Channel>(left + 1), name + "_r", loud * r);
}
void turn(Channel left, float from, float loud, float seconds) {
    float l, r;
    ears(from, &l, &r);
    fade(left, loud * l, seconds), fade(left + 1, loud * r, seconds);
}

bool woman() {
    const uint64_t model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, me.ped);  // GET_ENTITY_MODEL, all 64 bits of it
    return model == kLucia || (model != kJason && !PED::IS_PED_MALE(me.ped));
}

// Once through the scale, as if he were AWAY metres off: loud and close when he is far, a thread of sound out of the plains
// when he is near. It never comes from where he is, but the bones under it do.
void whistle(float away) {
    static bool hinted;
    constexpr struct { float over, loud; } kFar[] = {{62, .9f}, {42, .85f}, {24, .8f}, {-1, .8f}};
    int step = 0;
    while (away <= kFar[step].over) step++;
    const std::string take = rnd(0, 1) < .5f ? "a" : "b", name = std::string("whistle_") + (woman() ? "f" : "m") + std::to_string(step + 1) + take;
    g_whistleFrom += rnd(1.9f, 4.4f);  // from another side every time
    g_whistleLoud = kFar[step].loud * (me.indoors ? .7f : 1.f);
    both(kWhistleL, name, g_whistleFrom, g_whistleLoud);
    if (step >= 2 && him.shown) both(kBonesL, "beat_" + take, heading(me.at, him.at), g_bonesLoud = mix(.8f, .3f, away / kFar[1].over));
    g_whistleAt = g_now + rnd(18, 27);
    if (hinted || !him.shown) return;
    hinted = true;
    tell(tr("The quieter his whistle, the closer he is, and it never comes from where he stands. The bones do. A bullet slows him down, but then he comes back faster.",
            "Minél halkabb a füttye, annál közelebb jár, és sosem onnan szól, ahol van. A csontok igen. Ha rálősz, lelassul, de utána még gyorsabban jön."));
}

void bones(float loud) {
    both(kBonesL, "bones_" + std::to_string(1 + static_cast<int>(rnd(0, 3.99f))), heading(me.at, him.at), g_bonesLoud = loud);
}

// His feet, his breath and the sack on his back, from where he is, while he runs at them
void pant(bool on) {
    const float loud = on ? std::clamp(1.15f - him.dist / 45, 0.f, 1.f) : 0, from = heading(me.at, him.at);
    if (loud > .05f && !playing(kRushL)) both(kRushL, "rush", from, loud);
    turn(kRushL, from, loud, on ? .05f : .4f);
}

// He is not here any more, and comes again in SECONDS
void wait(double seconds) {
    if (him.shown) say("he was in sight for %.1f s; the game's gaits x%.2f x%.2f x%.2f", him.sight, g_trim[1], g_trim[2], g_trim[3]);
    hide();
    g_mode = Mode::Wait, g_next = g_now + seconds, g_tries = g_tosses = 0, g_hurry = false;
    g_hurt = g_rage = g_burst = g_tired = g_rest = 0, g_whistleLoud = 0;
}

// They got away from him
void lose() {
    const bool again = me.car.valid() && ++g_lost % 3;
    say("he lost them, %.0f m away", him.dist);
    wait(again ? rnd(14, 30) * mix(1.2f, .7f, late()) : relief());
    quiet(.6f, false);
    say("peace for %.0f s", g_next - g_now);
    if (g_summoned && !isNight()) leave();
}

void begin(bool summoned) {
    g_summoned = summoned, g_lost = 0;
    wait(0);
    say("he sets out, at %02d:%02d%s", CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES(), summoned ? ", called by the key" : "");
    for (const auto& k : kGaits)
        if (k.dict) clipReady(k.dict);
    clipReady(kUpDict);
    if (!make()) {
        if (summoned) showNotification("El Silbón: ?!");
        leave(), g_tonight = g_now + 60;
    }
}

void dawn() {
    say("dawn");
    vanish();
    leave();
    both(kWhistleL, woman() ? "whistle_f1a" : "whistle_m1a", me.yaw, .5f);  // loud is far
    tell(tr("Dawn. The whistling has stopped.", "Hajnalodik. A fütty elhallgatott."));
}

// Holds the player still and safe while they are in the sack
void hold(bool on) {
    ENTITY::FREEZE_ENTITY_POSITION(me.ped, on);
    ENTITY::SET_ENTITY_INVINCIBLE(me.ped, on);
    g_held = on;
}

void darkness(double until) {
    while (g_now < until) holdGameSaves(2000), frame();
}

// Takes the player to PLACE and keeps them over it until its ground is there and stays. FALSE when it never is.
bool carry(Vector3 place, double patience) {
    ENTITY::SET_ENTITY_COORDS(me.ped, up(place, 40), FALSE, FALSE, FALSE, FALSE, -1.f);
    float ground = 0;
    double steady = 0;
    for (const double end = g_now + patience; g_now < end;) {
        STREAMING::REQUEST_COLLISION_AT_COORD(place);
        darkness(g_now + .05);
        VhRayHit hit{};
        if (!rayDown(place.x, place.y, place.z + 4, place.z - 6, &hit)) {
            steady = 0;
            continue;
        }
        if (!steady || std::fabs(hit.pos.z - ground) > .05f) steady = g_now, ground = hit.pos.z;
        if (g_now - steady < (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(me.ped) ? 1.5 : 6)) continue;
        ENTITY::SET_ENTITY_COORDS(me.ped, vec(place.x, place.y, ground + .05f), FALSE, FALSE, FALSE, FALSE, -1.f);
        darkness(g_now + .7);
        say("carried to %.0f %.0f, ground at %.1f", place.x, place.y, ground);
        return true;
    }
    say("the ground at %.0f %.0f did not load", place.x, place.y);
    return false;
}

void sack(const char* how) {
    say("caught: %s, at %.0f %.0f %.0f", how, me.at.x, me.at.y, me.at.z);
    const Vector3 was = me.at;
    const double dark = g_now;
    g_black = 1, g_fear = 0;
    quiet(.05f);
    play(kVoice, "caught", 1);
    hold(true);
    frame(), frame();
    hide();
    for (; g_now < dark + .22; frame()) g_face = .02f + static_cast<float>(g_now - dark) * 2.2f;
    g_face = 0;
    darkness(dark + .9);
    remove();
    play(kSack, "sack", 1);
    if (me.car.valid()) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me.ped, FALSE, FALSE);  // out of the car

    const int64_t has = moneyGet(VH_MONEY_WALLET), cut = std::min(has, std::clamp<int64_t>(has / 5, 50, 5000));
    const bool took = has > 0 && moneyAdd(VH_MONEY_WALLET, -cut);
    say("money: %lld in the wallet, %lld taken", static_cast<long long>(has), static_cast<long long>(took ? cut : 0));

    bool there = false;
    for (int i = 0, first = static_cast<int>(rnd(0, 2.99f)); i < 2 && !there; i++) {
        const float* p = kSwamp[(first + i) % 3];
        there = carry(vec(p[0], p[1], p[2]), i ? 12 : 22);
    }
    if (!there && !carry(was, 10)) ENTITY::SET_ENTITY_COORDS(me.ped, up(was, -.9f), FALSE, FALSE, FALSE, FALSE, -1.f);
    CLOCK::SET_CLOCK_TIME(5, 40, 0, FALSE);
    darkness(dark + 11.2);

    hold(false);
    const bool clip = clipReady(kUpDict);
    if (clip) playClip(me.ped, kUpDict, kUpClip, false);
    for (const double begun = g_now; g_black > 0; frame()) g_black = std::max(0.f, 1 - static_cast<float>(g_now - begun) / 3.2f);
    char text[200];
    if (took) snprintf(text, sizeof(text), tr("He counted your bones, and kept $%lld.", "Megszámolta a csontjaidat, és elvitt %lld dollárt."), static_cast<long long>(cut));
    else snprintf(text, sizeof(text), "%s", tr("He counted your bones, and let you go.", "Megszámolta a csontjaidat, aztán itt hagyott."));
    tell(text);
    if (clip) {
        for (const double end = g_now + 1.5; g_now < end;) frame();
        TASK::CLEAR_PED_TASKS(me.ped, TRUE, FALSE);
    }
    leave();
    g_tonight = g_now + 240;  // should the clock not have moved
}

// A dog smells him: while one is near, and a little after, he comes no closer.
bool dogNear() {
    static double ask, until;
    static bool hinted;
    if (g_now >= ask) {
        ask = g_now + .5;
        Entity peds[48];
        const int n = std::min(48, g_near(VH_WORLD_PEDS, &me.at, 25, peds, 48));
        for (int i = 0; i < n; i++) {
            const uint64_t model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, peds[i]);
            if (std::find(std::begin(kDogs), std::end(kDogs), model) == std::end(kDogs) || ENTITY::IS_ENTITY_DEAD(peds[i])) continue;
            if (g_now > until) say("a dog is near");
            until = g_now + 20;
        }
    }
    if (g_now > until) return false;
    if (him.shown && !hinted) {
        hinted = true;
        tell(tr("The dog smells him. As long as it is with you, he keeps his distance.", "A kutya megérezte. Amíg veled van, nem mer közel jönni."));
    }
    return true;
}

// On the road ahead of a moving car: at its edge, the next time in the middle of it
bool roadAhead(Vector3* place) {
    const Vector3 way = vec(me.way.x / me.speed, me.way.y / me.speed, 0);
    const float d = std::clamp(me.speed * 5, 70.f, 160.f) * rnd(.7f, 1);
    Vector3 at = vec(me.at.x + way.x * d, me.at.y + way.y * d, me.at.z);
    alignas(16) Vector3 node{};
    alignas(16) float nodeWay[4] = {};
    if (PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(nodeWay), 1, 3.f, FALSE) && flat(node, at) < 30) at = node;
    if (g_lost % 2 == 0) at.x -= way.y * 3.5f * him.side, at.y += way.x * 3.5f * him.side;
    if (!groundAt(at.x, at.y, d, place) || flat(*place, me.at) < 45) return false;
    return flat(*place, me.at) > 110 || !inView(*place);  // a bend or a rise hides how he gets there, or the night does
}

// He comes into the world, where they do not see it.
void appear() {
    if (!make()) return leave(), void(g_tonight = g_now + 60);
    Vector3 place;
    bool walls = false;
    if (me.car.valid() && me.speed > 6) {
        if (!roadAhead(&place)) {
            if (++g_tries > 200) g_tries = 0, g_next = g_now + 4;
            return;
        }
    } else if (!seek(g_summoned ? 36 : me.indoors ? 30 : mix(95, 60, late()), g_tries, &place)) {
        if (g_tries < 300) return;
        const Vector3 back = ahead(me.yaw + kPi + rnd(-.5f, .5f));  // there is no such place: he comes through the walls
        place = vec(me.at.x + back.x * 25, me.at.y + back.y * 25, me.at.z - 1), walls = true;
        if (onScreen(up(place, .3f)) || onScreen(up(place, 2.3f))) return;
    }
    put(place);
    if (walls) haunt(6);
    g_mode = Mode::Hunt, g_until = g_now + mix(90, 180, late());
    g_whistleAt = g_now + .1, g_bonesAt = g_breathAt = g_now + 4;
    say("he is here: %.0f m away at %.0f %.0f %.0f%s", him.dist, place.x, place.y, place.z, walls ? ", in the walls" : "");
    if (!g_summoned) return;
    char text[80];
    snprintf(text, sizeof(text), "El Silbón: %.0f m", him.dist);
    showNotification(text);
}

// Have they just shot him? He takes no harm, so the game has nothing to tell: a shot, and the camera looks at him.
bool struck() {
    static double last;
    if (!him.seen || g_now < last + .25 || !PED::IS_PED_SHOOTING(me.ped)) return false;
    const Vector3 way = ahead(me.yaw);
    const float x = him.at.x - me.cam.x, y = him.at.y - me.cam.y, away = x * way.x + y * way.y;
    const float high = me.cam.z + away * std::tan(me.pitch) - him.at.z;
    if (away < 0 || std::fabs(x * way.y - y * way.x) > .4f + away * .01f || high < -.2f || high > 2.7f) return false;
    last = g_now;
    return true;
}

// He clutches his wounds, longer for more of them. Once that is over he comes as he never did.
void wound() {
    if (g_now < g_rage) return;
    if (g_hurt) return void(g_hurt = std::min(g_hurt + 1.5, g_hurtFrom + 8));
    say("shot from %.0f m: he clutches his wounds", him.dist);
    g_hurtFrom = g_now, g_hurt = g_now + 4, g_burst = 0;
    play(kVoice, "hurt", std::clamp(1.1f - him.dist / 90, .3f, 1.f));
}

float ease(float t) { return t = std::clamp(t, 0.f, 1.f), t * t * (3 - 2 * t); }

// The car with them in it goes up over his head, and away.
void toss() {
    const Entity car = me.car;
    const Vector3 first = ENTITY::GET_ENTITY_COORDS(car, FALSE), from = him.at;
    auto room = [&](Vector3 a, Vector3 b) {  // how far the car may go from A to B
        VhRayHit hit{};
        return g_ray(&a, &b, VH_RAY_ALL, car, VH_RAY_THROUGH_GLASS, &hit) == 1 && !(hit.entity == him.ped) ? dist(hit.pos, a) : dist(a, b);
    };
    const float lift = std::clamp(room(first, up(first, 4.5f)) - 1, 0.f, 2.7f);  // his palms are 2.9 m up; a roof may be lower
    say("he takes the car, at %.0f km/h", me.speed * 3.6f);
    g_tosses++, g_burst = 0;
    quiet(.2f);
    halt();
    play(kVoice, "lift", 1);
    Vector3 at = first, slide = me.way, way = ahead(heading(from, first));
    float rose = 0;
    bool aimed = false;
    for (const double begun = g_now; g_now < begun + 1.95; frame()) {
        seePlayer();
        if (!ENTITY::DOES_ENTITY_EXIST(car)) return void(g_pose = nullptr);
        const float t = static_cast<float>(g_now - begun), high = ease((t - .35f) / 1), under = lift > 2 ? ease((t - .75f) / .65f) : 0;  // he steps under it once it is over his head
        const float slower = std::max(0.f, 1 - 7 * g_dt);  // the way it had goes on for a few metres
        slide = vec(slide.x * slower, slide.y * slower, 0);
        at = vec(at.x + slide.x * g_dt, at.y + slide.y * g_dt, first.z + lift * high);
        if (t > 1.2f && !aimed) {  // the longest free way, rather where he looks
            aimed = true;
            const float yaw = heading(from, first);
            float most = -1;
            for (int i = 0; i < 12; i++) {
                const Vector3 to = ahead(yaw + i * kPi / 6);
                const float free = room(at, vec(at.x + to.x * 28, at.y + to.y * 28, at.z)) + 6 * std::cos(i * kPi / 6);
                if (free > most) most = free, way = to;
            }
        }
        him.at = vec(mix(from.x, first.x, under) + at.x - first.x, mix(from.y, first.y, under) + at.y - first.y, him.at.z);
        VhRayHit hit{};
        if (rayDown(him.at.x, him.at.y, him.at.z + 1, him.at.z - 1.5f, &hit) && !hit.entity.valid()) him.at.z = hit.pos.z;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(him.ped, up(him.at, him.root), FALSE, FALSE, FALSE, 0.f);
        turnTo(heading({}, way), 6);
        const Vector3 is = ENTITY::GET_ENTITY_COORDS(car, FALSE);
        auto pull = [](float d) { return std::clamp(d * 9, -9.f, 9.f); };
        ENTITY::SET_ENTITY_VELOCITY(car, vec(slide.x + pull(at.x - is.x), slide.y + pull(at.y - is.y), pull(at.z - is.z)));
        rose = is.z - first.z;
        g_pose = t < .8f ? &kReach : &kLift;
        feel(.6f);
    }
    if (rose < lift * .4f) {
        say("the car does not come up: %.1f of %.1f m", rose, lift);
        return g_pose = nullptr, me.car.valid() ? sack("pulled out of the car") : void();
    }
    g_pose = &kReach;
    ENTITY::SET_ENTITY_VELOCITY(car, vec(way.x * 14, way.y * 14, 6.5f));
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(car, vec(-way.y * 2, way.x * 2, 0));  // it rolls over its front
    say("the car flies, from %.1f m up", rose);
    him.was = him.at, g_rest = g_now + 4;
    for (const double end = g_now + .7; g_now < end; frame()) seePlayer();
    g_pose = nullptr;
}

void chase(bool barred) {
    if (!him.ghost) him.at = up(ENTITY::GET_ENTITY_COORDS(him.ped, FALSE), -him.root);
    watch();
    const Vector3 to = ahead(heading(him.at, me.at));
    const float away = me.way.x * to.x + me.way.y * to.y;  // how fast they leave him behind, m/s
    const bool driving = me.car.valid() && me.speed > 6;
    if (!him.seen && (him.dist > (away > 5 ? 130 : 200) || (g_now > g_until && him.dist > 25))) return lose();

    if (struck()) wound();
    if (g_hurt && g_now > g_hurt) {
        say("he comes for them now, from %.0f m", him.dist);
        g_hurt = 0, g_rest = g_now + 1, g_rage = g_rest + 12, g_tired = g_rage + 5, g_until = std::max(g_until, g_rage);  // he screams, he runs, and then he has to walk
        play(kVoice, "rage", std::clamp(1.2f - him.dist / 90, .4f, 1.f));
    }
    const bool hurt = g_hurt > 0, rage = g_now < g_rage;
    const float level = std::fabs(him.at.z + 1 - me.at.z);
    if (!barred && !hurt && g_now > g_rest && level < 3) {
        if (!me.car.valid() && him.dist < 1.6f && level < 2) return sack(rage ? "run down" : "on foot");
        if (me.car.valid() && std::min(him.dist, flat(him.at, ENTITY::GET_ENTITY_COORDS(me.car, FALSE))) < (me.speed > 12 ? 2.4f : 3.3f)) return g_tosses < 2 ? toss() : sack("pulled out of the car");
    }

    float want = std::clamp(away + (him.seen ? mix(1.4f, 2.6f, late()) : mix(1.9f, 3.6f, late())), 1.9f, 6.f), least = .35f;
    if (barred || g_now < g_rest || (driving && away < 0)) want = 0;  // a car that comes at him he waits for
    else if (hurt) want = g_now < g_hurtFrom + .8 ? 0 : .9f;
    else if (rage) want = 10.5f, least = .7f;
    else if (g_hurry) want = 6.8f;
    else if (g_now < g_tired) want = 1.9f;
    else if (him.dist < 14 || g_burst) {
        if (!g_burst) say("he runs at them"), g_burst = g_now + 7;
        want = 6.8f;
        if (g_now > g_burst) g_burst = 0, g_tired = g_now + 5;
    }
    pant(want > 6.5f && him.dist < 45);
    if (hurt || rage || (want > 6.5f && him.dist < 45)) g_whistleLoud = g_bonesLoud = 0;  // not a sound
    else {
        if (g_now > g_whistleAt) whistle(him.dist);
        if (g_now > g_bonesAt && !playing(kBonesL)) {
            if (him.dist < 28) bones(mix(.7f, .15f, him.dist / 28));
            g_bonesAt = g_now + rnd(2, 5);
        }
        if (!him.seen && him.dist < 9 && g_now > g_breathAt) play(kVoice, "breath", .5f), g_breathAt = g_now + 20;
    }
    him.tilt = std::clamp(him.tilt + (him.faced && !hurt && !rage ? 8 : -60) * g_dt, 0.f, 30.f);
    g_pose = hurt ? &kWounded : nullptr;
    feel(std::clamp((him.faced ? .95f : him.seen ? .75f : .55f) * (1.1f - him.dist / 50), rage ? .4f : 0.f, 1.f));
    stride(want, least);
}

void hunt() {
    if (him.ped.valid() && !ENTITY::DOES_ENTITY_EXIST(him.ped)) say("the game took him away"), remove(), wait(30);
    if (him.own && !him.told && g_now > him.made + 5) him.told = true, g_went(1);
    const bool barred = dogNear() || me.adrift;  // a dog is with them, or they are in the air or on the water
    turn(kWhistleL, g_whistleFrom, g_whistleLoud, .2f);
    if (him.shown) turn(kBonesL, heading(me.at, him.at), g_bonesLoud, .05f);
    if (g_mode == Mode::Hunt) return chase(barred);
    feel(0);
    if (barred && g_next < g_now + 5) whistle(100), g_next = g_now + rnd(40, 70);  // far off, now and then
    if (!barred && g_now > g_next) appear();
}

// ---- The script and the key ----

std::atomic<int> g_press;  // 1 the key, 2 with Shift

void key(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (g_set.key && static_cast<int>(vk) == g_set.key && !wasDown && !isUp) g_press = GetAsyncKeyState(VK_SHIFT) < 0 ? 2 : 1;
}

// May he hunt now? Not in a cutscene, a menu, or while the player is dead; in a mission only when the key called him.
bool mayHunt(bool called) {
    static double ask, since, longest = 60;
    static bool mission;
    static uint32_t stuck = VH_STATE_SWITCHING | VH_STATE_CUTSCENE | VH_STATE_SHOP_MENU;  // ViceHook itself has not proven these
    if (g_now >= ask) {
        ask = g_now + .5;
        VhFlow f{};
        mission = getFlowState(&f) && f.running && !f.ticking;
    }
    uint32_t busy = g_state(nullptr) & ~VH_STATE_PHONE;
    stuck &= busy;
    if (g_now > 120) busy &= ~stuck;  // one that has been on in every frame of two minutes says nothing
    if (!busy && (!mission || called || g_summoned)) return since = 0, true;
    if (called) showNotification(tr("El Silbón: not now", "El Silbón: most nem lehet")), say("called by the key, but the player is not free: state %x", busy);
    if (!since) since = g_now, longest = 60;
    if (g_now > since + longest) longest *= 4, say("not free for %.0f s: state %x%s", g_now - since, busy, mission ? ", a mission" : "");
    if (g_mode != Mode::Away && g_now > since + .5) {  // a hitch of the game is no reason to go
        say("he has to wait: %s, state %x", busy ? "the player is not free" : "a mission runs", busy);
        if (!busy && him.seen) blink(hide);
        leave();
    }
    if (g_tonight) g_tonight = std::max(g_tonight, g_now + 12);
    return false;
}

void script() {
    g_set.read();
    say("the hunt " EL_VERSION " with ViceHook %06x: from %d to %d, key %d", getHookVersion(), g_set.from, g_set.to, g_set.key);
    if (!g_ray || !g_screen || !g_state || !g_near) {
        say("ViceHook is too old: 0.32.0 or newer is needed");
        showNotification(tr("El Silbón needs ViceHook 0.32.0 or newer", "El Silbónhoz a ViceHook 0.32.0 vagy újabb kell"));
        for (;;) WAIT(1000);
    }
    while (g_state(nullptr) & (VH_STATE_NOT_READY | VH_STATE_LOADING)) WAIT(250);
    WAIT(3000);
    if (HMODULE dll = GetModuleHandleW(L"ElSilbon.dll")) {
        g_figure = reinterpret_cast<int (*)()>(GetProcAddress(dll, "ElSilbon_Figure"));
        g_went = reinterpret_cast<void (*)(int)>(GetProcAddress(dll, "ElSilbon_Went"));
    }
    if (!g_went) g_figure = nullptr;
    if (g_figure && g_figure() == 1) g_went(1);
    say("the world runs, his figure is %s", g_figure && g_figure() == 1 ? "in the game" : "not in the game: a stand-in will come");
    makePictures();
    startHushTimer();
    for (;;) {
        frame();
        seePlayer();
        const int press = g_press.exchange(0);
        if (!mayHunt(press == 1)) continue;
        const bool night = isNight();
        if (g_mode == Mode::Away) {
            if (!night) g_tonight = 0;
            else if (!g_tonight) g_tonight = g_now + rnd(8, 35);
            if (press == 1 || (night && g_now > g_tonight)) begin(press == 1);
            continue;
        }
        if (!night && !g_summoned) {
            dawn();
            continue;
        }
        if (press == 2) {
            say("sent away by the key");
            watch(), vanish(), leave();
            g_tonight = g_now + 180;
            continue;
        }
        if (press == 1) g_hurry = true, g_next = std::min(g_next, g_now);
        hunt();
    }
}

// Before ViceHook reloads its plugins: the game as it was
void unload() {
    if (g_held) hold(false);
    remove();
    endHushTimer();
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t path[4096];
        const DWORD n = GetModuleFileNameW(module, path, 4096);
        g_home.assign(path, n);
        g_home.erase(g_home.find_last_of(L'\\') + 1);
        g_home += L"ElSilbon\\";
        scriptRegister(module, script);
        keyboardHandlerRegister(key);
        unloadHandlerRegister(module, unload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(key);
        scriptUnregister(module);
    }
    return TRUE;
}
