// The sack: how they get out of it, what they see of the way, and where they wake up.
#pragma once
#include "tricks.h"

namespace {

constexpr uint64_t kCaddy = 0x7859CDC26928CE2Dull, kCaddy2 = 0xB961DE72C18EDF77ull, kDinghy = 0xCA0D7CD291657C2Aull, kFlamingo = 0x3B2B126772B99471ull;
constexpr uint64_t kTipTruck = 0x81641535832FBD74ull, kDustman = 0xAD4901E0E1AB2476ull;  // tiptruck, s_m_x_aa_sanitationworker_00

std::atomic<int> g_presses;  // of E or A, while they tear at the sack
int g_cam = -1;              // the camera inside it
bool g_soft;                 // they are high up without a way down: this once the fall does not hurt
float g_softFrom;
double g_softUntil;

void camera(bool on) {
    if (on && g_cam < 0) {
        g_cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), me.cam, vec(0, 0, me.yaw), 62.f, TRUE, 2);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    } else if (!on && g_cam >= 0) {
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        CAM::DESTROY_CAM(g_cam, FALSE);
        g_cam = -1;
    }
}

// Takes the player to SPOT and keeps them over it until its ground is there and stays. FALSE when it never is.
bool carry(Vector3 spot, double patience) {
    ENTITY::SET_ENTITY_COORDS(me.ped, up(spot, 40), FALSE, FALSE, FALSE, FALSE, -1.f);
    float ground = 0;
    double steady = 0;
    for (const double end = g_now + patience; g_now < end;) {
        STREAMING::REQUEST_COLLISION_AT_COORD(spot);
        darkness(g_now + .05);
        VhRayHit hit{};
        if (!rayDown(spot.x, spot.y, spot.z + 4, spot.z - 6, &hit)) {
            steady = 0;
            continue;
        }
        if (!steady || std::fabs(hit.pos.z - ground) > .05f) steady = g_now, ground = hit.pos.z;
        if (g_now - steady < (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(me.ped) ? 1.5 : 6)) continue;
        ENTITY::SET_ENTITY_COORDS(me.ped, vec(spot.x, spot.y, ground + .05f), FALSE, FALSE, FALSE, FALSE, -1.f);
        darkness(g_now + .7);
        say("carried to %.0f %.0f, ground at %.1f", spot.x, spot.y, ground);
        return true;
    }
    say("the ground at %.0f %.0f did not load", spot.x, spot.y);
    return false;
}

// Their one chance: as fast as they can. TRUE when the sack gave way.
bool tearOut() {
    Act act("escape");
    const int need = 13 + 3 * std::min(g_caught, 4);  // he sews it up better every time
    constexpr double kTime = 3.4;
    int last = 0;
    g_presses = 0, g_tear = 0;
    for (const double begun = g_now; g_now < begun + kTime && last < need;) {
        g_tearLeft = 1 - static_cast<float>((g_now - begun) / kTime);
        blockGameKey('E');
        darkness(g_now + .001);
        if (const int n = g_presses; n != last) last = n, play(kSpeakL, n % 2 ? "tear_1" : "tear_2", .8f), PAD::SET_CONTROL_SHAKE(0, 80, 140);
        g_tear += (static_cast<float>(last) / need - g_tear) * std::min(1.f, 14 * g_dt);
    }
    g_tear = -1;
    say("they tore at the sack: %d of %d", last, need);
    return last >= need;
}

// Out of the sack, and there he stands, and does not understand it.
void fallOut() {
    play(kVoice, "tear_3", 1);
    seePlayer();
    Vector3 spot;
    bool stands = false;
    for (int i = 0; i < 24 && !stands; i++) {
        const Vector3 way = ahead(me.yaw + i * .53f);
        const float d = i < 12 ? 5.5f : 3.6f;
        stands = floorAt(me.at.x + way.x * d, me.at.y + way.y * d, me.at.z, &spot, 1, 4) && roomAt(spot) && clear(me.at, up(spot, 1.2f));
    }
    if (stands) put(spot);
    hold(false);
    const bool clip = clipReady(kUpDict);
    if (clip) playClip(me.ped, kUpDict, kUpClip, false, 1.6f);
    for (const double begun = g_now; g_now < begun + .9;) {
        g_black = std::max(0.f, 1 - static_cast<float>(g_now - begun) / .7f);
        g_pose = &kHips;
        if (!step()) break;
    }
    g_black = 0;
    if (clip) TASK::CLEAR_PED_TASKS(me.ped, TRUE, FALSE);
    tell(tr("The sack gave way! Run!", "Kiszakadt a zsák! Fuss!"));
    g_caught++, g_hurt = g_rage = g_burst = 0, g_puzzled = g_rest = g_now + 4.5, g_tired = g_rest + 4;
    if (!stands) wait(8);
}

// What there is to see through the hole while he walks from AT along the heading YAW: the world, backwards
void peep(Vector3 at, float yaw, double seconds) {
    Act act("sack hole");
    ENTITY::SET_ENTITY_VISIBLE(me.ped, FALSE);
    float walked = 0;
    g_inside = 1;
    for (const double begun = g_now; g_now < begun + seconds;) {
        const float t = static_cast<float>(g_now - begun), left = static_cast<float>(seconds) - t;
        const Vector3 way = ahead(yaw), chest = up(at, 1.2f);
        const float fast = 1.9f * ease(t / .8f);
        if (clear(chest, vec(chest.x + way.x * 1.3f, chest.y + way.y * 1.3f, chest.z))) at.x += way.x * fast * g_dt, at.y += way.y * fast * g_dt, walked += fast * g_dt;
        else yaw += 1.2f * g_dt;
        Vector3 ground;
        if (floorAt(at.x, at.y, at.z, &ground, 1, 2)) at.z += std::clamp(ground.z - at.z, -3 * g_dt, 3 * g_dt);
        const float foot = walked / .8f * kPi, sway = std::sin(foot / 2 + .4f);
        const Vector3 eye = vec(at.x - way.x * .55f + way.y * .06f * sway, at.y - way.y * .55f - way.x * .06f * sway, at.z + 1.6f + .05f * std::fabs(std::sin(foot / 2)));
        CAM::SET_CAM_COORD(g_cam, eye, FALSE);
        CAM::POINT_CAM_AT_COORD(g_cam, vec(eye.x - way.x * 6 + way.y * .7f * sway, eye.y - way.y * 6 - way.x * .7f * sway, eye.z - .75f + .2f * std::sin(foot)));
        g_sway = foot / 2;
        g_black = std::clamp(std::max(1 - t / .7f, 1 - left / .5f), 0.f, 1.f);
        darkness(g_now + .001);
    }
    g_black = 1, g_inside = 0;
}

// ---- Where they wake up ----

enum Wake { kInSwamp, kOnGreen, kOnTower, kAtSea, kInTruck, kWakes };

bool board(Vehicle v, int seat) {
    ENTITY::FREEZE_ENTITY_POSITION(me.ped, FALSE);
    PED::SET_PED_INTO_VEHICLE(me.ped, v, seat);
    darkness(g_now + 1);
    if (PED::IS_PED_IN_ANY_VEHICLE(me.ped, FALSE, FALSE, FALSE)) return true;
    ENTITY::FREEZE_ENTITY_POSITION(me.ped, TRUE);
    return say("they do not sit in it"), false;
}

bool atSea() {
    const Vector3 sea = vec(2450, 800, 1);
    ENTITY::SET_ENTITY_COORDS(me.ped, up(sea, 6), FALSE, FALSE, FALSE, FALSE, -1.f);
    darkness(g_now + 2.5);
    alignas(16) float level[4] = {};
    if (!WATER::GET_WATER_HEIGHT_NO_WAVES(vec(sea.x, sea.y, 500), reinterpret_cast<Any>(level))) say("no water is told of there");
    Vehicle boat;
    if (!spawnVehicle(rnd(0, 1) < .6f ? kFlamingo : kDinghy, vec(sea.x, sea.y, level[0] + .5f), kPi / 2, &boat)) return say("the game would not make a boat"), false;
    keep(boat, 240, false);
    return board(boat, -1);
}

bool inTruck(Vector3 was) {
    for (int i = 0; i < 6; i++) {
        const Vector3 way = ahead(me.yaw + kPi + i * 1.05f);
        alignas(16) Vector3 node{};
        alignas(16) float nodeWay[4] = {};
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(vec(was.x + way.x * 60, was.y + way.y * 60, was.z), reinterpret_cast<Any>(&node), reinterpret_cast<Any>(nodeWay), 1, 3.f, FALSE) || flat(node, was) > 160) continue;
        Vehicle truck;
        Ped driver;
        if (!spawnVehicle(kTipTruck, up(node, .8f), nodeWay[0], &truck)) return say("the game would not make a truck"), false;
        keep(truck, 150, false);
        if (!spawnPed(kDustman, up(node, 4), 0, &driver)) return say("there is nobody to drive it"), false;
        keep(driver, 150, false);
        PED::SET_PED_INTO_VEHICLE(driver, truck, -1);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(driver, TRUE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(truck, TRUE, TRUE, FALSE);
        if (!board(truck, 0)) return false;
        TASK::TASK_VEHICLE_DRIVE_WANDER(driver, truck, 13.f, 786603, FALSE);
        return true;
    }
    return say("there is no road for the truck"), false;
}

// Up there without stairs: once, the fall does no harm.
void soft() {
    if (!g_soft || g_held) return;
    const float high = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(me.ped, FALSE);
    const bool down = g_softFrom - me.at.z > 25 && (high < 2.5f || ENTITY::IS_ENTITY_IN_WATER(me.car.valid() ? me.car : me.ped));
    static double since;
    if (!down) since = g_now;
    if (g_now < g_softUntil && !(down && g_now > since + 2.5)) return ENTITY::SET_ENTITY_INVINCIBLE(me.ped, TRUE);
    g_soft = false;
    ENTITY::SET_ENTITY_INVINCIBLE(me.ped, FALSE);
    say("a fall hurts again");
}

// What they wear, for the log: the keys tell which piece is which
void clothes() {
    VhWornPiece worn[24];
    const int n = std::min(24, pedWorn(me.ped, worn, 24));
    std::string line;
    char piece[32];
    for (int i = 0; i < n; i++) snprintf(piece, sizeof(piece), " %08x/%08x", worn[i].item, worn[i].category), line += piece;
    if (n > 0) say("they wear:%.380s", line.c_str());
}

void sack(const char* how) {
    Act act("sack");
    say("caught: %s, at %.0f %.0f %.0f", how, me.at.x, me.at.y, me.at.z);
    const Vector3 was = me.at;
    const float yaw = him.ped.valid() && him.dist > .5f ? heading(him.at, me.at) : me.yaw;
    const double dark = g_now;
    g_black = 1, g_fear = 0, g_life = -1;
    quiet(.05f);
    play(kVoice, "caught", 1);
    hold(true);
    frame(), frame();
    hide();
    for (; g_now < dark + .22; frame()) g_face = .02f + static_cast<float>(g_now - dark) * 2.2f;
    g_face = 0;
    darkness(dark + .9);
    play(kSack, "sack", 1);
    if (me.car.valid()) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me.ped, FALSE, FALSE);  // out of the car
    if (g_set.on[kHole]) camera(true);  // the first one of a session stays black for some seconds
    if (g_set.on[kEscape] && tearOut()) return camera(false), grow(1), fallOut();
    g_caught++;
    remove();

    const bool gift = costume() == kSanta;  // at Christmas he brings instead of taking
    const int64_t has = moneyGet(VH_MONEY_WALLET), cut = gift ? 500 : std::min(has, std::clamp<int64_t>(has / 5, 50, 5000));
    const bool moved = cut > 0 && moneyAdd(VH_MONEY_WALLET, gift ? cut : -cut);
    say("money: %lld in the wallet, %lld %s", static_cast<long long>(has), static_cast<long long>(moved ? cut : 0), gift ? "given" : "taken");

    Vector3 first = was;
    if (!floorAt(was.x, was.y, was.z, &first, .5f, 4)) first = up(was, -1);
    if (g_set.on[kHole]) darkness(std::max(g_now + .3, dark + 4.6)), peep(first, yaw, 5.5);

    static int last = kInSwamp;
    int wake = kInSwamp;
    if (g_set.on[kWhere] && g_caught > 1 - static_cast<int>(rnd(0, 1.99f)))
        do wake = static_cast<int>(rnd(0, kWakes - .01f));
        while (wake == last);
    constexpr float kGreen[] = {591.9f, 2497.8f, 5}, kTower[][3] = {{.7f, -903.1f, 183.5f}, {-14.8f, -929.2f, 184.75f}, {-9.6f, -940.9f, 193.4f}};
    bool woke = false;
    const float* tower = kTower[static_cast<int>(rnd(0, 2.99f))];
    if (wake == kOnGreen) woke = carry(vec(kGreen[0], kGreen[1], kGreen[2]), 16);
    if (wake == kOnTower) woke = carry(vec(tower[0], tower[1], tower[2]), 16);
    if (wake == kAtSea) woke = atSea();
    if (wake == kInTruck) woke = inTruck(was);
    if (!woke) wake = kInSwamp;
    for (int i = 0, begin_ = static_cast<int>(rnd(0, 2.99f)); i < 2 && !woke; i++) {
        const float* p = kSwamp[(begin_ + i) % 3];
        woke = carry(vec(p[0], p[1], p[2]), i ? 12 : 22);
    }
    if (!woke && !carry(was, 10)) ENTITY::SET_ENTITY_COORDS(me.ped, up(was, -.9f), FALSE, FALSE, FALSE, FALSE, -1.f);
    last = wake;
    CLOCK::SET_CLOCK_TIME(5, 40, 0, FALSE);
    seePlayer();
    Vehicle cart;
    if (wake == kOnGreen && spawnVehicle(rnd(0, 1) < .5f ? kCaddy : kCaddy2, vec(me.at.x + 3.2f, me.at.y + 1, me.at.z), 1, &cart)) keep(cart, 240, false);
    if (g_set.on[kHole] && woke && (wake == kInSwamp || wake == kOnGreen)) {  // and the last few steps
        const float back = rnd(0, 2 * kPi);
        const Vector3 way = ahead(back);
        Vector3 from = vec(me.at.x - way.x * 6, me.at.y - way.y * 6, me.at.z - 1);
        if (floorAt(from.x, from.y, from.z, &from, 3, 4)) peep(from, back, 3.4);
    }
    camera(false);
    darkness(std::max(g_now + .6, dark + 11.2));
    play(kSack, "thud", .9f);

    hold(false);
    const bool clip = wake != kAtSea && wake != kInTruck && clipReady(kUpDict);
    if (clip) playClip(me.ped, kUpDict, kUpClip, false);
    for (const double begun = g_now; g_black > 0; frame()) g_black = std::max(0.f, 1 - static_cast<float>(g_now - begun) / 3.2f);
    seePlayer();
    if (wake == kOnTower) g_soft = true, g_softFrom = me.at.z, g_softUntil = g_now + 600;
    const char* const place_[kWakes] = {"", tr(" You are on a golf course.", " Egy golfpályán vagy."),
                                        tr(" You are on top of a skyscraper. Just jump: this once the fall does not hurt.", " Egy felhőkarcoló tetején vagy. Ugorj le nyugodtan: most az egyszer nem fáj."),
                                        tr(" You are out at sea.", " Kint vagy a tengeren."), tr(" You are in a dump truck, and it is moving.", " Egy dömperben ülsz, és megy veled.")};
    char text[250];
    if (moved && gift) snprintf(text, sizeof(text), tr("Merry Christmas! He put $%lld in your pocket.%s", "Boldog karácsonyt! %lld dollárt dugott a zsebedbe.%s"), static_cast<long long>(cut), place_[wake]);
    else if (moved) snprintf(text, sizeof(text), tr("He counted your bones, and kept $%lld.%s", "Megszámolta a csontjaidat, és elvitt %lld dollárt.%s"), static_cast<long long>(cut), place_[wake]);
    else snprintf(text, sizeof(text), "%s%s", tr("He counted your bones, and let you go.", "Megszámolta a csontjaidat, aztán itt hagyott."), place_[wake]);
    tell(text);
    say("they wake up: %s", wake == kInSwamp ? "swamp" : wake == kOnGreen ? "golf course" : wake == kOnTower ? "skyscraper" : wake == kAtSea ? "sea" : "truck");
    clothes();
    if (clip) {
        for (const double end = g_now + 1.5; g_now < end;) frame();
        TASK::CLEAR_PED_TASKS(me.ped, TRUE, FALSE);
    }
    leave();
    g_tonight = g_now + 240;  // should the clock not have moved
}

}  // namespace
