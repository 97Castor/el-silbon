// El Silbon hunts: ElSilbon.asi, a plugin for ViceHook 0.32 or newer. ElSilbon.dll beside it puts his figure into the game.
//
// From nine in the evening to four in the morning he comes nearer step by step: far off, at the edge of sight, close,
// right behind the player. He never moves while he can be seen. Looked at, he stands and stares; stared down, he is gone
// in a blink and has to start from farther. When nobody looks he takes a step, and at once if they have just looked away;
// with every step his whistle gets quieter. At the end there is no sound at all, and he runs. Who turns round in time
// stops him at arm's length; who does not goes into the sack.
#include <atomic>

#include "dogs.h"
#include "game.h"

namespace {

constexpr uint64_t kHim = 0xFB75855BEE950259ull;      // el_silbon
constexpr uint64_t kStandIn = 0xE020EF3A1A48776Full;  // a_m_x_aa_vagrant_mixed_mixed_low_00: when his own figure is not in the game
constexpr int kHead = 21030;                          // SKEL_HEAD
constexpr uint32_t kRunDict = 0xA3AFFAB4, kRunClip = 0xE61DC582;  // gameplay@sports@am_football@proto@loco@male@normal@am_football@sprint, move
constexpr uint32_t kUpDict = 0xFC0BAAB5, kUpClip = 0x44E21C90;    // ambient@scenarios@shared@on_ground@getup@fromass@male_a@base, base

constexpr float kOutdoors[] = {95, 60, 36, 20, 10};  // metres from the player at each step
constexpr float kIndoors[] = {0, 0, 0, 8, 4.5f};     // 0: outside somewhere, only heard
constexpr float kSwamp[][3] = {{-3990.f, -3000.f, 5.f}, {-5282.f, -2947.3f, 3.5f}, {-4840.1f, -3401.9f, 2.9f}};  // dry ground in Grassrivers

const char* tr(const char* english, const char* hungarian) {
    static const bool hu = GetUserDefaultUILanguage() == 0x040E;
    return hu ? hungarian : english;
}
void tell(const char* text) {
    if (!hudHint("El Silbón", text, 9)) showNotification(text);
}

// ---- The player ----

struct {
    Ped ped;
    Entity car;          // the one they sit in, none on foot
    Vector3 at, eyes;    // the middle of the body, 1 m over the feet
    Vector3 cam, way;    // the camera, and how they move, m/s
    float yaw, speed;    // where the camera looks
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
    me.yaw = CAM::GET_GAMEPLAY_CAM_ROT(2).z;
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
    bool shown;          // he stands (or runs) at AT; else he is hidden
    bool seen, faced;    // on the screen with nothing in between; in the middle of it, and near enough to stare
    Vector3 at;          // his feet
    float root, dist, side = 1, tilt;  // his middle over his feet; metres from the player; his head: which way, how far
    double made;
    float sight, stared;  // seconds in sight, and in the middle of the picture, since he stands here: for the log
} him;

void hide() {
    if (him.ped.valid()) ENTITY::SET_ENTITY_VISIBLE(him.ped, FALSE);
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
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    hide();
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(him.ped, TRUE, TRUE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, FALSE, FALSE, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(him.ped, TRUE);
    ENTITY::SET_ENTITY_LOD_DIST(him.ped, 300);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(him.ped, TRUE);
    PED::SET_PED_CAN_RAGDOLL(him.ped, FALSE);
    TASK::TASK_STAND_STILL(him.ped, -1);
    AUDIO::STOP_PED_SPEAKING(him.ped, TRUE);
    say("%s is in the world, hidden", him.own ? "he" : "his stand-in");
    seePlayer();
    return true;
}

void put(Vector3 ground) {
    static bool measured;
    if (him.tilt > 0) pedBoneRotationClear(him.ped, kHead), him.tilt = 0;
    him.at = ground;
    ENTITY::SET_ENTITY_COORDS(him.ped, up(ground, g_set.height), FALSE, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(him.ped, heading(ground, me.at));
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(him.ped, TRUE);
    const float root = ENTITY::GET_ENTITY_COORDS(him.ped, FALSE).z - ground.z;
    him.root = root > .4f && root < 2 ? root : 1;
    him.shown = true, him.dist = flat(ground, me.at), him.sight = him.stared = 0;
    if (!measured) measured = true, say("his middle is %.2f m over the ground", root);
}

// One clip on PED, as the game's own scripts play one: the native reads a block of settings.
void playClip(Ped ped, uint32_t dict, uint32_t clip, bool loop) {
    alignas(16) uint8_t block[0x100] = {};
    auto set = [&](int at, auto v) { memcpy(block + 8 + at, &v, sizeof(v)); };
    set(0, dict), set(4, clip), set(12, 1.f), set(16, 1.f), set(24, .125f), set(28, .125f), set(32, -1);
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
    if (him.shown && g_set.light > 0 && him.dist < 130) {  // a little cold light on his face and chest, or he is black on black
        const Vector3 to = ahead(heading(him.at, me.at));
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(him.at.x + to.x * 1.5f, him.at.y + to.y * 1.5f, him.at.z + 1.4f), 150, 175, 215, 4.5f, g_set.light);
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
        if (him.dist < 75 && std::fabs(x - .5f) < .24f && std::fabs(y - .5f) < .4f) return him.faced = true, void(him.stared += g_dt);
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

// Looks for a place about D metres from the player, behind their back and in plain view once they turn round. A few tries
// a frame; the longer it takes, the farther from D and from their back it may be.
bool seek(float d, int& tries, Vector3* out) {
    for (int i = 0; i < 3; i++) {
        const float loose = std::min(1.f, tries++ / 90.f);
        const Vector3 to = ahead(me.yaw + kPi + rnd(-1, 1) * (1.2f + .4f * loose));
        const float away = d * rnd(.85f - .3f * loose, 1.15f);
        Vector3 g;
        if (!groundAt(me.at.x + to.x * away, me.at.y + to.y * away, away, &g) || onScreen(up(g, .3f)) || onScreen(up(g, 2.3f)) || !roomAt(g)) continue;
        if (!clear(me.eyes, up(g, 1.5f)) || !clear(me.eyes, up(g, 2.2f))) continue;
        return *out = g, true;
    }
    return false;
}

// ---- The hunt ----

enum class Mode { Away, Stalk, Hush, Rush } g_mode = Mode::Away;
int g_stage;                // the step he is at: -1 nowhere yet, 0 far, 4 right behind them
double g_next;              // when the next thing happens
double g_whistleAt;
bool g_breath;              // still to come at the last step
float g_stare;              // how long they have looked him in the eye
bool g_noticed;             // they have, and long enough to know it: when they look away he comes
int g_tries, g_passes;      // passes: how often they drove past him
int g_breakdowns;           // tonight
bool g_summoned, g_hurry;   // by the key: at any hour, and the next step at once
double g_tonight;           // when he sets out this night, 0 by day
Entity g_deadCar;           // the car whose engine he stopped
bool g_held;                // the player is held still in the sack

struct {
    Vector3 from;
    float length = 0, speed = 6, eye = 0;  // eye: how long he was seen while he ran
    int tries = 0, rounds = 0;
    double end = 0;
} run;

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

// Between two steps
float pause() {
    static double first = g_now + 150;  // his first visit is slower: there is a rule to be learned
    return mix(17, 7, late()) * rnd(.8f, 1.25f) * (g_now < first ? 1.35f : 1.f);
}

// Peace after they got rid of him: as long as it takes for six to ten visits a night, however fast the game's clock runs
float relief() {
    const int minute = CLOCK::GET_MILLISECONDS_PER_GAME_MINUTE();
    const float night = ((g_set.to - g_set.from + 24) % 24) * 60 * (minute > 100 && minute < 60000 ? minute : 2000) / 1000.f;
    return std::clamp(night / mix(6, 10, late()) - 5 * mix(17, 7, late()), 20.f, 240.f) * rnd(.8f, 1.2f);
}

void fixCar() {
    if (g_deadCar.valid() && ENTITY::DOES_ENTITY_EXIST(g_deadCar)) {
        VEHICLE::SET_VEHICLE_UNDRIVEABLE(g_deadCar, FALSE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(g_deadCar, TRUE, TRUE, FALSE);
        VEHICLE::SET_VEHICLE_LIGHTS(g_deadCar, 0);
    }
    g_deadCar = {};
}

// Everything as it was without him
void leave() {
    remove();
    fixCar();
    quiet(1.5f);
    g_fear = 0;
    g_mode = Mode::Away;
    g_summoned = g_hurry = false;
}

// The dark at the edges and the drone that grow while he stares
void feel(float want) {
    g_fear += std::clamp(want - g_fear, -.8f * g_dt, 1.4f * g_dt);
    if (g_fear > .02f && std::none_of(g_sounds.begin(), g_sounds.end(), [](const Sound& s) { return s.channel == kStare; })) play(kStare, "stare", 0, true);
    fade(kStare, g_fear * .8f, .05f);
}

void ears(float* left, float* right) {
    const float r = -std::sin(heading(me.at, him.at) - me.yaw);
    *left = std::sqrt(std::max(.02f, (1 - r) / 2)), *right = std::sqrt(std::max(.02f, (1 + r) / 2));
}

void whistle(int step) {
    static bool hinted;
    constexpr int kTake[] = {1, 2, 3, 4, 4};
    constexpr float kLoud[] = {.9f, .8f, .75f, .7f, .45f};
    play(kWhistle, "whistle_" + std::to_string(kTake[step]) + (rnd(0, 1) < .5f ? "a" : "b"), kLoud[step] * (me.indoors ? .7f : 1.f));
    if (hinted) return;
    hinted = true;
    tell(tr("The quieter his whistle, the closer he is. Find him and stare him down: he cannot move while you watch.",
            "Minél halkabb a füttye, annál közelebb jár. Keresd meg, és nézz vele farkasszemet: amíg látod, nem mozdul."));
}

void bones(float loud) {
    const std::string name = "bones_" + std::to_string(1 + static_cast<int>(rnd(0, 3.99f)));
    float l, r;
    ears(&l, &r);
    play(kBonesL, name + "_l", loud * l), play(kBonesR, name + "_r", loud * r);
}

// They got rid of him for now
void relieve() {
    g_mode = Mode::Stalk, g_stage = -1, g_tries = g_passes = 0, g_stare = 0, g_noticed = false, g_whistleAt = 0, g_breath = false;
    g_next = g_now + relief();
    quiet(.6f, false);
    fixCar();
    say("peace for %.0f s", g_next - g_now);
    if (g_summoned && !isNight()) leave();
}

void begin(bool summoned) {
    g_mode = Mode::Stalk, g_summoned = summoned, g_hurry = summoned;
    g_stage = summoned ? 1 : -1, g_tries = g_passes = 0, g_stare = 0, g_noticed = false, g_whistleAt = 0, g_breath = false;
    g_next = g_now;
    say("he sets out, at %02d:%02d%s", CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES(), summoned ? ", called by the key" : "");
    clipReady(kRunDict), clipReady(kUpDict);
    if (!make()) {
        if (summoned) showNotification("El Silbón: ?!");
        leave(), g_tonight = g_now + 60;
    }
}

void dawn() {
    say("dawn");
    vanish();
    leave();
    play(kWhistle, "whistle_1a", .35f);  // loud is far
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
    fixCar();
    play(kWhistle, "sack", 1);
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

// A dog smells him: while one is near, and a little after, he keeps away.
bool dogNear() {
    static double ask, until;
    static bool hinted;
    if (g_now >= ask) {
        ask = g_now + .5;
        Entity peds[48];
        const int n = std::min(48, g_near(VH_WORLD_PEDS, &me.at, 25, peds, 48));
        for (int i = 0; i < n; i++) {
            const uint64_t model = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, peds[i]);  // GET_ENTITY_MODEL, all 64 bits of it
            if (std::find(std::begin(kDogs), std::end(kDogs), model) == std::end(kDogs) || ENTITY::IS_ENTITY_DEAD(peds[i])) continue;
            if (g_now > until) say("a dog is near");
            until = g_now + 20;
        }
    }
    if (g_now > until) return false;
    if (g_stage > 0 && !hinted) {
        hinted = true;
        tell(tr("The dog smells him. As long as it is with you, he keeps his distance.", "A kutya megérezte. Amíg veled van, nem mer közel jönni."));
    }
    return true;
}

// He is at step STAGE from now on: at PLACE, or only heard when there is none.
void move(int stage, const Vector3* place) {
    if (him.shown) say("he was in sight for %.1f s, looked at for %.1f s", him.sight, him.stared);
    g_stage = stage, g_tries = 0, g_stare = 0, g_noticed = false, g_hurry = false;
    auto go = [&] { place ? put(*place) : hide(); };
    const bool dark = him.seen;
    dark ? blink(go) : go();
    g_next = g_now + pause();
    g_whistleAt = g_now + (stage < 2 ? .1 : rnd(.9f, 1.8f));
    g_breath = stage == 4;
    if (stage >= 2) bones(stage == 2 ? .3f : stage == 3 ? .5f : .7f);
    if (place) say("step %d%s: %.0f m away at %.0f %.0f %.0f, the next in %.0f s", stage, dark ? " in a blink" : "", him.dist, place->x, place->y, place->z, g_next - g_now);
    else say("step %d%s: only heard, the next in %.0f s", stage, dark ? " in a blink" : "", g_next - g_now);
    if (g_summoned) {
        char text[80];
        if (place) snprintf(text, sizeof(text), "El Silbón: %.0f m", him.dist);
        showNotification(place ? text : "El Silbón: ...");
    }
}

void hush() {
    say("silence");
    him.seen ? blink(hide) : hide();  // without the sound of his going: he has not gone
    quiet(.4f);
    g_mode = Mode::Hush, g_whistleAt = 0, g_breath = false, g_hurry = false;
    g_next = g_now + rnd(1.3f, 2.4f);
    run = {};
}

void stalk() {
    watch();
    if (him.shown && !him.seen && g_stage >= 3 && him.dist < 1.6f && std::fabs(him.at.z + 1 - me.at.z) < 1.5f) return sack("backed into him");

    if (him.faced) {
        const float enough = mix(3, 5, late());
        g_stare += g_dt, g_next += g_dt;  // no step while they look
        him.tilt = std::max(him.tilt, 30 * std::min(1.f, g_stare / enough));
        pedBoneRotationSet(him.ped, kHead, 0, 0, him.side * him.tilt);
        if (g_stare > enough || him.dist < 3) {
            say("stared down from %.0f m", him.dist);
            vanish();
            quiet(.3f, false);
            g_stage = std::max(-1, g_stage - 3), g_stare = 0, g_noticed = false, g_tries = 0, g_whistleAt = 0, g_breath = false;
            g_next = g_now + pause() * 2.2f;
        }
        g_noticed |= g_stare > .5f;
    } else g_stare = std::max(0.f, g_stare - g_dt * .5f);
    if (g_noticed && !him.seen) g_noticed = false, g_next = std::min<double>(g_next, g_now + rnd(.7f, 1.8f));
    feel(him.faced ? mix(1, .45f, std::min(1.f, him.dist / 75)) : him.seen && him.dist < 25 ? .35f : g_stage == 4 ? .2f : 0);

    if (g_now < g_next || (him.faced && !g_hurry)) return;
    if (g_stage >= 4) return hush();
    if (him.seen && !g_hurry && g_now < g_next + 4) return;  // seen for so long that it takes a blink
    const int stage = g_stage + 1;
    const float d = (me.indoors ? kIndoors : kOutdoors)[stage];
    Vector3 place;
    if (!make()) return leave(), void(g_tonight = g_now + 60);
    if (d > 0 && seek(d, g_tries, &place)) return move(stage, &place);
    if (d <= 0 || g_tries > 300) move(stage, nullptr);
}

// The car loses its engine and its lights, and he breathes in the back.
void breakdown() {
    say("the engine dies");
    g_breakdowns++;
    g_deadCar = me.car;
    play(kVoice, "breath", 1);
    blink([] {
        VEHICLE::SET_VEHICLE_LIGHTS(g_deadCar, 1);
        VEHICLE::SET_VEHICLE_ENGINE_ON(g_deadCar, FALSE, TRUE, TRUE);
        VEHICLE::SET_VEHICLE_UNDRIVEABLE(g_deadCar, TRUE);
    });
    g_stage = 4, g_whistleAt = 0, g_breath = false;
    g_next = g_now + rnd(6, 9);
}

// A moving car leaves him behind, so he stands on the road ahead: at its edge, then in the middle of it, and then the car dies.
void drive() {
    watch();
    const Vector3 way = vec(me.way.x / me.speed, me.way.y / me.speed, 0);
    feel(him.faced ? .6f : 0);
    if (him.shown) {
        const float before = (him.at.x - me.at.x) * way.x + (him.at.y - me.at.y) * way.y;
        if (before > std::max(13.f, me.speed * .45f)) return;
        if (before > 0) {
            g_passes++, g_stage = std::max(g_stage, g_passes);
            say("driven past him, %d times", g_passes);
        }
        vanish();
        g_tries = 0, g_next = g_now + (g_breakdowns ? rnd(24, 44) : rnd(9, 16)) * mix(1.2f, .7f, late());
        return;
    }
    if (g_now < g_next) return;
    if (g_passes >= 2 + 3 * g_breakdowns) return breakdown();
    if (!make()) return leave(), void(g_tonight = g_now + 60);
    const float d = std::clamp(me.speed * 5, 70.f, 160.f) * rnd(.7f, 1);
    Vector3 at = vec(me.at.x + way.x * d, me.at.y + way.y * d, me.at.z), ground;
    alignas(16) Vector3 node{};
    alignas(16) float nodeWay[4] = {};
    if (PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(nodeWay), 1, 3.f, FALSE) && flat(node, at) < 30) at = node;
    if (!g_passes) at.x -= way.y * 3.5f * him.side, at.y += way.x * 3.5f * him.side;
    if (++g_tries > 200) return void((g_tries = 0, g_next = g_now + 4));
    if (!groundAt(at.x, at.y, d, &ground) || flat(ground, me.at) < 45) return;
    const bool open = inView(ground);
    if (open && flat(ground, me.at) < 110 && g_tries < 60) return;  // a bend or a rise would hide how he gets there
    if (open) blink([&] { put(ground); });
    else put(ground);
    g_tries = 0;
    whistle(g_passes ? 3 : 2);
    say("on the road, %.0f m ahead at %.0f km/h", him.dist, me.speed * 3.6f);
}

// The longest free way to them from behind, to run along
void seekRun() {
    for (int i = 0; i < 3; i++, run.tries++) {
        const Vector3 back = ahead(me.yaw + kPi + rnd(-.9f, .9f));
        float free = rnd(27, 34);
        for (const float h : {-.45f, .4f}) {
            const Vector3 from = up(me.at, h), to = vec(from.x + back.x * free, from.y + back.y * free, from.z);
            VhRayHit hit{};
            if (g_ray(&from, &to, VH_RAY_ALL, me.car.valid() ? me.car : me.ped, VH_RAY_THROUGH_GLASS, &hit) == 1) free = std::min(free, dist(hit.pos, from) - 1);
        }
        Vector3 g;
        if (free > std::max(9.f, run.length) && groundAt(me.at.x + back.x * free, me.at.y + back.y * free, free, &g)) run.from = g, run.length = free;
    }
}

void startRun() {
    if (g_now < g_next) return;
    if (run.tries < 15) return seekRun();
    if (run.length < 9 || run.rounds > 3) {  // no free way: he comes through the walls
        const Vector3 back = ahead(me.yaw + kPi + rnd(-.5f, .5f));
        run.from = vec(me.at.x + back.x * 22, me.at.y + back.y * 22, me.at.z - 1), run.length = 22;
    } else if (inView(run.from)) {
        const int rounds = run.rounds + 1;  // they have turned that way in the meantime
        run = {}, run.rounds = rounds;
        return;
    }
    if (!make()) return leave(), void(g_tonight = g_now + 60);
    put(run.from);
    const bool clip = clipReady(kRunDict);
    if (clip) playClip(him.ped, kRunDict, kRunClip, true);
    float l, r;
    ears(&l, &r);
    play(kRushL, "rush_l", l), play(kRushR, "rush_r", r);
    run.end = g_now + 7;
    g_mode = Mode::Rush;
    say("he runs, from %.0f m%s", run.length, clip ? "" : ", without his clip");
}

void rush() {
    watch();
    run.eye += him.faced ? 2 * g_dt : him.seen ? g_dt : 0;
    if (run.eye > .25f && him.dist < 7) {  // he does see that they look, but he has a run-up
        say("stopped %.1f m away", him.dist);
        fade(kRushL, 0, .05f), fade(kRushR, 0, .05f);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(him.ped, FALSE, FALSE);
        TASK::TASK_STAND_STILL(him.ped, -1);
        for (const double end = g_now + .9; g_now < end; frame()) seePlayer(), feel(1);
        him.seen = true;  // the blink and its sound, wherever they look by now
        vanish();
        return relieve();
    }
    const float reach = me.car.valid() ? 3.f : 1.5f;
    if (him.dist < reach && std::fabs(him.at.z + 1 - me.at.z) < 3) return sack("run down");
    if (g_now > run.end || him.dist > 60) {
        say("he lost them, %.0f m away", him.dist);
        vanish();
        fade(kRushL, 0, .3f), fade(kRushR, 0, .3f);
        g_mode = Mode::Stalk, g_stage = 1, g_tries = 0, g_next = g_now + pause();
        return fixCar();
    }
    const Vector3 to = ahead(heading(him.at, me.at));
    run.speed = std::min(15.f, run.speed + 5.5f * g_dt);
    const float away = me.way.x * to.x + me.way.y * to.y;  // they run too
    const float step = std::clamp(std::max(run.speed, std::min(22.f, away + 5)) * g_dt, 0.f, std::max(0.f, him.dist - reach * .8f));
    him.at.x += to.x * step, him.at.y += to.y * step;
    VhRayHit hit{};
    const float floor = rayDown(him.at.x, him.at.y, him.at.z + 1.7f, him.at.z - 3, &hit) && !hit.entity.valid() ? hit.pos.z : me.at.z - 1;
    him.at.z += std::clamp(floor - him.at.z, -9 * g_dt, 9 * g_dt);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(him.ped, up(him.at, him.root), FALSE, FALSE, FALSE, 0.f);
    ENTITY::SET_ENTITY_HEADING(him.ped, heading(him.at, me.at));
    float l, r;
    ears(&l, &r);
    fade(kRushL, l, .05f), fade(kRushR, r, .05f);
    feel(.8f - him.dist / 50);
}

void hunt() {
    if (him.ped.valid() && !ENTITY::DOES_ENTITY_EXIST(him.ped)) say("the game took him away"), remove();
    if (him.own && !him.told && g_now > him.made + 5) him.told = true, g_went(1);
    if (dogNear() || me.adrift) {
        if (him.shown) say(me.adrift ? "they are out of his reach" : "the dog drives him off"), watch(), vanish();
        if (g_mode != Mode::Stalk) quiet(.5f);
        fixCar();
        g_mode = Mode::Stalk, g_stage = std::min(g_stage, 0), g_tries = 0, g_breath = false;
        if (g_next < g_now + 5) {
            whistle(0);  // far off, now and then
            g_next = g_now + rnd(40, 70);
        }
        return feel(0);
    }
    if (g_whistleAt && g_now >= g_whistleAt) g_whistleAt = 0, whistle(std::clamp(g_stage, 0, 4));
    if (g_breath && !him.faced && g_now > g_next - 2.6) g_breath = false, play(kVoice, "breath", .5f);
    if (g_mode == Mode::Hush) return feel(0), startRun();
    if (g_mode == Mode::Rush) return rush();
    if (me.car.valid() && me.speed > 6 && !g_deadCar.valid()) return drive();
    stalk();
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
    say("the hunt 0.9.0 with ViceHook %06x: from %d to %d, key %d", getHookVersion(), g_set.from, g_set.to, g_set.key);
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
            if (!night) g_tonight = 0, g_breakdowns = 0;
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
        if (press == 1 && g_mode == Mode::Stalk) g_hurry = true, g_next = g_now;
        hunt();
    }
}

// Before ViceHook reloads its plugins: the game as it was
void unload() {
    if (g_held) hold(false);
    remove();
    fixCar();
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
