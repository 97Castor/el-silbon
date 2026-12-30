// The player is him: the first line of the menu. Their own character waits unseen meanwhile, always where he is, and so do the
// game's saves: one with him in it would be no good.
#pragma once
#include "shows.h"
#include "tear.h"

namespace {

enum Deed { kDoCatch = 1, kDoSpill = 2, kDoLift = 4, kDoBeast = 8, kDoLeap = 16, kDoScream = 32, kDoWhistle = 64, kDoHit = 128, kDoGun = 256 };
constexpr struct {
    int vk, pad;    // VK_GAMEPAD_*
    uint32_t hold;  // and the same button for holdGamePad
    int deed;
    const char *key, *button, *en, *hu;
} kDeeds[] = {
    {'E', 0xC4, 0x2000, kDoCatch, "E", "B", "Catch someone, into the sack", "Elkapod, és be a zsákba"},
    {'G', 0xCE, 8, kDoSpill, "G", "Right", "Throw them out of the sack", "Kidobod a zsákból"},
    {'T', 0xC7, 0x0200, kDoLift, "T", "RB", "Lift a car, then throw it", "Kocsit felkapsz, aztán eldobsz"},
    {'Q', 0xCD, 4, kDoBeast, "Q", "Left", "Throw an alligator", "Aligátort dobsz"},
    {VK_SPACE, 0xC5, 0x4000, kDoLeap, "Space", "X", "Giant leap: cars, roofs", "Óriásugrás: kocsira, tetőre"},
    {VK_LBUTTON, 0xCA, VH_PADMASK_RT, kDoHit, "Click", "RT", "Hit: people and cars fly", "Pofon: ember, kocsi repül"},
    {'R', 0xCB, 1, kDoScream, "R", "Up", "Scream, and run wild", "Sikoly, és megvadulsz"},
    {'X', 0xCC, 2, kDoWhistle, "X", "Down", "Whistle: they freeze", "Fütty: megdermednek"},
    {'C', 0xD2, 0x80, kDoGun, "C", "R3", "Weapon: out, another, away", "Fegyver: elő, másik, el"},
};
constexpr struct { int vk; uint32_t hold; const char *key, *button; } kGetIn = {'F', 0x8000, "F", "Y"};  // the game's own: he gets into a car as anyone does
constexpr size_t kRoom = 12;  // so many go into the sack

auto* const g_holdPad = newer<decltype(::holdGamePad)>("holdGamePad");
auto* const g_holdMenuSave = newer<decltype(::holdPauseSave)>("holdPauseSave");

std::atomic<int> g_deeds;  // what they pressed
std::atomic<bool> g_byPad;
uint32_t g_waits;          // the saves that wait
double g_beFrom;
Vector3 g_aim;             // 30 m from him, where they look
Entity g_on;               // the car he stands on
float g_roof;

void hint(const char* text) { hudSubtitle(text, 1800); }

// ---- His weapons: the game's own, and it aims, shoots and loads with them as with anyone's ----

constexpr struct { uint32_t key; const char *en, *hu; } kGuns[] = {
    {0x63701876, "Pistol", "Pisztoly"}, {0xA4C51AAE, "Shotgun", "Sörétes puska"}, {0x5DD5E66D, "Assault rifle", "Gépkarabély"}, {0xF2FB85F4, "Machine gun", "Géppuska"}, {0x1FEF3CBD, "Rocket launcher", "Rakétavető"}};
constexpr uint32_t kUnarmed = 0xA2719263;
constexpr int kShoots = kDoHit | kDoScream;  // with one in his hand a click shoots, and R loads
auto* const g_ammo = newer<decltype(::pedAmmo)>("pedAmmo");
auto* const g_load = newer<decltype(::pedAmmoSet)>("pedAmmoSet");
int g_gun = -1;  // which one he has out, -1 none
bool g_drawn;    // it is in his hand: for his tricks he needs both

void draw(bool out) {
    g_drawn = out;
    WEAPON::SET_CURRENT_PED_WEAPON(him.ped, out ? kGuns[g_gun].key : kUnarmed, TRUE, 0, FALSE, FALSE, 0);
}
void feed() {  // he never runs out
    VhAmmo a[8];
    const int n = g_ammo && g_load ? std::min(8, g_ammo(him.ped, a, 8)) : 0;
    for (int i = 0; i < n; i++)
        if (a[i].total < 500) g_load(him.ped, a[i].weapon, a[i].rounds ? a[i].rounds : a[i].magazineSize, 900);
}
// The next one, and after the last one none
void nextGun() {
    const int before = std::exchange(g_gun, -1);
    for (int i = before + 1; i < static_cast<int>(std::size(kGuns)) && there(him.ped); i++) {
        if (!WEAPON::HAS_PED_GOT_WEAPON(him.ped, kGuns[i].key, 0, FALSE) && !giveWeapon(him.ped, kGuns[i].key)) {
            say("the game gives him no %s", kGuns[i].en), frame();
            continue;
        }
        g_gun = i, draw(true), feed();
        return say("a weapon in his hand: %s", kGuns[i].en), hint(tr(kGuns[i].en, kGuns[i].hu));
    }
    if (!there(him.ped)) return;
    draw(false), say("no weapon in his hand");
    hint(before < 0 ? tr("The game gives you no weapon here", "Itt nem ad fegyvert a játék") : tr("Weapon away", "Fegyver eltéve"));
}

// ---- Whom and what he can lay hands on ----

bool flies(Entity e) { return std::any_of(g_air.begin(), g_air.end(), [&](const Flight& f) { return f.what == e; }); }
bool folk(Entity p) {  // not he, not the two leads, and nobody he has already, nor a part of them
    if (!there(p) || p == him.ped || p == g_own || p == g_twin.made || ENTITY::IS_ENTITY_DEAD(p) || !PED::IS_PED_HUMAN(p) || flies(p)) return false;
    const uint64_t model = modelOf(p);
    return model != kJason && model != kLucia && std::find(g_turned.begin(), g_turned.end(), p) == g_turned.end() && std::none_of(g_full.begin(), g_full.end(), [&](const Catch& c) { return c.top == p; });
}
bool onFoot(Entity p) { return folk(p) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE); }
bool loot(Entity c) { return there(c) && !flies(c); }

// The one within RADIUS metres of him that OK is true for: near, and rather where they look
template <class F>
Entity nearest(int kind, float radius, F ok) {
    Entity list[64], best{};
    float least = 1e9f;
    const int n = std::min(64, g_near(kind, &him.at, radius, list, 64));
    for (int i = 0; i < n; i++) {
        if (!ok(list[i])) continue;
        const Vector3 at = where(list[i]);
        const float score = flat(him.at, at) - 3 * std::cos(heading(him.at, at) - me.yaw);
        if (score < least) least = score, best = list[i];
    }
    return best;
}
Ped prey(Vector3 at) {
    Entity list[32];
    const int n = std::min(32, g_near(VH_WORLD_PEDS, &at, 40, list, 32));
    const auto one = std::find_if(list, list + n, folk);
    return one == list + n ? Ped{} : *one;
}

// What the middle of the picture is on, within MOST metres. FALSE: nothing, and TO is out there in the air
bool aim(float most, Vector3* to, VhRayHit* hit, Entity past) {
    const float level = std::cos(me.pitch), first = dist(me.cam, me.at) + .3f;
    const Vector3 way = vec(-std::sin(me.yaw) * level, std::cos(me.yaw) * level, std::sin(me.pitch));
    const Vector3 from = vec(me.cam.x + way.x * first, me.cam.y + way.y * first, me.cam.z + way.z * first), end = vec(from.x + way.x * most, from.y + way.y * most, from.z + way.z * most);
    *hit = {};
    const bool is = g_ray(&from, &end, VH_RAY_ALL, past, VH_RAY_THROUGH_GLASS, hit) == 1;
    return *to = is ? hit->pos : end, is;
}
Vector3 aimAt(Vector3 from, float speed, float* time, Entity what) {
    VhRayHit hit{};
    Vector3 to;
    const bool is = aim(75, &to, &hit, what);
    if (!is) to.z = rayDown(to.x, to.y, to.z + 2, to.z - 300, &hit) ? hit.pos.z : him.at.z;
    const float d = flat(from, to);
    *time = airTime(from, to, speed);
    if (!is) *time = std::clamp(std::sqrt(std::max(0.f, d * std::tan(std::clamp(me.pitch, 0.f, 1.2f)) + from.z - to.z) / 4.9f), *time, 7.f);  // they look up: a high arc
    return to;
}

// ---- What the world makes of it ----

void scatter(Vector3 at, float far_) {  // the police stay
    Entity list[64];
    const int n = std::min(64, g_near(VH_WORLD_PEDS, &at, far_, list, 64));
    for (int i = 0; i < n; i++) {
        if (!onFoot(list[i]) || std::binary_search(std::begin(kCops), std::end(kCops), modelOf(list[i]))) continue;
        TASK::TASK_FLEE_PED(list[i], him.ped, 200, static_cast<Any>(-1));
        if (i < 8) AUDIO::PLAY_PAIN(list[i], 7, 0, FALSE, FALSE);
    }
}

// He comes down like a bomb: the cars fly apart, whoever is under him is done for, and the rest run.
void shock(Vector3 at) {
    playAt("thud", at, 140), playAt("bang", at, 140);
    PAD::SET_CONTROL_SHAKE(0, 300, 230);
    FIRE::ADD_EXPLOSION(at, 0, 0.f, FALSE, TRUE, .4f);  // unseen, unheard and harmless: the picture shakes
    Entity list[48];
    int n = std::min(48, g_near(VH_WORLD_VEHICLES, &at, 9, list, 48)), cars = 0;
    for (int i = 0; i < n; i++) {
        if (!loot(list[i])) continue;
        const Vector3 is = where(list[i]), way = ahead(heading(at, is));
        const float hard = 1.1f - flat(at, is) / 10;
        ENTITY::SET_ENTITY_DYNAMIC(list[i], TRUE);
        push(list[i], vec(way.x * 11 * hard, way.y * 11 * hard, 6 * hard));
        ENTITY::SET_ENTITY_ANGULAR_VELOCITY(list[i], vec(-way.y * 2 * hard, way.x * 2 * hard, 0));
        alarm(list[i]), cars++;
    }
    n = std::min(48, g_near(VH_WORLD_PEDS, &at, 2.6f, list, 48));
    for (int i = 0; i < n; i++)
        if (onFoot(list[i])) ENTITY::SET_ENTITY_HEALTH(list[i], 0, him.ped, FALSE, FALSE);
    say("he comes down, and %d cars fly", cars);
    scatter(at, 28);
}

// ---- His deeds ----

// The player moves him from here on, as the game moves anyone.
void loose() {
    TASK::CLEAR_PED_TASKS(him.ped, TRUE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, FALSE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, TRUE, TRUE, FALSE);
    him.gait = 1, him.ghost = him.low = him.clip = him.behind = false, him.given = g_now;
}

// He has WHOM by the collar, out of a car too: up before his face, in two, and into the sack.
void snatch(Ped whom) {
    Act act("snatch");
    keep(whom, 60, false);
    const Entity car = PED::IS_PED_IN_ANY_VEHICLE(whom, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(whom, FALSE) : Entity{};
    AUDIO::PLAY_PAIN(whom, 7, 0, FALSE, FALSE);
    askTwin(whom);
    if (!g_on.valid()) {  // he is with them before they can turn round
        halt();
        if (!car.valid()) TASK::CLEAR_PED_TASKS_IMMEDIATELY(whom, FALSE, FALSE), TASK::TASK_STAND_STILL(whom, -1), ENTITY::FREEZE_ENTITY_POSITION(whom, TRUE);
        playAt("swish", him.at, 40, .7f);
        const Vector3 from = him.at;
        const float run = std::clamp(flat(from, where(whom)) / 16, .1f, .6f);
        g_pose = &pose::Reach, g_quick = 22;
        for (const double begun = g_now; g_now < begun + run;) {
            if (!step() || !there(whom)) return dropTwin(), there(whom) ? release(whom) : void();
            const Vector3 to = where(whom);
            const float d = std::max(.1f, flat(from, to)), t = ease(static_cast<float>(g_now - begun) / run);
            Vector3 feet = toward(from, to, std::max(0.f, 1 - (car.valid() ? 1.7f : .75f) / d) * t);
            feet.z = mix(from.z, to.z - 1, t);  // from a roof too, or up to one
            floorAt(feet.x, feet.y, feet.z, &feet, 1.5f, car.valid() ? 6.f : 1.5f);  // the car may be in the air
            stand(feet), turnTo(heading(from, to), 16);
        }
    }
    if (car.valid()) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(whom, FALSE, FALSE), TASK::TASK_STAND_STILL(whom, -1);
        if (there(car)) _UNNAMED::SMASH_VEHICLE_WINDOW(car, 0), playAt("glass", where(car), 60);
    }
    ENTITY::FREEZE_ENTITY_POSITION(whom, TRUE);
    ENTITY::SET_ENTITY_COLLISION(whom, FALSE, FALSE, FALSE);
    if (pack(whom)) bones(.9f), say("in the sack: %d", static_cast<int>(g_full.size()));
}

// And out of it again, one after the other as long as they hold the button: each flies where they look.
void spill() {
    Act act("spill");
    halt();
    do {
        const auto [whom, legs] = g_full.back();
        const bool torn = legs.valid();
        g_full.pop_back(), swell();
        if (!there(whom) || (torn && !there(legs))) {
            erase(torn ? whom : Ped{}), erase(legs);
            continue;
        }
        Weight hang{palm(1), {}};
        const bool out = perform({{.18f, &pose::Dig}, {.32f, &pose::Wind}, {.44f, &pose::Throw, kFaster}}, 1, [&, whom = whom](float t) {  // by the collar
            if (!there(whom)) return false;
            turnTo(me.yaw, 14);
            if (t > .1f) ENTITY::SET_ENTITY_VISIBLE(whom, TRUE);
            const Vector3 hand = palm(1, *g_pose), falls = dangle(hang, hand), way[2] = {plus({}, falls, -1), torn ? falls : vec(0, 0, -1)}, hip = plus(hand, way[0], -kCollar);
            return lay(whom, torn ? kTop : kWhole, {hip, hip}, way, him.yaw + kPi, torn ? 0.f : 1.f), true;
        });
        if (!there(whom)) {
            erase(legs);
            continue;
        }
        if (!out) {
            torn ? (erase(whom), erase(legs)) : release(whom);
            break;
        }
        float time;
        const Vector3 to = aimAt(where(whom), 30, &time, whom), side = ahead(heading(him.at, to) + kPi / 2);
        if (torn) {
            place(legs, where(whom));
            const float apart = std::min(1.4f, .1f * flat(him.at, to));
            Vector3 beside = vec(to.x + side.x * apart, to.y + side.y * apart, to.z);
            floorAt(beside.x, beside.y, beside.z, &beside, 1, 2);
            hurlHalf(whom, kTop, to, time), hurlHalf(legs, kLegsOnly, beside, time * 1.07f);
        } else {
            straighten(whom);
            ENTITY::SET_ENTITY_INVINCIBLE(whom, FALSE);
            launch(whom, up(to, .5f), time, vec(9, 0, 3), true, Flight::kFalls);
            AUDIO::PLAY_PAIN(whom, 7, 0, FALSE, FALSE);
        }
        playAt("swish", him.at, 60);
        say("one flies out of the sack, %.0f m%s", flat(him.at, to), torn ? ", in two" : "");
        if (!perform({{.2f, &pose::ThrowEnd, kSlower}})) break;
    } while (!g_full.empty() && (g_down('G') || g_down(0xCE)));
    if (there(him.ped)) perform({{.2f, &pose::Stand}});
}

bool grounded() {
    VhRayHit hit{};
    return rayDown(him.at.x, him.at.y, him.at.z + .5f, him.at.z - .8f, &hit);
}

// CAR is over his head and goes where he goes, by its speed alone: a car with people in it that hung on his body took the game down
// (0.13.0). LIES: how it lies across him. FALSE when it is gone, or caught on something.
bool carry(Entity car, float over, float lies) {
    if (!hoist(car, over, me.way) || dist(where(car), palms(over)) > 4) return false;
    const float off = std::remainder(him.yaw + lies - ENTITY::GET_ENTITY_HEADING(car), 2 * kPi);
    return ENTITY::SET_ENTITY_ANGULAR_VELOCITY(car, vec(0, 0, std::clamp(off * 8, -6.f, 6.f))), true;
}

// CAR goes up over his head with everyone in it, he walks about with it, and then it flies and bursts.
void lift(Entity car) {
    Act act("lift");
    static bool told;
    keep(car, 60, false);
    const bool heavy = VEHICLE::VI_IS_BIG_VEHICLE(car) != FALSE;
    playAt(heavy ? "groan" : "lift", him.at, 110);
    const Raised r = raise(car, false, heavy ? .95f : .6f, &g_aim);
    if (!there(car) || !there(him.ped)) return;
    if (r.rose < std::max(.3f, r.top * .4f)) return say("that car does not come up: %.1f of %.1f m", r.rose, r.top), hint(tr("That one does not come up", "Ez nem jön fel"));
    const float over = where(car).z - palms().z, lies = ENTITY::GET_ENTITY_HEADING(car) - him.yaw;
    say("he has a car over his head, %.1f m up, %s", r.rose, VEHICLE::IS_VEHICLE_SEAT_FREE(car, -1) ? "nobody drives it" : "with its driver");
    if (!told) told = true, hint(tr("The same button or a click: it flies where you look", "Ugyanaz a gomb vagy kattintás: oda repül, ahova nézel"));
    loose(), g_deeds = 0;
    bool thrown = false;
    while (!(thrown && grounded()) && step() && carry(car, over, lies)) {
        g_pose = &pose::Lift, him.shiver = heavy ? 2.f : .8f;
        keep(car, 60, false);
        thrown |= (g_deeds.exchange(0) & (kDoLift | kDoHit)) != 0;
    }
    if (!there(car) || !there(him.ped)) return;
    halt();
    if (!thrown || !perform({{.2f, &pose::Heave}, {.34f, &pose::Hurl, kFaster}}, heavy ? 1.3f : 1, [&](float) { return turnTo(me.yaw, 12), hoist(car, over); })) {
        const Vector3 way = ahead(him.yaw);
        return there(car) ? release(car), push(car, vec(way.x * 5, way.y * 5, 1)) : void();  // it drops before him
    }
    float time;
    const Vector3 from = where(car), to = aimAt(from, 30 * std::sqrt(g_set.strength), &time, car), way = ahead(heading(from, to));
    launch(car, to, time, vec(-way.y * 2.6f, way.x * 2.6f, .8f), false, Flight::kBursts);
    playAt("swish", him.at, 90);
    say("the car flies %.0f m in %.1f s", flat(from, to), time);
    perform({{.2f, &pose::Follow, kSlower}, {.45f, &pose::Stand}});
}

// One blow, and whoever or whatever it meets flies. He walks on meanwhile.
void smack() {
    Act act("smack");
    if (!perform({{.12f, &pose::Wind}, {.24f, &pose::Throw, kFaster}})) return;
    const Vector3 way = ahead(me.yaw), chest = up(him.at, 1.2f);
    const Ped whom = nearest(VH_WORLD_PEDS, 3.4f, onFoot);
    const Entity car = whom.valid() ? Entity{} : nearest(VH_WORLD_VEHICLES, 4.6f, loot);
    if (whom.valid()) {
        keep(whom, 20, false);
        const float d = std::max(1.f, room(chest, vec(chest.x + way.x * 18, chest.y + way.y * 18, chest.z + 2), whom) - .6f);
        Vector3 to = vec(him.at.x + way.x * d, him.at.y + way.y * d, him.at.z);
        floorAt(to.x, to.y, to.z, &to, 3, 12);
        launch(whom, up(to, .5f), std::max(.3f, d / 19), vec(8, 0, 4), true, Flight::kFalls);
        AUDIO::PLAY_PAIN(whom, 7, 0, FALSE, FALSE), playAt("kick", chest, 60), playAt("thud", chest, 60);
        say("a slap: one flies %.0f m", d);
    } else if (car.valid()) {
        ENTITY::SET_ENTITY_DYNAMIC(car, TRUE);
        push(car, vec(way.x * 17, way.y * 17, 5)), ENTITY::SET_ENTITY_ANGULAR_VELOCITY(car, vec(-way.y * 2, way.x * 2, 2));
        alarm(car), playAt("bang", where(car), 90);
        say("a slap: a car slides away");
    } else playAt("swish", him.at, 30, .6f);
    if (whom.valid() || car.valid()) PAD::SET_CONTROL_SHAKE(0, 140, 220);
    perform({{.16f, &pose::ThrowEnd, kSlower}});
}

// They hear him three streets away, and for a while he is beside himself.
void scream() {
    Act act("scream");
    play(kVoice, "rage", 1);
    PAD::SET_CONTROL_SHAKE(0, 500, 200);
    g_rage = g_now + 14;
    scatter(him.at, 45);
    Entity list[48];
    const int n = std::min(48, g_near(VH_WORLD_VEHICLES, &him.at, 26, list, 48));
    for (int i = 0; i < n; i++) {
        if (!loot(list[i])) continue;
        alarm(list[i]);
        for (const int glass : {0, 1, 6}) _UNNAMED::SMASH_VEHICLE_WINDOW(list[i], glass);
        if (i < 4) playAt("glass", where(list[i]), 50, .7f);
    }
    perform({{.18f, &pose::Roar}, {.95f, &pose::Roar}, {1.2f, &pose::Stand}});
}

// His whistle, from close by: whoever hears it cannot move.
void lure() {
    Act act("whistle");
    both(kWhistleL, rnd(0, 1) < .5f ? "whistle_m1a" : "whistle_m1b", me.yaw, .9f);
    Entity list[64];
    const int n = std::min(64, g_near(VH_WORLD_PEDS, &him.at, 35, list, 64));
    int still = 0;
    for (int i = 0; i < n; i++)
        if (onFoot(list[i])) TASK::TASK_STAND_STILL(list[i], 8000), still++;
    say("%d people stand still", still);
}

// He is on the roof of CAR, and whoever drives it wants to be somewhere else.
void ride(Entity car, float roof) {
    Act act("ride");
    static bool told;
    keep(car, 60, false);
    hangOn(car, roof), g_on = car, g_roof = roof, g_deeds = 0;
    playAt("bang", where(car), 90), playAt("glass", where(car), 60);
    PAD::SET_CONTROL_SHAKE(0, 200, 220);
    for (const int glass : {0, 1, 6, 2, 3}) _UNNAMED::SMASH_VEHICLE_WINDOW(car, glass);
    alarm(car);
    if (const Ped driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1); folk(driver)) {
        TASK::TASK_VEHICLE_DRIVE_WANDER(driver, car, 32.f, 786468, FALSE);
        AUDIO::PLAY_PAIN(driver, 7, 0, FALSE, FALSE);
    }
    say("he is on the roof of a car, %.2f m over its middle", roof);
    if (!told) told = true, hint(tr("Catch: the driver. Hit: the roof gives way. Leap: off again", "Elkapás: a sofőr. Pofon: beszakad a tető. Ugrás: le róla"));
    int deeds = 0, hits = 0;
    while (step() && there(car) && !(deeds & (kDoLeap | kDoLift)) && hits < 4) {
        g_pose = &pose::Perch, g_quick = 10;
        keep(car, 60, false);
        deeds = g_deeds.exchange(0);
        if (deeds & kDoCatch) {
            Ped whom{};
            for (int seat = -1; seat < 3 && !whom.valid(); seat++)
                if (const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, seat); folk(p)) whom = p;
            if (g_full.size() >= kRoom) hint(tr("The sack is full", "Tele a zsák"));
            else if (whom.valid()) snatch(whom);
            else hint(tr("There is nobody in it", "Nem ül benne senki"));
        } else if (deeds & kDoHit) {
            if (perform({{.12f, &pose::PerchUp}, {.2f, &pose::PerchDown, kFaster}}) && there(car)) {
                push(car, vec(me.way.x * .5f, me.way.y * .5f, -3));
                playAt("bang", where(car), 90), PAD::SET_CONTROL_SHAKE(0, 160, 220);
                if (++hits == 4) VEHICLE::EXPLODE_VEHICLE(car, TRUE, FALSE, him.ped), say("the car under him bursts");
            }
        } else if (deeds & kDoScream) scream();
        else if (deeds & kDoWhistle) lure();
    }
    g_on = {};
    if (!there(him.ped)) return;
    comeOff();
    if (!(deeds & kDoLeap)) {  // down beside it
        const Vector3 c = there(car) ? where(car) : him.at, side = ahead(him.yaw + kPi / 2);
        VhRayHit hit{};
        if (rayDown(c.x + side.x * 2.3f, c.y + side.y * 2.3f, c.z + 1, c.z - 60, &hit)) stand(hit.pos);
    }
    g_deeds |= deeds & (kDoLeap | kDoLift);
}

// Where a leap ends: on the ground, on the roof over the wall they look at, on a car. FALSE: nowhere
bool landing(Vector3* to, Entity* car) {
    VhRayHit hit{}, other{};
    const bool is = aim(42, to, &hit, him.ped);
    *car = {};
    if (is && ENTITY::DOES_ENTITY_EXIST(hit.entity) && ENTITY::IS_ENTITY_A_VEHICLE(hit.entity) && loot(hit.entity)) return *car = hit.entity, true;
    if (!is || hit.normal.z < .7f) {
        const Vector3 way = ahead(me.yaw);
        if (is && !me.indoors && rayDown(to->x + way.x * 1.3f, to->y + way.y * 1.3f, to->z + 60, to->z - 1, &other) && other.normal.z > .7f && other.pos.z < him.at.z + 32) *to = other.pos;
        else if (rayDown(to->x - way.x * .8f, to->y - way.y * .8f, to->z + .5f, to->z - 300, &other)) *to = other.pos;
        else return false;
    }
    float level;
    if (waterAt(to->x, to->y, &level) && level > to->z + 1.2f) to->z = level - 1;  // and there he swims
    Entity list[8];
    const int n = std::min(8, g_near(VH_WORLD_VEHICLES, to, 3.5f, list, 8));
    const auto one = std::find_if(list, list + n, loot);
    if (one != list + n) *car = *one;
    return true;
}

void jump(Vector3 to, Entity car) {
    Act act("leap");
    halt();
    const Vector3 from = him.at;
    const float roof = car.valid() ? roofOf(car) : 0;
    if (car.valid()) to = up(where(car), roof);
    const float rise = std::max(0.f, to.z - from.z), d = flat(from, to), high = d < 1 && from.z - to.z > .7f ? 0 : 2 + .1f * d + .12f * rise;
    const float time = std::max({.5f, d / 24, (rise + 4 * high) / 26, (from.z - to.z) / 28});
    if (!perform({{.12f, &pose::Crouch}}, 1, [&](float) { return turnTo(heading(from, to), 16), true; })) return;
    playAt("swish", him.at, 70);
    say("he leaps %.0f m, %.0f m up%s", d, to.z - from.z, car.valid() ? ", at a car" : "");
    for (const double begun = g_now; g_now < begun + time;) {
        if (!step()) return settle();
        if (there(car)) to = up(where(car), roof);  // it drives on
        const float t = std::min(1.f, static_cast<float>(g_now - begun) / time);
        stand(up(toward(from, to, t), 4 * high * t * (1 - t)));
        turnTo(heading(from, to), 10);
        g_pose = &pose::Leap, g_quick = 14;
    }
    if (there(car)) return ride(car, roof);
    stand(to);
    if (car.valid()) settle();  // it is gone
    shock(him.at);
    perform({{.08f, &pose::Land, kFaster}, {.16f, &pose::Land}, {.42f, &pose::Stand}});
}

void act(int deeds) {
    if (deeds & kDoLeap) {
        Vector3 to;
        Entity car;
        return landing(&to, &car) ? jump(to, car) : hint(tr("There is nothing to land on", "Ott nincs hova leérkezni"));
    }
    if (deeds & kDoScream) return scream();
    if (deeds & kDoWhistle) return lure();
    if (PED::IS_PED_SWIMMING(him.ped)) return hint(tr("Not in the water", "Vízben nem megy"));
    VhRayHit hit{};
    if (deeds != kDoHit && !grounded() && rayDown(him.at.x, him.at.y, him.at.z, him.at.z - 300, &hit)) {  // out of the air first
        if (ENTITY::DOES_ENTITY_EXIST(hit.entity) && ENTITY::IS_ENTITY_A_VEHICLE(hit.entity) && loot(hit.entity)) return jump(hit.pos, hit.entity);
        jump(hit.pos, {});
        if (!there(him.ped)) return;
    }
    if (deeds & kDoCatch) {
        const Ped whom = nearest(VH_WORLD_PEDS, 10, folk);
        if (g_full.size() >= kRoom) return hint(tr("The sack is full", "Tele a zsák"));
        return whom.valid() ? snatch(whom) : hint(tr("Nobody near enough", "Nincs elég közel senki"));
    }
    if (deeds & kDoSpill) return g_full.empty() ? hint(tr("The sack is empty", "Üres a zsák")) : spill();
    if (deeds & kDoLift) {
        const Entity car = nearest(VH_WORLD_VEHICLES, 8, loot);
        return car.valid() ? lift(car) : hint(tr("No car near enough", "Nincs elég közel kocsi"));
    }
    if (deeds & kDoBeast) return void(alligator());
    if (deeds & kDoHit) smack();
}

// What the game must not hear or do while the player is him. In every frame, those too in which a model that loads holds the script up
bool armed() { return g_gun >= 0 && !g_act; }
void guard() {
    static bool clicked;
    g_waits = holdGameSaves(2000);
    if (g_waits == 0xFFFFFFFF) g_waits = 0;  // it cannot be done here: be() has told them
    if (g_holdMenuSave) g_holdMenuSave(2000, tr("Be yourself again first, then save", "Előbb légy megint önmagad, aztán ments"));
    const bool click = g_down(VK_LBUTTON) != FALSE, shoots = armed();  // the mouse does not come to key()
    if (!PED::IS_PED_IN_ANY_VEHICLE(me.ped, FALSE, FALSE, FALSE)) {  // in a car every key is the game's
        uint32_t pad = 0;
        for (const auto& d : kDeeds)
            if (!shoots || !(d.deed & kShoots)) pad |= d.hold, blockGameKey(d.vk);
        if (g_act || g_black) pad |= kGetIn.hold, blockGameKey(kGetIn.vk);  // not in the middle of something
        if (!shoots) blockGameInput(VH_BLOCK_MOUSE);
        if (g_holdPad) g_holdPad(g_module, "El Silbon", pad);
        if (click && !clicked && !g_menuOpen && !shoots) g_deeds |= kDoHit, g_byPad = false;
    }
    clicked = click;
}

// Every frame that the player is him
void live() {
    static double next;
    if (g_gun >= 0 && armed() != g_drawn && there(him.ped)) draw(armed());
    guard();
    if (!there(him.ped) || !(PLAYER::PLAYER_PED_ID() == him.ped)) return;
    if (there(g_on)) him.at = up(where(g_on), g_roof), him.yaw = ENTITY::GET_ENTITY_HEADING(g_on);
    else if (him.gait) {
        him.at = up(where(him.ped), -him.root), him.yaw = ENTITY::GET_ENTITY_HEADING(him.ped);
        PED::SET_PED_MOVE_RATE_OVERRIDE(him.ped, g_now < g_rage ? 1.9f : 1.35f);
    }
    const Vector3 way = ahead(me.yaw);
    g_aim = vec(him.at.x + way.x * 30, him.at.y + way.y * 30, him.at.z);
    if (g_now < next) return;
    next = g_now + .5;
    ENTITY::SET_ENTITY_INVINCIBLE(him.ped, TRUE);
    if (armed()) feed();
    if (there(g_own)) place(g_own, up(him.at, 1));  // whoever is not seen goes with him, and is there when they are needed
    for (const Catch& c : g_full)
        for (const Ped p : {c.top, c.legs})
            if (there(p)) place(p, up(him.at, 1)), keep(p, 60, false);
}

void panel() {
    if (!g_be || g_black > .5f) return;
    constexpr float x = .752f, y = .150f, w = .234f, h = .0285f;
    const bool all = (g_now < g_beFrom + 45 && !me.car.valid()) || g_menuOpen;
    constexpr int n = static_cast<int>(std::size(kDeeds));
    const int rows = all ? n + 2 : 0;
    char text[80];
    snprintf(text, sizeof(text), tr("IN THE SACK: %d", "A ZSÁKBAN: %d"), static_cast<int>(g_full.size()));
    drawRect(x, y, w, .040f + h * rows + (all ? .008f : 0), 0x0A0807B0);
    drawTextFont(text, x + w - .010f, y + .008f, .024f, 0xEADFC4FF, 2, 2);
    for (int i = 0; i < rows; i++) {
        const float ly = y + .042f + h * i;
        const char* const key = i > n ? tr("Menu", "Menü") : i == n ? g_byPad ? kGetIn.button : kGetIn.key : g_byPad ? kDeeds[i].button : kDeeds[i].key;
        drawTextFont(key, x + .010f, ly, .0195f, 0xC8A060FF, 0, 3);
        const int deed = i < n && g_gun >= 0 ? kDeeds[i].deed & kShoots : 0;
        drawTextFont(i > n ? tr("Be yourself again", "Megint önmagad leszel") : i == n ? tr("Get into a car, as always", "Beszállsz egy kocsiba, mint máskor") : deed == kDoHit ? tr("Shoot", "Lősz") : deed ? tr("Load", "Újratöltesz") : tr(kDeeds[i].en, kDeeds[i].hu), x + .055f, ly, .0195f, 0xE0D6C0FF, 0, 3);
    }
}

// ---- Into him, and back ----

bool switchTo(Ped ped) {
    const double begun = g_now;
    const int said = _UNNAMED::VI_CHANGE_PLAYER_PED(PLAYER::GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE);
    while (!(PLAYER::PLAYER_PED_ID() == ped) && g_now < begun + 3) frame();
    seePlayer();
    const bool is = me.ped == ped;
    say("the player becomes %s: %s after %.2f s, the game said %d", ped == g_own ? "themselves" : "him", is ? "done" : "NOT done", g_now - begun, said);
    return is;
}

void park(bool on) {  // their own character. It cannot be hurt either way: soft() ends that
    if (!there(g_own)) return;
    ENTITY::SET_ENTITY_VISIBLE(g_own, !on);
    ENTITY::SET_ENTITY_COLLISION(g_own, !on, !on, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(g_own, on);
    ENTITY::SET_ENTITY_INVINCIBLE(g_own, TRUE);
}

void light() {  // the dark goes
    for (const double end = g_now + .15; g_now < end;) frame();
    g_black = 0;
}

bool asHim() {
    g_black = 1;
    frame(), frame();
    seePlayer();
    Vector3 ground;
    if (!floorAt(me.at.x, me.at.y, me.at.z, &ground, .5f, 3)) ground = up(me.at, -1);
    const float yaw = ENTITY::GET_ENTITY_HEADING(g_own);
    put(ground), ENTITY::SET_ENTITY_HEADING(him.ped, him.yaw = yaw);
    const bool is = switchTo(him.ped);
    is ? park(true), loose() : hide();
    return light(), is;
}

// Whoever is still in one piece in the sack stands round them, and runs.
void letGo() {
    for (size_t i = 0; i < g_full.size(); i++) {
        const auto [whom, legs] = g_full[i];
        if (legs.valid()) {
            erase(whom), erase(legs);
            continue;
        }
        if (!there(whom)) continue;
        const Vector3 way = ahead(him.yaw + (i + .5f) * 2 * kPi / g_full.size());
        Vector3 ground = vec(him.at.x + way.x * 2.4f, him.at.y + way.y * 2.4f, him.at.z);
        floorAt(ground.x, ground.y, ground.z, &ground, 1.5f, 6);
        ENTITY::SET_ENTITY_COORDS(whom, ground, FALSE, FALSE, FALSE, FALSE, -1.f);
        release(whom);
        TASK::TASK_FLEE_PED(whom, there(g_own) ? g_own : me.ped, 100, static_cast<Any>(-1));
    }
    if (!g_full.empty()) say("%d out of the sack", static_cast<int>(g_full.size()));
    g_full.clear(), swell(), dropTwin();
}

bool asSelf() {
    g_black = 1;
    frame(), frame();
    if (!there(g_own)) return g_black = 0, say("their own character is gone"), tell(tr("Your own character is gone: load your last save.", "Eltűnt a saját karaktered: töltsd be az utolsó mentésed.")), false;
    seePlayer();
    if (std::exchange(g_gun, -1) >= 0 && there(him.ped)) draw(false);
    const Entity car = me.ped == him.ped ? me.car : Entity{};  // they may have got into one just now
    Vector3 at = him.at;
    if (there(car)) {  // beside it, on the driver's side
        const Vector3 c = where(car), left = ahead(him.yaw + kPi / 2);
        at = vec(c.x + left.x * 2.2f, c.y + left.y * 2.2f, c.z);
    }
    if (there(him.ped)) car.valid() ? dismount() : halt();
    VhRayHit hit{};
    Vector3 ground = rayDown(at.x, at.y, at.z + 1, at.z - 60, &hit, there(car) ? car : him.ped) ? hit.pos : at;
    float level;
    if (waterAt(ground.x, ground.y, &level) && level > ground.z + 1.2f) ground.z = level - 1;
    ENTITY::SET_ENTITY_COORDS(g_own, ground, FALSE, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(g_own, him.yaw);
    park(false);
    const bool is = switchTo(g_own);
    is ? letGo(), hide() : (park(true), loose());
    return light(), is;
}

const char* notNow() {
    if (busy() || mission()) return tr("El Silbón: not now", "El Silbón: most nem lehet");
    if (me.car.valid()) return tr("Get out of the car first", "Előbb szállj ki a kocsiból");
    if (me.adrift) return tr("Not on the water or in the air", "Vízen és levegőben nem megy");
    if (autosaveRunning() == 1) return tr("The game is saving: try again in a moment", "Épp ment a játék: próbáld újra mindjárt");
    return nullptr;
}

// The game has given them another body: after a death it is a new one of his. FALSE: they are somebody else
bool adopt() {
    if (!there(me.ped) || modelOf(me.ped) != kBodies[0].model) return false;
    say("the game has given him a new body");
    if (there(him.ped)) erase(him.ped);
    him.ped = me.ped, him.shaped = him.bowed = false, g_gun = -1;
    return brace(), swell(), loose(), true;
}

void be() {
    static double warned = -99;
    if (const char* why = notNow()) return say("they want to be him, and cannot: %s (%x)", why, busy()), showNotification(why);
    if (holdGameSaves(2000) == 0xFFFFFFFF && g_now > warned + 60) {
        warned = g_now;
        return say("the game's saves cannot be held here"), tell(tr("Careful: here the game may save while you are him, and that save may be broken. Save first, then choose it again.", "Vigyázz: itt a játék menthet, amíg ő vagy, és az a mentés elromolhat. Ments előtte, aztán válaszd újra."));
    }
    if (g_mode != Mode::Away) watch(), vanish(), leave();  // there is only one of him
    g_want = kAnyone;
    const char* const why = make() && him.own ? notNow() : tr("His figure is not in the game: see ElSilbon\\log.txt", "Nincs bent a figurája a játékban: ElSilbon\\log.txt");
    const int stars = PLAYER::GET_PLAYER_WANTED_LEVEL(me.ped);
    g_own = me.ped, g_full.clear(), g_on = {}, g_rage = 0, g_deeds = 0, g_waits = 0, g_gun = -1, g_beFrom = g_now;
    g_be = !why;
    if (why || !asHim()) {
        say("they do not become him");
        g_be = false, g_own = {};
        return remove(), void(holdGameSaves(0)), showNotification(why ? why : tr("El Silbón: that does not work here", "El Silbón: ez itt nem megy"));
    }
    for (const double end = g_now + .4; g_now < end;) frame();
    g_usual = g_state(nullptr) & (VH_STATE_SWITCHING | VH_STATE_CUTSCENE | VH_STATE_SHOP_MENU);  // should the change itself look like one of these
    const bool always = mission();                                                              // or like a mission
    say("the player is him, state %x%s", g_state(nullptr), always ? ", and the game speaks of a mission" : "");
    tell(tr("You are El Silbón. What you can do is on the right. Back: the first line of the same menu.", "Te vagy El Silbón! Jobb oldalt látod, mit tudsz. Vissza: ugyanaz a menü, az első sor."));

    bool taken = false;
    for (double again = 0;;) {
        frame(), seePlayer();
        if (!(me.ped == him.ped) && !adopt()) {
            taken = true;
            break;
        }
        const int press = g_press.exchange(0);
        if (press == 1) g_want = kAnyone, showNotification(tr("You are him right now", "Most te vagy ő"));
        if (press > 1 || (!always && mission() && g_now > again)) {
            if (asSelf()) break;
            again = g_now + 5;
            showNotification(tr("That does not work right now", "Ez most nem megy"));
        }
        const int deeds = g_deeds.exchange(0) & (g_gun < 0 ? -1 : ~kShoots);
        if (const bool sits = me.car.valid(); sits != him.seat.valid()) him.seat = me.car, grow(him.body * (sits ? .74f : 1)), say(sits ? "he sits in a car" : "he is out of the car");  // he folds himself up in there
        if (!deeds || busy() || me.car.valid()) continue;
        if (deeds & kDoGun) {
            nextGun();
            continue;
        }
        act(deeds);
        if (there(him.ped) && me.ped == him.ped) loose();
    }
    if (taken) {
        say("the game has made the player someone else");
        if (!(me.ped == g_own)) dropHeldSaves(g_waits);
        letGo(), park(false);
        if (there(g_own)) ENTITY::SET_ENTITY_INVINCIBLE(g_own, FALSE);
    } else {
        g_soft = true, g_softFrom = me.at.z, g_softUntil = g_now + 40;  // they may stand on a roof
        if (!stars) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me.ped);           // it was not them
    }
    g_be = false, g_own = {}, g_usual = 0, g_rage = 0;
    remove();
    if (g_waits) say("the game's save waited: %x", g_waits);
    holdGameSaves(0);  // it is made now
    if (g_holdMenuSave) g_holdMenuSave(0, nullptr);
    fade(kWhistleL, 0, 1), fade(kWhistleR, 0, 1);
    g_tonight = g_now + 120;
    say("they are themselves again");
}

// The plugins reload, and there is no time for another frame
void dropIt() {
    if (g_gun >= 0 && there(him.ped)) draw(false);
    if (there(g_own) && !(PLAYER::PLAYER_PED_ID() == g_own)) _UNNAMED::VI_CHANGE_PLAYER_PED(PLAYER::GET_PLAYER_INDEX(), g_own, FALSE, TRUE, FALSE);
    if (there(g_on) && there(him.ped)) comeOff();
    letGo(), park(false);
    if (g_clothes) outfitRelease(std::exchange(g_clothes, 0));
    if (there(g_own)) ENTITY::SET_ENTITY_INVINCIBLE(g_own, FALSE);
    g_be = false;
    holdGameSaves(0);
}

}  // namespace
