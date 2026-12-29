// What he does besides: he poses, opens an umbrella, comes on wheels, sits on the back seat, juggles, bowls, hops over the
// roofs and sunbathes. And the two others, the mini and the giant.
#pragma once
#include <cstring>

#include "sack.h"

namespace {

constexpr uint64_t kParasol = 0x34D5CBBD0AFFB61Full;  // prop_am_parasol_01a
constexpr uint64_t kBicycles[] = {0x70D54E4D43616BCBull, 0xC90B5928E300DA7Full, 0xC6886898E7AAE4AFull};  // bmx, cruiser, tribike
constexpr uint64_t kBin = 0xBEED577281BB1788ull;      // prop_am_bin_01a
constexpr uint64_t kTowel = 0x9DFFE2932AA0F21Dull, kCoolbox = 0x9CF160FC793C0153ull, kBall = 0xE5F2391D468C4722ull;
constexpr uint32_t kSunDict = joaat("ambient@scenarios@lying@ground@sunbathe@facedown@male_a@average@base"), kBaseClip = joaat("base");
constexpr uint32_t kDances[] = {joaat("ambient@scenarios@stand@dance@techno@cringe@max@male_a@average@base"), joaat("ambient@scenarios@stand@dance@hiphop@cringe@med@male_a@average@base"),
                                joaat("ambient@scenarios@stand@dance@hiphop@high@male_a@average@base"), joaat("ambient@scenarios@stand@cheer@male_a@average@base")};  // each has the clip kBaseClip
constexpr float kBeaches[][2] = {{2144.9f, 799.5f}, {2116.6f, 594.9f}, {2069.6f, 328.7f}, {2112.5f, -332.f}, {2116.1f, -786.4f}, {2126.1f, 1761.7f}, {2144.2f, 1311.4f}};

// ---- Shots ----

enum Hit { kMissed, kBodyShot, kHeadShot, kArmShot };

// Have they just shot him, and where? He takes no harm, so the game has nothing to tell: a shot, and the camera looks at him.
Hit struck(double every = .25) {
    static double last;
    if (!him.seen || g_now < last + every || !PED::IS_PED_SHOOTING(me.ped)) return kMissed;
    const Vector3 way = ahead(me.yaw);
    const float x = him.at.x - me.cam.x, y = him.at.y - me.cam.y, away = x * way.x + y * way.y, s = him.size;
    const float high = me.cam.z + away * std::tan(me.pitch) - him.at.z, side = std::fabs(x * way.y - y * way.x);
    if (away < 0 || side > .4f * std::max(s, .7f) + away * .01f || high < -.2f || high > std::max(2.7f * s, 1.1f)) return kMissed;
    last = g_now;
    return high > 2.02f * s && side < .3f * s ? kHeadShot : high > .95f * s && high < 1.8f * s && side > .2f * s ? kArmShot : kBodyShot;
}

// He clutches his wounds, longer for more of them. Once that is over he comes as he never did.
void wound() {
    if (g_now < g_rage) return;
    if (g_hurt) return void(g_hurt = std::min(g_hurt + 1.5, g_hurtFrom + 8));
    say("shot from %.0f m: he clutches his wounds", him.dist);
    g_hurtFrom = g_now, g_hurt = g_now + 4, g_burst = 0;
    play(kVoice, "hurt", std::clamp(1.1f - him.dist / 90, .3f, 1.f));
}

// ---- His umbrella ----

Object g_umbrella;

void umbrella(bool open) {
    static bool failed;
    if (open == there(g_umbrella) || (open && failed)) return;
    if (!open) return erase(g_umbrella), void(g_umbrella = {});
    if (!spawnObject(kParasol, up(him.at, .1f), &g_umbrella)) return failed = true, say("the game would not make an umbrella");
    ENTITY::SET_ENTITY_COLLISION(g_umbrella, FALSE, FALSE, FALSE);
    ENTITY::ATTACH_ENTITY_TO_ENTITY(g_umbrella, him.ped, 0, vec(pose::Hold.hand[1][0], pose::Hold.hand[1][1], .45f - him.root), vec(0, 0, 0), FALSE, FALSE, FALSE, FALSE, 2);
    playAt("umbrella", him.at, 50);
    say("it rains: he opens his umbrella");
}

bool raining() {
    static double ask;
    static bool rains;
    if (g_now > ask) ask = g_now + 2, rains = MISC::GET_RAIN_LEVEL() > .15f;
    return rains;
}

// ---- The phone's camera ----

std::atomic<bool> g_camera;  // the last tile they chose on the home screen
double g_photoAt;            // he poses no more before

void phoneSelect(const char*, const char* json, void*) {
    const char* id = std::strstr(json, "\"focused\":");
    if (id && std::strstr(json, "\"home\":true")) g_camera = static_cast<uint32_t>(std::strtoll(id + 10, nullptr, 10)) == joaat("camera");
}

// Is the phone's camera open?
bool photo() {
    static double seen;
    static int rest, was = -1, lines;
    const bool open = (g_state(nullptr) & VH_STATE_PHONE) != 0;
    const int state = _UNNAMED::VI_GET_PED_PHONE_STATE(me.ped);
    if (!open && !g_camera) rest = state;
    if (open || state != rest) seen = g_now;
    else if (g_now > seen + 1.5) g_camera = false;
    if (const int now = state * 4 + open * 2 + g_camera; now != was && lines < 40) was = now, lines++, say("the phone: state %d, %s%s", state, open ? "open" : "shut", g_camera ? ", the camera" : "");
    return g_camera && g_set.on[kPhoto];
}

// They want a picture of him. That he likes.
void poses() {
    Act act("photo");
    umbrella(false), halt(), quiet(.6f, false);
    for (const uint32_t d : kDances) clipReady(d);
    int i = static_cast<int>(rnd(0, 6.99f));
    double from = g_now, next = g_now + 3.5;
    for (const double end = g_now + 34; g_now < end && photo() && step();) {
        watch();
        turnTo(heading(him.at, me.at), 5);
        if (g_now > next) {
            if (him.clip) halt();
            next = g_now + rnd(3, 4.5f), from = g_now, i = (i + 1) % 7, playAt("laugh", him.at, 50, .8f);
            if (i % 2 && dance(kDances[static_cast<int>(rnd(0, 3.99f))], kBaseClip)) next += 2.5;
        }
        const float t = static_cast<float>(g_now - from);
        him.tilt = 0;
        if (him.clip) g_pose = nullptr;
        else if (i == 0) between(pose::Flex, pose::FlexLow, ease(std::fabs(std::fmod(t, 2.8f) - 1.4f) * 2 - .9f));
        else if (i == 2) between(pose::WaveA, pose::WaveB, .5f + .5f * std::sin(t * 9));
        else g_pose = i == 4 ? &pose::Hips : i == 6 ? &pose::Roar : i % 4 == 1 ? &pose::FlexLow : &pose::Flex;
        if (struck()) break;
    }
    if (him.clip) halt();
    g_photoAt = g_now + 20, him.was = him.at, g_rest = std::max(g_rest, g_now + .6);
    say("enough of photos");
}

// ---- On wheels ----

// A place on a road LEAST to MOST metres from them, where they do not see it. BEHIND: on the way they came
bool roadSpot(float least, float most, bool behind, Vector3* spot) {
    const float back = behind && me.speed > 5 ? heading(me.way, {}) : me.yaw + kPi;
    for (int i = 0; i < 14; i++) {
        const float d = rnd(least, most);
        const Vector3 to = ahead(back + rnd(-.5f, .5f) * (behind ? 1 : 3.4f));
        alignas(16) Vector3 node{};
        alignas(16) float way[4] = {};
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(vec(me.at.x + to.x * d, me.at.y + to.y * d, me.at.z), reinterpret_cast<Any>(&node), reinterpret_cast<Any>(way), 1, 3.f, FALSE)) continue;
        const float is = flat(node, me.at);
        if (is < least * .8f || is > most * 1.3f || std::fabs(node.z - me.at.z) > 25 || inView(node)) continue;
        floorAt(node.x, node.y, node.z, &node, 2, 4);
        return *spot = node, true;
    }
    return false;
}

// He comes on a bicycle, in a golf cart, or in a car that was not his. FALSE when there is none to be had.
bool ride(Kind kind) {
    const bool cycle = kind == kCyclist, golf = kind == kGolfer;
    const char* const name = cycle ? "bicycle" : golf ? "golf cart" : "stolen car";
    const float fast = cycle ? 7.2f : golf ? 5.6f : 27;  // a golf cart does twenty
    Vector3 spot;
    const auto hidden = [&] { return roadSpot(cycle || golf ? 38.f : 60.f, cycle || golf ? 75.f : 110.f, kind == kDriver, &spot); };
    if (!hidden()) return false;
    Act act(name);
    const uint64_t model = cycle ? kBicycles[static_cast<int>(rnd(0, 2.99f))] : golf ? (rnd(0, 1) < .5f ? kCaddy : kCaddy2) : kJunk[static_cast<int>(rnd(0, 2.99f))];
    const Entity v = fetch(model, spot, 60, false);
    if (!there(v)) return false;
    seePlayer();
    if (inView(spot) && !hidden()) return erase(v), false;
    bring(v, spot, heading(spot, me.at));
    put(spot);
    if (!cycle) grow(.74f);  // he folds himself up
    him.seat = v;
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, FALSE);
    PED::SET_PED_INTO_VEHICLE(him.ped, v, -1);
    if (cycle) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(him.ped, 1);
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    arrive(cycle ? ", on a bicycle" : golf ? ", in a golf cart" : ", in a stolen car");
    static bool hinted;
    if (!hinted && kind == kDriver) hinted = true, tell(tr("He has stolen a car. And he can drive.", "Kocsit lopott. És tud vezetni."));

    double task = 0, sound = g_now + 2;
    float still = 0;
    int hits = 0;
    const char* why = "it ends here";
    for (const double end = g_now + 80; step() && there(v);) {
        him.at = up(where(him.ped), cycle ? -.95f : -.6f), him.yaw = ENTITY::GET_ENTITY_HEADING(v);
        watch();
        still = ENTITY::GET_ENTITY_SPEED(v) < .6f ? still + g_dt : 0;
        if (g_now > task) {
            task = g_now + 1.1;
            const bool straight = him.dist < 45 && clear(up(him.at, 1), me.at, 2);  // else by the roads, against the traffic, round what stands about
            const Vector3 goal = vec(me.at.x + me.way.x * .8f, me.at.y + me.way.y * .8f, me.at.z - .8f);
            TASK::TASK_VEHICLE_DRIVE_TO_COORD(him.ped, v, goal, kind == kDriver ? std::clamp(me.speed + 9, 13.f, fast) : fast, 0, 0, straight ? 16777276 : 262716, 1.f, -1.f);
        }
        if (g_now > sound) {
            if (cycle) playAt("bell", him.at, 95);
            else _UNNAMED::VI_SOUND_VEHICLE_HORN(v, golf ? 250 : 900);
            sound = g_now + (cycle ? rnd(1.6f, 3.6f) : rnd(3, 8));
        }
        feel(std::clamp(.7f - him.dist / 80, 0.f, .6f));
        if (struck() && ++hits >= (cycle ? 1 : 4)) { why = "they shot him off it"; break; }
        if (still > 5 || g_now > end) { why = "it goes no further"; break; }
        if (!him.seen && him.dist > 190) { why = "they are too fast for it"; break; }
        if (him.dist < (cycle ? 3.6f : 5.5f) && me.speed < 6) { why = "he is there"; break; }
    }
    if (!there(him.ped)) return true;
    const bool free = !busy() && g_press != 2;
    if (!free) return dismount(), grow(him.body), hide(), true;
    const Vector3 c = there(v) ? where(v) : him.at, left = ahead(him.yaw + kPi / 2);
    Vector3 ground = vec(c.x + left.x * 1.7f, c.y + left.y * 1.7f, c.z - .7f);
    floorAt(ground.x, ground.y, c.z, &ground, 1.2f, 3) || floorAt(c.x, c.y, c.z + 1, &ground, 2, 5);
    const auto off = [&] { dismount(), grow(him.body), put(ground); };
    if (him.dist < 12 || glimpsed()) blink(off);
    else off();
    say("%s, %.0f m from them", why, him.dist);
    g_kind = kUsual, g_rest = g_now + .7;
    if (hits) wound();
    return true;
}

// They drive, and somebody sits behind them. They see him when they look back.
bool backSeat() {
    const Vehicle car = me.car;
    if (!car.valid() || me.bike || me.heli || me.big || !make() || !(me.car == car)) return false;
    const int seat = VEHICLE::IS_VEHICLE_SEAT_FREE(car, 1) ? 1 : VEHICLE::IS_VEHICLE_SEAT_FREE(car, 2) ? 2 : 0;
    if (!seat || _UNNAMED::VI_GET_VEHICLE_SEAT_COUNT(car, FALSE) < 4) return false;
    Act act("back seat");
    hide(), grow(.74f);
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, FALSE);
    PED::SET_PED_INTO_VEHICLE(him.ped, car, seat);
    him.seat = car, him.dist = 1, him.root = 1, him.away = true;
    const double begun = g_now;
    double shown = 0;
    bool whispered = false, turned = false;
    while (step() && me.car == car) {
        const float yaw = ENTITY::GET_ENTITY_HEADING(car), back = std::fabs(std::remainder(me.yaw - yaw, 2 * kPi));
        him.at = up(where(him.ped), -.6f), him.yaw = yaw;
        if (!shown && back > 1.9f && g_now > begun + 2) {
            blink([] { ENTITY::SET_ENTITY_VISIBLE(him.ped, TRUE), him.shown = true, him.away = false; });
            play(kVoice, "sting", 1), shown = g_now, g_fear = .9f;
            say("they look back, and there he sits");
        }
        if (shown) him.tilt = std::min(28.f, him.tilt + 14 * g_dt), turned = turned || back < 1.5f;
        if (shown ? turned || g_now > shown + 1.7 : g_now > begun + 45) break;
        if (!whispered && !shown && g_now > begun + 22) whispered = true, whisper(5);
    }
    if (!there(him.ped)) return true;
    const auto off = [] { hide(), grow(him.body); };
    if (him.shown) blink(off);
    else off();
    const bool out = me.car != car;
    wait(out ? 0 : 1.5);
    if (!out || busy()) return true;
    const Vector3 behind = ahead(me.yaw + kPi);  // they got out: he stands behind them
    Vector3 ground;
    if (!floorAt(me.at.x + behind.x * 4.5f, me.at.y + behind.y * 4.5f, me.at.z, &ground, 1, 4) || !roomAt(ground) || onScreen(up(ground, .3f)) || onScreen(up(ground, 2.3f))) return true;
    put(ground), arrive(", behind them"), g_kind = kUsual;
    whisper(5), g_rest = g_now + 2.8;
    return true;
}

// ---- When he thinks that nobody looks ----

void juggle() {
    auto cars = spareCars(him.at, 22, 3);
    for (int i = 0; i < 6 && cars.size() < 3; i++) {
        const Vector3 to = ahead(him.yaw + kPi + i * 1.05f);
        if (const Entity c = junk(vec(him.at.x + to.x * 6.5f, him.at.y + to.y * 6.5f, him.at.z), rnd(0, 6)); c.valid()) cars.push_back(c);
    }
    if (cars.size() < 2) return say("there is nothing to juggle with");
    Act act("juggling");
    halt();
    for (const Entity c : cars) keep(c, 70, false), ENTITY::FREEZE_ENTITY_POSITION(c, FALSE), ENTITY::SET_ENTITY_DYNAMIC(c, TRUE);
    const float n = static_cast<float>(cars.size()), round = 2.7f, w = 2 * kPi / round;
    float looked = 0, t = 0, swish = 0;
    const char* why = "he is tired of it";
    for (const double end = g_now + 45; g_now < end && step();) {
        watch();
        t += g_dt;
        turnTo(heading(him.at, me.at), 2);
        const Vector3 left = ahead(him.yaw + kPi / 2);
        for (size_t i = 0; i < cars.size(); i++) {
            if (!there(cars[i])) continue;
            const float a = t * w + static_cast<float>(i) / n * 2 * kPi, x = 2.9f * std::cos(a), z = 5.7f + 2.9f * std::sin(a);
            const Vector3 is = where(cars[i]), to = vec(him.at.x + left.x * x, him.at.y + left.y * x, him.at.z + z);
            const auto pull = [](float d) { return std::clamp(d * 5, -11.f, 11.f); };
            const float side = -2.9f * std::sin(a) * w;
            push(cars[i], vec(left.x * side + pull(to.x - is.x), left.y * side + pull(to.y - is.y), 2.9f * std::cos(a) * w + pull(to.z - is.z)));
        }
        between(pose::JuggleA, pose::JuggleB, .5f + .5f * std::sin(t * w * n / 2)), g_quick = 22;
        if (t > swish) swish = t + round / n, playAt("swish", him.at, 75, .5f);
        looked = him.faced ? looked + g_dt : std::max(0.f, looked - .4f * g_dt);
        if (looked > 2.8f) { why = "he saw that they look"; break; }
        if (him.dist < 20) { why = "they are too near"; break; }
        if (struck()) { why = "they shot at him"; wound(); break; }
    }
    say("the cars come down: %s", why);
    const Vector3 back = ahead(him.yaw + kPi);
    for (const Entity c : cars)
        if (there(c)) push(c, vec(back.x * 5, back.y * 5, 1));
    const float away = him.yaw + him.side * 1.5f;  // it was not him
    if (!g_hurt) perform({{.35f, &pose::Shrug}, {1.4f, &pose::Shrug}, {1.9f, &pose::Scratch}, {2.9f, &pose::Scratch}, {3.3f, &pose::Stand}}, 1, [&](float) { return watch(), turnTo(away, 4), !struck(); });
    him.was = him.at;
}

void bowl() {
    float best = 0;
    Vector3 way{};
    const float they = heading(him.at, me.at);
    for (int i = 0; i < 16; i++) {  // a long free lane, rather one that they see from the side
        const Vector3 to = ahead(they + i * kPi / 8), from = up(him.at, .8f);
        Vector3 end;
        if (!floorAt(him.at.x + to.x * 19, him.at.y + to.y * 19, him.at.z, &end, 2, 3) || std::fabs(end.z - him.at.z) > 1.3f) continue;
        const float free = room(from, vec(from.x + to.x * 28, from.y + to.y * 28, end.z + 1), him.ped), good = free + 8 * std::fabs(std::sin(i * kPi / 8));
        if (free > 23 && good > best && (i || him.dist > 40)) best = good, way = to;
    }
    if (best == 0) return say("there is no lane to bowl on");
    struct Pin { Object what; Vector3 at; };
    std::vector<Pin> pins;
    const Vector3 left = vec(-way.y, way.x, 0);
    for (int row = 0; row < 3; row++)
        for (int k = 0; k <= row; k++) {
            const float d = 18 + row * 1.15f, x = (k - row / 2.f) * 1.25f;
            Vector3 g;
            Object bin;
            if (floorAt(him.at.x + way.x * d + left.x * x, him.at.y + way.y * d + left.y * x, him.at.z, &g, 2, 3) && spawnObject(kBin, up(g, .03f), &bin)) keep(bin, 75, true), pins.push_back({bin, {}});
        }
    const Entity ball = junk(vec(him.at.x + way.x * 3.7f, him.at.y + way.y * 3.7f, him.at.z), heading({}, way));
    if (pins.size() < 4 || !ball.valid()) return say("there is nothing to bowl with");
    Act act("bowling");
    halt();
    float looked = 0;
    for (const double end = g_now + 25; g_now < end && looked < .8f && him.dist > 12;) {  // he waits until they look
        if (!step()) return;
        watch(), turnTo(heading(him.at, me.at), 3), g_pose = &pose::Hips;
        if (him.faced) looked += g_dt;
        if (struck()) return wound();
    }
    if (!perform({{.4f, &pose::Stand}, {1.1f, &pose::BowlBack}, {1.2f, &pose::BowlBack}, {1.5f, &pose::BowlOut, kFaster}}, 1, [&](float) { return turnTo(heading({}, way), 5), true; })) return;
    if (!there(ball)) return;
    for (Pin& p : pins) p.at = where(p.what), ENTITY::SET_ENTITY_DYNAMIC(p.what, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(ball, FALSE), ENTITY::SET_ENTITY_DYNAMIC(ball, TRUE);
    playAt("lift", him.at, 90), playAt("swish", him.at, 90);
    say("he bowls");
    g_pose = &pose::BowlEnd;
    for (const double begun = g_now; g_now < begun + 1.05;) {  // no brake holds it
        if (!step() || !there(ball)) return;
        push(ball, vec(way.x * 18, way.y * 18, -.6f));
    }
    playAt("bins", vec(him.at.x + way.x * 18, him.at.y + way.y * 18, him.at.z + 1), 140);
    for (const double end = g_now + 2; g_now < end;)
        if (!step()) return;
    int down = 0;
    for (const Pin& p : pins) down += !there(p.what) || dist(where(p.what), p.at) > .45f || ENTITY::GET_ENTITY_UPRIGHT_VALUE(p.what) < .75f;
    const bool strike = down == static_cast<int>(pins.size());
    say("%d of %d are down", down, static_cast<int>(pins.size()));
    if (strike) showNotification("El Silbón: STRIKE!");
    playAt(strike || down > 3 ? "laugh" : "groan", him.at, 90);
    const bool good = strike || down > 3;
    if (!good || !dance(kDances[3], kBaseClip)) g_pose = good ? &pose::Flex : &pose::Shrug;
    else g_pose = nullptr;
    for (const double end = g_now + 3; g_now < end && step();) watch(), turnTo(heading(him.at, me.at), 4);
    if (him.clip) halt();
    him.was = him.at;
}

// ---- Over the roofs ----

// One leap to TO, HIGH metres over the straight line at its top
bool hop(Vector3 to, float high) {
    const Vector3 from = him.at;
    const float time = std::clamp(flat(from, to) / 13, .55f, 1.5f), yaw = heading(from, to);
    if (!perform({{.22f, &pose::Crouch}}, 1, [&](float) { return turnTo(yaw, 9), watch(), true; })) return false;
    for (const double begun = g_now; g_now < begun + time;) {
        if (!step()) return false;
        const float t = std::min(1.f, static_cast<float>(g_now - begun) / time);
        stand(vec(mix(from.x, to.x, t), mix(from.y, to.y, t), mix(from.z, to.z, t) + high * 4 * t * (1 - t)));
        turnTo(yaw, 9), watch(), g_pose = t < .7f ? &pose::Leap : &pose::Tuck;
    }
    stand(to), playAt("thud", to, 110);
    return perform({{.1f, &pose::Land, kFaster}, {.22f, &pose::Land}, {.55f, &pose::Stand}}, 1, [&](float) { return turnTo(heading(him.at, me.at), 5), watch(), true; });
}

// FALSE when there are no roofs about.
bool roofs() {
    std::vector<Vector3> tops, path;
    for (float d = 18; d < 80; d += 6) {
        for (int i = 0; i < 20; i++) {
            const Vector3 to = ahead(i * kPi / 10 + d);
            VhRayHit hit{};
            if (rayDown(me.at.x + to.x * d, me.at.y + to.y * d, me.at.z + 70, me.at.z + 3.5f, &hit) && !hit.entity.valid() && hit.normal.z > .92f && hit.pos.z > me.at.z + 4 && hit.pos.z < me.at.z + 45) tops.push_back(hit.pos);
        }
        frame();
    }
    seePlayer();
    std::sort(tops.begin(), tops.end(), [](Vector3 a, Vector3 b) { return flat(a, me.at) < flat(b, me.at); });
    const size_t n = tops.size();
    std::vector<int> steps(n, 1), next(n, -1);  // from each the longest way that comes nearer with every leap
    for (size_t i = 0; i < n; i++)
        for (size_t k = 0; k < i; k++) {
            const float d = flat(tops[i], tops[k]);
            if (d > 6 && d < 21 && std::fabs(tops[i].z - tops[k].z) < 9 && flat(tops[k], me.at) < flat(tops[i], me.at) - 2 && steps[k] >= steps[i]) steps[i] = steps[k] + 1, next[i] = static_cast<int>(k);
        }
    for (int tries = 0; tries < 12 && n && path.empty(); tries++) {
        const size_t from = std::max_element(steps.begin(), steps.end()) - steps.begin();
        if (steps[from] < 3) break;
        if (inView(tops[from])) steps[from] = 0;
        else
            for (int i = static_cast<int>(from); i >= 0; i = next[i]) path.push_back(tops[i]);
    }
    if (path.empty()) return say("%d roofs about, and no way over them", static_cast<int>(n)), false;
    Act act("roofs");
    put(path[0]), arrive(", on the roofs");
    say("%d roofs to go", static_cast<int>(path.size()));
    for (size_t i = 1; i < path.size(); i++) {
        if (g_now > g_whistleAt) whistle(him.dist);
        if (!hop(path[i], 3)) return true;
        if (struck()) break;
    }
    Vector3 down;
    bool found = false;
    for (int i = 0; i < 24 && !found; i++) {  // and down, not on their head
        const Vector3 to = ahead(heading(me.at, him.at) + (i % 2 ? 1 : -1) * i * .13f);
        const float d = 14 + i * .3f;
        found = floorAt(me.at.x + to.x * d, me.at.y + to.y * d, me.at.z - 1, &down, 2.6f, 5) && roomAt(down) && openSky(down) && !deep(down, .6f);
    }
    g_kind = kUsual;
    if (!found) haunt(9);  // the ghost sinks down the wall
    else if (hop(down, 2)) g_rest = g_now + .8;
    return true;
}

// ---- By day ----

bool atBeach() {
    return std::any_of(std::begin(kBeaches), std::end(kBeaches), [](const float* b) { return std::hypot(b[0] - me.at.x, b[1] - me.at.y) < 270; });
}

// He lies in the sun and hurts nobody.
void beach(bool called) {
    if (!make()) return;
    dress();
    Vector3 spot;
    bool found = false;
    for (int i = 0; i < 90 && !found; i++) {
        const Vector3 to = ahead(rnd(0, 2 * kPi));
        const float d = rnd(22, 60);
        found = groundAt(me.at.x + to.x * d, me.at.y + to.y * d, d, &spot) && roomAt(spot) && openSky(spot) && !onScreen(up(spot, 2.3f)) && !inView(spot);
        if (!found && i % 6 == 5) frame(), seePlayer();
    }
    if (!found) {
        if (called) showNotification(tr("El Silbón: no room to sunbathe here", "El Silbón: itt nincs hely napozni"));
        return remove();
    }
    clipReady(kSunDict);
    Act act("beach");
    put(spot);
    const float yaw = rnd(0, 2 * kPi);
    ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw = yaw);
    const Vector3 f = ahead(yaw), l = ahead(yaw + kPi / 2);
    constexpr struct { uint64_t what; float side, front; } kThings[] = {{kTowel, 0, 0}, {kParasol, 1.5f, .8f}, {kCoolbox, -1.2f, .9f}, {kBall, -1.7f, -.6f}};
    std::vector<Object> things;
    for (const auto& t : kThings) {
        Vector3 g;
        Object o;
        if (floorAt(spot.x + l.x * t.side + f.x * t.front, spot.y + l.y * t.side + f.y * t.front, spot.z, &g, 1, 1.5f) && spawnObject(t.what, up(g, .01f), &o)) things.push_back(keep(o, 3600, true)), ENTITY::SET_ENTITY_HEADING(o, yaw);
    }
    say("he sunbathes, %.0f m from them", him.dist);
    bool lies = false;
    double up_ = 0, waved = 0;
    static bool hinted;
    while (step() && (called || !isNight()) && him.dist < 600 && !g_press) {
        watch();
        if (him.seen && him.dist < 25 && !hinted) hinted = true, tell(tr("By day he does no harm. He only sunbathes.", "Nappal nem bánt senkit. Csak napozik."));
        if (!lies && g_now > up_ && clipReady(kSunDict)) dance(kSunDict, kBaseClip), lies = true, g_pose = nullptr;
        if (lies && struck()) halt(), lies = false, up_ = g_now + 4, playAt("groan", him.at, 40);  // now really
        if (!lies && g_now < up_) turnTo(heading(him.at, me.at), 5), g_pose = g_now < up_ - 2 ? &pose::Shrug : &pose::Hips;
        if (lies && him.dist < 9 && g_now > waved) waved = g_now + 15;
        if (lies && g_now < waved - 12.5) between(pose::WaveA, pose::WaveB, swing(9));
        else if (lies) g_pose = photo() ? &pose::Flex : nullptr;
    }
    for (const Object o : things) keep(o, 0, true);
    for (Thing& t : g_things)
        if (std::find(things.begin(), things.end(), t.what) != things.end()) t.until = g_now;
    if (there(him.ped)) him.seen ? vanish() : hide();
    remove();
}

// ---- The mini ----

// A trick of theirs was broken off. When it was the game that took him, hunt() brings him back.
void broken() {
    if (there(him.ped)) breakOff(), wait(20);
}

// He comes up to their knee and kicks their ankles. That is all he can do, and three bullets are enough for him.
void miniHunt() {
    Act act("mini");
    static bool hinted;
    int lives = 3;
    double kicked = -9, next = 0, squeak = g_now + 1, hurt = 0;
    bool hit = false;
    for (;;) {
        if (!step()) return broken();
        if (morning()) return;
        watch();
        if (me.car.valid() && me.speed > 5 && him.dist < 2.3f) lives = 0, say("run over");
        else if (struck(.12)) lives--, hurt = g_now + .5, playAt("mini_hurt", him.at, 60), say("the mini is hit");
        if (lives <= 0) break;
        if (g_now > squeak) squeak = g_now + rnd(7, 12), both(kWhistleL, "wmini", g_whistleFrom = heading(me.at, him.at), g_whistleLoud = std::clamp(1.1f - him.dist / 60, .15f, .9f));
        if (!hinted && him.seen && him.dist < 25) hinted = true, tell(tr("The mini Silbón. He only kicks your ankles. Shoot him, or run him over.", "A mini Silbón. Csak a bokádat rugdossa. Lődd le, vagy üsd el."));
        const float t = static_cast<float>(g_now - kicked);
        g_quick = t < .5f ? 40.f : kQuick;
        g_pose = g_now < hurt ? &pose::Stagger : t < .17f ? &pose::KickBack : t < .34f ? &pose::KickOut : t > .7f && g_now < next ? &pose::Flex : nullptr;
        if (t > .24f && !hit) {
            hit = true;
            if (him.dist < 2.4f) playAt(me.car.valid() ? "bang" : "kick", him.at, 40), PAD::SET_CONTROL_SHAKE(0, 120, 130);
            const int has = ENTITY::GET_ENTITY_HEALTH(me.ped);
            if (him.dist < 1.3f && !me.car.valid() && has > ENTITY::GET_ENTITY_MAX_HEALTH(me.ped, FALSE) * 6 / 10) ENTITY::SET_ENTITY_HEALTH(me.ped, has - 2, him.ped, FALSE, FALSE);
            if (rnd(0, 1) < .3f) playAt("mini_laugh", him.at, 40);
        }
        const float reach = me.car.valid() ? 1.9f : .8f;
        const bool stays = g_now < hurt || t < .5f || dogNear() || (me.adrift && him.dist < (him.behind ? 115 : 170));
        come(stays || him.dist < reach ? 0 : std::clamp(me.speed + 1.5f, 4.5f, 7.5f), .35f);
        if (!stays && him.dist < reach + .2f && g_now > next && std::fabs(him.at.z + 1 - me.at.z) < 1.2f) kicked = g_now, next = g_now + rnd(1.1f, 1.6f), hit = false;
    }
    // And off he flies.
    const Vector3 from = him.at, way = ahead(me.car.valid() && me.speed > 5 ? heading({}, me.way) : heading(me.at, him.at));
    playAt("mini_die", from, 120);
    halt();
    for (const double begun = g_now; g_now < begun + 1.5;) {
        if (!step()) break;
        const float t = static_cast<float>(g_now - begun);
        between(pose::FlailA, pose::FlailB, swing(24)), g_quick = 30;
        him.at = vec(from.x + way.x * 19 * t, from.y + way.y * 19 * t, from.z + 11 * t - 2 * t * t);
        place(him.ped, up(him.at, him.root));
        ENTITY::SET_ENTITY_ROTATION(him.ped, vec(t * 15, t * 9, him.yaw), 2, TRUE);
    }
    if (!there(him.ped)) return;
    him.seen ? blink(hide) : hide();
    ENTITY::SET_ENTITY_ROTATION(him.ped, vec(0, 0, him.yaw), 2, TRUE);
    moneyAdd(VH_MONEY_WALLET, 200);
    say("the mini is dead");
    showNotification(tr("Mini Silbón: dead. +$200", "Mini Silbón: kész. +200 dollár"));
    wait(relief());
}

// ---- The giant ----

// As high as a house of eight floors, and as slow to turn as a ship. He can be killed. It takes a while.
void giantHunt() {
    Act act("giant");
    constexpr float kHits = 250;
    static bool hinted;
    const float s = him.size;
    double blast = 0;
    float walked = 0, near_ = 0;
    Vector3 last = him.at;
    g_life = 1, g_hurlAt = g_now + 12;
    playAt("giant", up(him.at, 2.2f * s), 450);
    for (;;) {
        if (!step()) return g_life = -1, broken();
        if (morning()) return void(g_life = -1);
        watch(), stir();
        if (const Hit hit = struck(.07)) g_life -= (hit == kHeadShot ? 2 : 1) / kHits;
        if (g_now > blast && FIRE::IS_EXPLOSION_IN_SPHERE(-1, up(him.at, 1.1f * s), 1.45f * s)) g_life -= 16 / kHits, blast = g_now + .6, playAt("groan", up(him.at, 1.8f * s), 250);
        if (g_life <= 0) break;
        if (!hinted && him.seen) hinted = true, tell(tr("The giant Silbón. He is fast, but he turns slowly. Get into a house, there he cannot reach you. Or shoot, a lot.", "Az óriás Silbón. Gyors, de lassan fordul. Menj be egy házba, ott nem ér el. Vagy lődd, nagyon sokat."));
        walked += flat(last, him.at), last = him.at;
        if (walked > .84f * s) {  // the ground shakes
            walked = 0, playAt("step", him.at, 300);
            if (him.dist < 110) PAD::SET_CONTROL_SHAKE(0, 150, static_cast<int>(220 * (1 - him.dist / 110)));
        }
        feel(std::clamp(.75f - him.dist / 200, 0.f, .7f));
        const bool rest = g_now < g_rest || dogNear() || g_menuOpen || (me.adrift && him.dist < (him.behind ? 115 : 170));
        g_pose = nullptr, g_quick = 4;
        if (me.indoors) {  // he looks in, and it is no use: he waits for them
            const bool at = him.dist < 2 * s;
            if (at) g_pose = &pose::Peer, g_quick = 2.2f, near_ = 0;
            come(at || rest ? 0 : 7.4f, 2);
            if (at && !playing(kSpeakL) && rnd(0, 1) < g_dt / 12) whisper(3);
            continue;
        }
        if (!rest && me.car.valid() && him.dist < 1.27f * s) {
            if (g_tosses >= 2 || me.bike) return sack(me.bike ? "picked off the bike by the giant" : "picked out of the car by the giant");
            toss();
            last = him.at;
            continue;
        }
        near_ = him.dist < .87f * s && !me.car.valid() ? near_ + g_dt : 0;
        if (!rest && near_ > .7f) {  // he stoops for them: his hand goes to where they are about to be
            playAt("groan", up(him.at, 1.5f * s), 200);
            const Vector3 from = him.at;
            halt();
            const bool down = perform({{1.1f, &pose::Stoop}, {1.3f, &pose::Scoop}}, 1, [&](float t) {
                if (t > .75f) return true;
                const Vector3 hand = palm(1, pose::Stoop);
                const float part = ease(t / .75f), left = 1.1f - t;
                Vector3 feet = vec(me.at.x + me.way.x * left - hand.x + him.at.x, me.at.y + me.way.y * left - hand.y + him.at.y, him.at.z);
                const float d = flat(from, feet), most = std::min(1.f, .4f * s / std::max(.1f, d)) * part;
                feet = vec(mix(from.x, feet.x, most), mix(from.y, feet.y, most), him.at.z);
                floorAt(feet.x, feet.y, feet.z, &feet, 2.5f, 4);
                return turnTo(heading(him.at, me.at), 1), stand(feet), true;
            });
            if (!down) return g_life = -1, broken();
            watch();
            if (flat(palm(1), me.at) < .3f * s && !me.indoors && !me.car.valid()) return sack("picked up by the giant");
            near_ = 0, g_rest = g_now + 1.8;
            playAt("thud", him.at, 200);
            last = him.at;
            continue;
        }
        if (!rest && g_set.on[kHurl] && him.seen && him.dist > 24 && him.dist < 110 && g_now > g_hurlAt && hurl()) {
            last = him.at;
            continue;
        }
        come(rest ? 0 : 7.4f, 2);
    }
    // He falls like a tree.
    say("the giant falls");
    g_life = -1, halt(), quiet(.5f);
    playAt("giant_die", up(him.at, 1.8f * s), 450);
    perform({{.5f, &pose::Stagger, kSlower}, {.9f, &pose::Stagger}});
    const Vector3 f = ahead(him.yaw);
    for (const double begun = g_now; g_now < begun + 3.4;) {
        if (!step()) break;
        const float t = static_cast<float>(g_now - begun) / 3.4f, a = kPi / 2 * std::min(1.f, t * t * t);
        g_pose = t < .5f ? &pose::FlailA : &pose::Fall, g_quick = 3;
        place(him.ped, vec(him.at.x - f.x * him.root * std::sin(a), him.at.y - f.y * him.root * std::sin(a), him.at.z + him.root * std::cos(a) + .16f * s * std::sin(a)));
        ENTITY::SET_ENTITY_ROTATION(him.ped, vec(a, 0, him.yaw), 2, TRUE);
    }
    playAt("giant_fall", him.at, 450);
    PAD::SET_CONTROL_SHAKE(0, 900, 255);
    for (const double end = g_now + 5; g_now < end && step();) {}
    if (!there(him.ped)) return;
    blink(hide);
    ENTITY::SET_ENTITY_ROTATION(him.ped, vec(0, 0, him.yaw), 2, TRUE);
    moneyAdd(VH_MONEY_WALLET, 5000);
    tell(tr("You killed the giant Silbón. +$5000", "Megölted az óriás Silbónt. +5000 dollár"));
    wait(relief());
}

}  // namespace
