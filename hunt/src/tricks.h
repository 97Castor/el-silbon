// His strength: whatever he lifts, throws, tears off and holds; and what people, police and car alarms make of him.
#pragma once
#include "cops.h"
#include "night.h"

namespace {

void sack(const char* how);  // sack.h

constexpr uint64_t kAlligator = 0xD824844D21A18524ull;  // crr_alligator_american_m_00
constexpr uint64_t kDoorProp = 0x3070676418D8BD7Cull;   // prop_am_scrap_car_door_01a
constexpr uint64_t kJunk[] = {0x8DB3B5E206EACA67ull, 0xB30F87FE30CA5AC0ull, 0xD9B8ECE077B55D68ull};  // emperor, willard, grouse
constexpr uint64_t kHatProp = 0x2EE83E889AA9191Bull;        // prop_am_summer_hat_01a
constexpr uint64_t kSackProp = 0xABBD28CD6BCE144Full;   // prop_am_mailsack_01b
constexpr uint64_t kBoneProps[] = {0xF91871DE2DB541D8ull, 0x4125B1628CEB17E8ull, 0xCC9BEE44B7CB88A4ull, 0x70E6F526C381EE46ull};  // forearm, thigh, skull, foot

// ---- What has to go again ----

struct Thing {
    Entity what;
    double until;
    bool ours;  // he brought it into the world; else it is the game's, and he only borrowed it
};
std::vector<Thing> g_things;

void erase(Entity e) {
    alignas(16) Entity gone = e;
    if (there(e)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&gone));
}
Entity keep(Entity e, double seconds, bool ours) {
    for (Thing& t : g_things)
        if (t.what == e) return t.until = std::max(t.until, g_now + seconds), e;
    if (!ours) ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    g_things.push_back({e, g_now + seconds, ours});
    return e;
}
void tidy(bool all) {
    static double next;
    if (!all && g_now < next) return;
    next = g_now + .5;
    for (size_t i = 0; i < g_things.size();) {
        const Thing t = g_things[i];
        const bool is = there(t.what), used = is && me.car == t.what;
        if (is && !all && (g_now < t.until || used || (t.ours && g_now < t.until + 90 && flat(where(t.what), me.at) < 120 && onScreen(where(t.what))))) {
            i++;
            continue;
        }
        alignas(16) Entity back = t.what;
        if (is && t.ours && !used) erase(t.what);
        else if (is) {
            ENTITY::FREEZE_ENTITY_POSITION(t.what, FALSE);  // a trick may have broken off in the middle
            ENTITY::SET_ENTITY_COLLISION(t.what, TRUE, TRUE, FALSE);
            ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&back));
        }
        g_things.erase(g_things.begin() + i);
    }
}

// ---- What flies ----

struct Flight {
    Entity what;
    Vector3 from, to, spin;  // SPIN: radians a second
    float time;
    double begun;
    bool carried;            // the script moves it all the way; else the game does, and only its speed is held to the arc
    enum After { kLies, kBites, kFalls } after;  // what it does on the ground: nothing, an alligator, a man
};
std::vector<Flight> g_air;

Vector3 along(const Flight& f, float t) {
    const float k = t / f.time;
    return vec(mix(f.from.x, f.to.x, k), mix(f.from.y, f.to.y, k), mix(f.from.z, f.to.z, k) + 4.9f * t * (f.time - t));
}

// How long a thing takes from A to B at SPEED: flat when it can, and in a high arc on to a roof
float airTime(Vector3 a, Vector3 b, float speed) {
    const float rise = b.z - a.z, t = std::clamp(flat(a, b) / speed, .45f, 3.4f);
    return rise > 0 ? std::max(t, std::sqrt(2 * (rise + 3) / 9.8f) + .78f) : t;
}

void launch(Entity e, Vector3 to, float time, Vector3 spin, bool carried, Flight::After after = Flight::kLies) {
    ENTITY::FREEZE_ENTITY_POSITION(e, carried);
    ENTITY::SET_ENTITY_COLLISION(e, !carried, !carried, FALSE);
    if (!carried) ENTITY::SET_ENTITY_DYNAMIC(e, TRUE);
    const Flight f{e, where(e), to, spin, time, g_now, carried, after};
    if (!carried) push(e, vec((f.to.x - f.from.x) / time, (f.to.y - f.from.y) / time, (f.to.z - f.from.z) / time + 4.9f * time)), ENTITY::SET_ENTITY_ANGULAR_VELOCITY(e, spin);
    g_air.push_back(f);
}

void fly() {
    for (size_t i = 0; i < g_air.size();) {
        const Flight f = g_air[i];
        const float t = static_cast<float>(g_now - f.begun);
        bool over = !there(f.what);
        if (!over && f.carried) {
            const float k = std::min(t, f.time);
            over = t >= f.time;
            place(f.what, along(f, k));
            ENTITY::SET_ENTITY_ROTATION(f.what, vec(over ? 0 : f.spin.x * k, over ? 0 : f.spin.y * k, f.spin.z * k), 2, TRUE);
            if (over && f.after != Flight::kLies) {
                ENTITY::FREEZE_ENTITY_POSITION(f.what, FALSE);
                ENTITY::SET_ENTITY_COLLISION(f.what, TRUE, TRUE, FALSE);
                if (f.after == Flight::kBites) TASK::TASK_COMBAT_PED(f.what, me.ped, 0, 16, 0, 0), say("the alligator is down, %.0f m from them, and hungry", flat(f.to, me.at));
                else ENTITY::SET_ENTITY_HEALTH(f.what, 0, him.ped, FALSE, FALSE);
                playAt("thud", f.to, 60);
            }
        } else if (!over) {
            const Vector3 is = where(f.what), at = along(f, t);
            over = t > f.time * .92f || dist(is, at) > 3;  // the last of it is the game's own, and so is what it met on its way
            if (!over) push(f.what, vec((f.to.x - f.from.x) / f.time + (at.x - is.x) * 4, (f.to.y - f.from.y) / f.time + (at.y - is.y) * 4, (f.to.z - f.from.z) / f.time + 4.9f * (f.time - 2 * t) + (at.z - is.z) * 4));
        }
        if (over) g_air.erase(g_air.begin() + i);
        else i++;
    }
}

// Where they will be when it comes down, give or take SCATTER
Vector3 target(Vector3 from, float speed, float scatter, float* time) {
    Vector3 to = me.car.valid() ? where(me.car) : up(me.at, -.3f);
    *time = airTime(from, to, speed);
    to = vec(to.x + me.way.x * *time * .85f + rnd(-scatter, scatter), to.y + me.way.y * *time * .85f + rnd(-scatter, scatter), to.z);
    *time = airTime(from, to, speed);
    return to;
}

// ---- He lifts ----

// How far CAR may go from A to B before it meets something
float room(Vector3 a, Vector3 b, Entity car) {
    VhRayHit hit{};
    return g_ray(&a, &b, VH_RAY_ALL, car, VH_RAY_THROUGH_GLASS, &hit) == 1 && !(hit.entity == him.ped) && !(hit.entity == me.ped) ? dist(hit.pos, a) : dist(a, b);
}

// Cars near AT that nobody drives and that stand on their wheels. LAW: only those of the police
std::vector<Entity> spareCars(Vector3 at, float radius, size_t most, bool law = false) {
    Entity cars[40];
    std::vector<Entity> spare;
    const int n = std::min(40, g_near(VH_WORLD_VEHICLES, &at, radius, cars, 40));
    for (int i = 0; i < n && spare.size() < most; i++) {
        const Entity c = cars[i];
        if (!there(c) || c == me.car || flat(where(c), me.at) < 4 || !VEHICLE::IS_VEHICLE_SEAT_FREE(c, -1) || ENTITY::GET_ENTITY_UPRIGHT_VALUE(c) < .7f) continue;
        const uint64_t model = modelOf(c);
        if (!VEHICLE::IS_THIS_MODEL_A_CAR(model) || (law && !_UNNAMED::VI_IS_LAW_VEHICLE(c)) || (!g_set.on[kBus] && VEHICLE::VI_IS_BIG_VEHICLE(c))) continue;
        if (std::any_of(g_air.begin(), g_air.end(), [&](const Flight& f) { return f.what == c; })) continue;
        spare.push_back(c);
    }
    return spare;
}
Entity spareCar(Vector3 at, float radius, bool law = false) {
    const auto spare = spareCars(at, radius, 1, law);
    return spare.empty() ? Entity{} : spare[0];
}

// A vehicle of his own, hidden high over SPOT: a model takes its time to load, and they may look round meanwhile
Entity fetch(uint64_t model, Vector3 spot, int seconds, bool ours) {
    Vehicle v;
    if (!spawnVehicle(model, up(spot, 150), 0, &v)) return say("the game would not make a vehicle"), Entity{};
    ENTITY::SET_ENTITY_VISIBLE(v, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
    return keep(v, seconds, ours);
}
void bring(Entity v, Vector3 ground, float yaw) {
    place(v, up(ground, .7f));
    ENTITY::SET_ENTITY_HEADING(v, yaw);
    ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
    ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
}

// A wreck, where they do not see it come
Entity junk(Vector3 at, float yaw) {
    Vector3 ground;
    if (!floorAt(at.x, at.y, at.z, &ground, 2, 3) || inView(ground) || !clear(up(him.at, 1.5f), up(ground, 1.5f), 1)) return {};
    const Entity v = fetch(kJunk[static_cast<int>(rnd(0, 2.99f))], ground, 60, true);
    if (!there(v)) return {};
    seePlayer();
    if (inView(ground)) return erase(v), Entity{};
    bring(v, ground, yaw);
    return v;
}

struct Raised {
    float top = 0, rose = -1;  // metres: how high he can get it, and how high it came; -1 when it or he is gone
    Vector3 way;               // where he faces
};

// He takes hold of CAR, steps under it and lifts it over his head. MINE: the player is in it, and goes on a little the way they
// went. AT: he turns there; without it, to where the way is free the longest.
Raised raise(Entity car, bool mine, float slow, const Vector3* at_ = nullptr) {
    const Vector3 first = where(car), from = him.at;
    Raised r;
    r.top = std::clamp(room(first, up(first, 1.8f + 2.7f * him.size), car) - 1, 0.f, std::min(8.f, 2.7f * him.size));  // his palms are 2.9 m up; a roof may be lower
    r.way = ahead(heading(from, first));
    Vector3 at = first, slide = mine ? me.way : Vector3{};
    bool aimed = false;
    halt();
    ENTITY::FREEZE_ENTITY_POSITION(car, FALSE);
    ENTITY::SET_ENTITY_DYNAMIC(car, TRUE);
    for (const double begun = g_now; g_now < begun + 1.95 * slow;) {
        if (!step() || !there(car)) return g_pose = nullptr, r;
        const float t = static_cast<float>(g_now - begun) / slow, high = ease((t - .35f) / 1), under = r.top > 2 ? ease((t - .75f) / .65f) : 0;  // he steps under it once it is over his head
        const float slower = std::max(0.f, 1 - 7 * g_dt);  // the way it had goes on for a few metres
        slide = vec(slide.x * slower, slide.y * slower, 0);
        at = vec(at.x + slide.x * g_dt, at.y + slide.y * g_dt, first.z + r.top * high + (slow > 1 ? .05f * high * std::sin(static_cast<float>(g_now) * 27) : 0));
        if (at_) r.way = ahead(heading(from, *at_));
        else if (t > 1.2f && !aimed) {  // the longest free way, rather where he looks
            aimed = true;
            const float yaw = heading(from, first);
            float most = -1;
            for (int i = 0; i < 12; i++) {
                const Vector3 to = ahead(yaw + i * kPi / 6);
                const float free = room(at, vec(at.x + to.x * 55, at.y + to.y * 55, at.z + 2), car) + 9 * std::cos(i * kPi / 6);
                if (free > most) most = free, r.way = to;
            }
        }
        Vector3 feet = vec(mix(from.x, first.x, under) + at.x - first.x, mix(from.y, first.y, under) + at.y - first.y, him.at.z);
        floorAt(feet.x, feet.y, feet.z, &feet, 1, 1.5f);
        stand(feet);
        turnTo(heading({}, r.way), 6);
        const Vector3 is = where(car);
        const float most = 9 * std::max(1.f, him.size * .7f);
        const auto pull = [&](float d) { return std::clamp(d * 9, -most, most); };
        push(car, vec(slide.x + pull(at.x - is.x), slide.y + pull(at.y - is.y), pull(at.z - is.z)));
        r.rose = is.z - first.z;
        g_pose = t < .8f ? &kReach : &kLift;
        if (mine) feel(.6f);
    }
    return r;
}

// A motorbike goes round and round over his head, and then he lets go.
void twirl(Entity bike) {
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me.ped, 1);  // never
    halt();
    const Vector3 mid = him.at, first = where(bike);
    float a = heading(mid, first), w = 1;
    const float reach = std::clamp(flat(mid, first), 1.2f, 2.f);
    Vector3 off{};
    for (const double begun = g_now; g_now < begun + 2.7;) {
        if (!step() || !there(bike)) break;
        const float t = static_cast<float>(g_now - begun);
        w = mix(1, 10.5f, ease((t - .5f) / 1.8f)), a += w * g_dt;
        const Vector3 out = ahead(a), along_ = ahead(a + kPi / 2), is = where(bike);
        const Vector3 to = vec(mid.x + out.x * mix(reach, 1.7f, ease(t)), mid.y + out.y * mix(reach, 1.7f, ease(t)), mid.z + .6f + 2.2f * ease(t / .8f));
        const auto pull = [](float d) { return std::clamp(d * 12, -14.f, 14.f); };
        push(bike, vec(along_.x * w * 1.7f + pull(to.x - is.x), along_.y * w * 1.7f + pull(to.y - is.y), pull(to.z - is.z)));
        off = along_;
        him.yaw = a, ENTITY::SET_ENTITY_HEADING(him.ped, a);
        g_pose = &kLift, g_quick = 14;
        feel(.6f);
    }
    if (there(bike)) push(bike, vec(off.x * 23 * g_set.strength, off.y * 23 * g_set.strength, 8)), say("the bike flies");
    g_pose = &kReach;
    for (const double end = g_now + 2.5; g_now < end && step();)
        if (g_now > end - 1.8) g_pose = nullptr;
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me.ped, 0);
}

// The car with them in it goes up over his head, and away.
void toss() {
    Act act("toss");
    const Entity car = me.car;
    say("he takes the car, at %.0f km/h", me.speed * 3.6f);
    g_tosses++, g_burst = 0;
    quiet(.2f);
    g_rest = g_now + 7;
    if (me.bike && g_set.on[kTwirl]) return play(kVoice, "lift", 1), twirl(car), void(g_rest = g_now + 3);
    const bool heavy = me.big && him.size == 1;
    play(kVoice, heavy ? "groan" : "lift", 1);
    const Raised r = raise(car, true, heavy ? 1.8f : 1);
    if (r.rose < 0) return;
    if (r.rose < r.top * .4f) {
        say("the car does not come up: %.1f of %.1f m", r.rose, r.top);
        return g_pose = nullptr, me.car.valid() ? sack("pulled out of the car") : void();
    }
    g_pose = &kReach;
    const float k = g_set.strength * (heavy ? .6f : 1);
    push(car, vec(r.way.x * 26 * k, r.way.y * 26 * k, 10 * std::sqrt(k)));
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(car, vec(-r.way.y * 2, r.way.x * 2, 0));  // it rolls over its front
    say("the car flies, from %.1f m up", r.rose);
    him.was = him.at, g_rest = g_now + 4;
    for (const double end = g_now + .7; g_now < end && step();) {}
}

// ---- He throws ----

// He pulls a live alligator out of his sack.
bool alligator() {
    Act act("alligator");
    halt();
    g_pose = &kWind;
    for (const double end = g_now + .7; g_now < end;)
        if (!step()) return false;
    Ped beast;
    if (!spawnPed(kAlligator, up(him.at, 1.4f), him.yaw, &beast)) return say("there is no alligator in his sack"), false;
    keep(beast, 40, true);
    ENTITY::FREEZE_ENTITY_POSITION(beast, TRUE);
    ENTITY::SET_ENTITY_COLLISION(beast, FALSE, FALSE, FALSE);
    playAt("gator", him.at, 80);
    for (const double begun = g_now; g_now < begun + 1.3;) {
        if (!step() || !there(beast)) return false;
        const float t = static_cast<float>(g_now - begun);
        turnTo(heading(him.at, me.at), 6);
        const Vector3 to = ahead(him.yaw);
        place(beast, vec(him.at.x + to.x * .35f, him.at.y + to.y * .35f, him.at.z + mix(1.3f, 3.05f, ease(t / .7f))));
        ENTITY::SET_ENTITY_ROTATION(beast, vec(0, .22f * std::sin(t * 13), him.yaw + kPi / 2), 2, TRUE);
        g_pose = &kLift;
    }
    float time;
    Vector3 to = target(where(beast), 20, 2, &time);
    floorAt(to.x, to.y, to.z, &to, 2, 6);
    launch(beast, up(to, .3f), time, vec(0, 0, 7), true, Flight::kBites);
    say("an alligator flies, %.0f m", flat(him.at, to));
    g_pose = &kReach, g_quick = 16;
    for (const double end = g_now + .6; g_now < end && step();) {}
    return true;
}

// From afar he fetches a car that stands about and throws it: at them, or at WHOM.
bool hurl(Entity whom = {}) {
    g_hurlAt = g_now + 4;
    if (!whom.valid() && g_set.on[kGator] && rnd(0, 1) < .22f) return g_hurlAt = g_now + rnd(22, 36), alligator();
    Entity car = whom.valid() ? spareCar(him.at, 24, true) : spareCar(him.at, 17);
    for (int i = 0; i < 6 && !car.valid() && !whom.valid() && me.at.z - him.at.z > 4; i++) {  // they feel safe up there: he brings his own
        const Vector3 to = ahead(him.yaw + kPi + i * 1.05f);
        car = junk(vec(him.at.x + to.x * 9, him.at.y + to.y * 9, him.at.z), rnd(0, 6));
    }
    if (!car.valid()) return false;
    Act act("hurl");
    keep(car, 50, false);
    g_hurlAt = g_now + rnd(22, 36);
    const Vector3 c = where(car);
    const float d = std::max(.1f, flat(him.at, c));
    say("he fetches a car %.0f m from him, they are %.0f m away", d, him.dist);
    if (!walkTo(vec(c.x + (him.at.x - c.x) / d * 2.3f, c.y + (him.at.y - c.y) / d * 2.3f, him.at.z), 6, .6f, 5)) return false;
    const bool heavy = VEHICLE::VI_IS_BIG_VEHICLE(car) != FALSE;
    playAt(heavy ? "groan" : "lift", him.at, 110);
    const Vector3 at = whom.valid() ? where(whom) : me.at;
    const Raised r = raise(car, false, heavy ? 1.7f : 1, &at);
    if (r.rose < std::max(.3f, r.top * .4f)) return say("that car does not come up: %.1f m", r.rose), false;
    const Vector3 from = where(car);
    float time;
    const float speed = 24 * std::sqrt(g_set.strength);
    Vector3 to = target(from, speed, him.dist > 40 ? 2.2f : 1.3f, &time);
    if (whom.valid()) to = there(whom) ? where(whom) : at, time = airTime(from, to, speed);
    launch(car, to, time, vec(-r.way.y * 2.6f, r.way.x * 2.6f, .8f), false);
    say("the car flies %.0f m in %.1f s, %.0f m up", flat(from, to), time, to.z - from.z);
    playAt("swish", him.at, 90);
    g_pose = &kReach, g_quick = 16;
    for (const double end = g_now + .8; g_now < end && step();) {}
    him.was = him.at, g_rest = g_now + .5;
    return true;
}

// He tears the door off a car that stands about, and it comes flying like a plate.
bool door() {
    Entity car = spareCar(him.at, 11);
    if (!car.valid()) return false;
    Act act("door");
    keep(car, 40, false);
    g_hurlAt = g_now + rnd(18, 30);
    const Vector3 c = where(car), left = ahead(ENTITY::GET_ENTITY_HEADING(car) + kPi / 2);
    if (!walkTo(vec(c.x + left.x * 1.75f, c.y + left.y * 1.75f, him.at.z), 6, .5f, 4)) return false;
    g_pose = &kReach;
    for (const double end = g_now + .35; g_now < end; turnTo(heading(him.at, c), 9))
        if (!step()) return false;
    VEHICLE::SET_VEHICLE_DOOR_BROKEN(car, 0, TRUE);
    playAt("rip", him.at, 90);
    const auto hand = [&] { const Vector3 f = ahead(him.yaw), r = ahead(him.yaw - kPi / 2); return vec(him.at.x + r.x * .6f - f.x * .1f, him.at.y + r.y * .6f - f.y * .1f, him.at.z + 2.05f); };
    Object plate;
    if (!spawnObject(kDoorProp, hand(), &plate)) return say("the game would not make a door"), false;
    keep(plate, 30, true);
    ENTITY::FREEZE_ENTITY_POSITION(plate, TRUE);
    ENTITY::SET_ENTITY_COLLISION(plate, FALSE, FALSE, FALSE);
    g_pose = &kWind, g_quick = 14;
    for (const double end = g_now + .55; g_now < end;) {
        if (!step()) return false;
        turnTo(heading(him.at, me.at), 9);
        place(plate, hand()), ENTITY::SET_ENTITY_ROTATION(plate, vec(0, 1.35f, him.yaw), 2, TRUE);
    }
    float time;
    const Vector3 to = target(where(plate), 24, .5f, &time);
    launch(plate, up(to, .5f), std::min(time, 1.5f), vec(0, 0, 13), false);
    playAt("swish", him.at, 70);
    say("a car door flies, %.0f m", flat(him.at, to));
    g_pose = &kThrow, g_quick = 20;
    for (const double end = g_now + .6; g_now < end && step();) {}
    return true;
}

// A policeman goes over his head, and away.
void fling(Entity cop) {
    Act act("fling");
    if (!walkTo(where(cop), 9.5f, 1.4f, 3.5) || !there(cop) || flat(where(cop), him.at) > 3.5f) return;
    keep(cop, 15, false);
    playAt("lift", him.at, 70, .7f);
    AUDIO::PLAY_PAIN(cop, 7, 0, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(cop, TRUE);
    ENTITY::SET_ENTITY_COLLISION(cop, FALSE, FALSE, FALSE);
    const Vector3 from = where(cop);
    for (const double begun = g_now; g_now < begun + .6;) {
        if (!step() || !there(cop)) return;
        const float t = ease(static_cast<float>(g_now - begun) / .5f);
        place(cop, vec(mix(from.x, him.at.x, t), mix(from.y, him.at.y, t), mix(from.z, him.at.z + 3, t)));
        ENTITY::SET_ENTITY_ROTATION(cop, vec(-t * kPi / 2, 0, him.yaw), 2, TRUE);
        g_pose = &kLift, g_quick = 16;
    }
    Vector3 to{};
    float most = 0;
    for (int i = 0; i < 8; i++) {
        const Vector3 way = ahead(him.yaw + i * kPi / 4), over = up(him.at, 3), end = vec(over.x + way.x * 24, over.y + way.y * 24, over.z + 3);
        const float free = std::min(24.f, room(over, end, cop)) * rnd(.8f, 1);
        if (free > most && floorAt(him.at.x + way.x * free * .85f, him.at.y + way.y * free * .85f, him.at.z, &to, 3, 8)) most = free;
    }
    if (most < 3) to = him.at;
    launch(cop, up(to, .5f), 1.25f, vec(9, 0, 2), true, Flight::kFalls);
    playAt("swish", him.at, 70);
    say("a policeman flies, %.0f m", flat(him.at, to));
    g_pose = &kReach;
    for (const double end = g_now + .45; g_now < end && step();) {}
}

// ---- He holds ----

bool backwards() {  // are they trying to reverse?
    VhPad pad{};
    return g_down('S') || g_down(VK_DOWN) || (getPadState(&pad) && pad.leftTrigger > 90);
}

// He has their car by its bumper: the wheels spin, and it goes nowhere.
void bumper() {
    const Entity car = me.car;
    const Vector3 first = where(car), back = ahead(ENTITY::GET_ENTITY_HEADING(car) + kPi);
    Vector3 feet = vec(first.x + back.x * 2.95f, first.y + back.y * 2.95f, him.at.z);
    if (!floorAt(feet.x, feet.y, first.z - .6f, &feet)) return toss();
    Act act("bumper");
    if (!walkTo(feet, 6.5f, .5f, 2.5) || me.car != car || me.speed > 7) return;
    static bool hinted;
    if (!hinted) hinted = true, tell(tr("He has you by the bumper. Reverse into him, shoot him, or run!", "Fogja a lökhárítódat! Tolass bele, lődd meg, vagy fuss!"));
    say("he has them by the bumper");
    play(kVoice, "groan", .8f);
    quiet(.4f, false);
    vehicleHandlingSet(car, VH_HANDLING_GRIP, .12f);
    const Vector3 held = where(car);
    float reverse = 0;
    bool freed = false;
    for (const double begun = g_now; g_now < begun + 6.5;) {
        if (!step() || !there(car)) break;
        if (me.car != car) { freed = true; break; }
        watch();
        const float t = static_cast<float>(g_now - begun), pull = .10f * std::sin(t * 9) + .06f * std::sin(t * 23);
        const Vector3 is = where(car);
        push(car, vec((held.x + back.x * pull - is.x) * 7, (held.y + back.y * pull - is.y) * 7, 0));
        const float near_ = std::min(1.f, 12 * g_dt);
        stand(vec(mix(him.at.x, feet.x + back.x * pull, near_), mix(him.at.y, feet.y + back.y * pull, near_), mix(him.at.z, feet.z, near_)));
        turnTo(heading(him.at, is), 6);
        g_pose = &kGrab;
        feel(.55f);
        reverse = backwards() ? reverse + g_dt : 0;
        if (reverse > .35f || (him.seen && PED::IS_PED_SHOOTING(me.ped))) {
            say(reverse > .35f ? "they ran him over" : "they shot him off");
            push(car, vec(back.x * (reverse > .35f ? 5 : -7), back.y * (reverse > .35f ? 5 : -7), 0));
            playAt("thud", him.at, 60);
            freed = true, g_hurtFrom = g_now, g_hurt = g_now + 5;
            break;
        }
    }
    if (there(car)) vehicleHandlingReset(car);
    if (!freed && me.car == car && there(him.ped) && !busy()) toss();
}

// A helicopter that takes off: he leaps, hangs on to it, and it comes down again.
void pullDown() {
    Act act("helicopter");
    const Entity heli = me.car;
    const Vector3 from = him.at;
    halt(), quiet(.3f);
    play(kVoice, "lift", 1);
    const auto under = [&] { return up(where(heli), -1.2f - 2.9f); };
    for (const double begun = g_now; g_now < begun + .75;) {  // up to its skids
        if (!step() || me.car != heli) return settle();
        const float t = static_cast<float>(g_now - begun) / .75f;
        const Vector3 to = under();
        stand(vec(mix(from.x, to.x, ease(t)), mix(from.y, to.y, ease(t)), mix(from.z, to.z, 1 - (1 - t) * (1 - t))));
        turnTo(heading(from, to), 8);
        g_pose = &kLift, g_quick = 14;
    }
    say("he hangs on the helicopter, %.0f m up", me.high);
    for (const double begun = g_now; g_now < begun + 9;) {
        if (!step() || me.car != heli) break;
        const float t = static_cast<float>(g_now - begun), high = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(heli, FALSE);
        push(heli, vec(me.way.x * .8f + 1.6f * std::sin(t * 5), me.way.y * .8f + 1.6f * std::cos(t * 4), -mix(1.5f, 6, ease(t / 2)) * std::clamp(high / 4, .35f, 1.f)));
        Vector3 feet = under(), ground;
        if (floorAt(feet.x, feet.y, feet.z, &ground, 5, 40)) feet.z = std::max(feet.z, ground.z);
        stand(feet);
        g_pose = &kLift, feel(.8f);
        if (high < 2.4f) return playAt("thud", him.at, 80), sack("pulled out of the helicopter");
    }
    Vector3 ground;
    if (floorAt(him.at.x, him.at.y, him.at.z, &ground, 2, 60)) stand(ground);
    g_rest = g_now + 3;
}

// Off the roof of a car and over the road, until he lies there
void tumble(Vector3 way, float speed) {
    const Vector3 from = him.at;
    Vector3 to = vec(from.x + way.x * speed, from.y + way.y * speed, from.z);
    floorAt(to.x, to.y, me.at.z - 1, &to, 3, 12) || floorAt(from.x, from.y, me.at.z - 1, &to, 3, 12);
    const float yaw = him.yaw;
    g_pose = nullptr;
    play(kVoice, "hurt", .9f);
    for (const double begun = g_now; g_now < begun + .9;) {
        if (!step()) break;
        const float t = static_cast<float>(g_now - begun) / .9f;
        stand(vec(mix(from.x, to.x, t), mix(from.y, to.y, t), mix(from.z, to.z, t) + 5 * t * (1 - t)));
        ENTITY::SET_ENTITY_ROTATION(him.ped, vec(t * 2 * kPi, 0, yaw), 2, TRUE);
    }
    playAt("thud", to, 80);
    ENTITY::SET_ENTITY_ROTATION(him.ped, vec(0, 0, yaw), 2, TRUE);
    stand(to);
}

// He is on the roof of their car and beats at the glass. Hard bends shake him off.
void roofRide() {
    const Entity car = me.car;
    const Vector3 c = where(car), top = up(c, 3.2f);
    VhRayHit hit{};
    const float roof = g_ray(&top, &c, VH_RAY_ALL, him.ped, VH_RAY_GLASS_STOPS, &hit) == 1 && hit.entity == car ? std::clamp(hit.pos.z - c.z, .5f, 2.4f) : .95f;
    Act act("car roof");
    static bool hinted;
    const Vector3 from = him.at;
    halt(), quiet(.3f);
    play(kVoice, "lift", .8f);
    for (const double begun = g_now; g_now < begun + .45;) {  // the leap
        if (!step() || me.car != car) return settle();
        const float t = static_cast<float>(g_now - begun) / .45f;
        const Vector3 to = up(where(car), roof);
        stand(vec(mix(from.x, to.x, t), mix(from.y, to.y, t), mix(from.z, to.z, t) + 4 * t * (1 - t)));
        turnTo(ENTITY::GET_ENTITY_HEADING(car), 12);
        g_pose = &kPerchUp, g_quick = 14, him.sink = .58f;
    }
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, FALSE);
    ENTITY::ATTACH_ENTITY_TO_ENTITY(him.ped, car, 0, vec(0, -.15f, roof + him.root), vec(0, 0, 0), FALSE, FALSE, FALSE, FALSE, 2);
    playAt("thud", me.at, 60);
    say("he is on the roof of their car, %.2f m over its middle", roof);
    if (!hinted) hinted = true, tell(tr("He is on your roof! Swerve hard to shake him off.", "A tetődön van! Kanyarogj élesen, úgy lerázhatod!"));
    float slip = 0, was = ENTITY::GET_ENTITY_HEADING(car), before = me.speed, side = 1;
    int hits = 0;
    double next = g_now + 1.5;
    bool down = false, off = false, out = false;
    while (step() && there(car)) {
        if (me.car != car) { out = true; break; }
        him.at = up(where(car), roof), him.yaw = ENTITY::GET_ENTITY_HEADING(car), watch();
        const float bend_ = std::remainder(him.yaw - was, 2 * kPi) / std::max(.001f, g_dt), pull = std::fabs(bend_) * me.speed, brake = std::max(0.f, (before - me.speed) / std::max(.001f, g_dt));
        was = him.yaw, before = me.speed;
        if (pull > 5) side = bend_ > 0 ? -1.f : 1.f;  // he goes on as the car turns away under him
        slip = std::max(0.f, slip + (pull > 5 ? std::min(pull, 16.f) * .30f : brake > 14 ? 3.f : -.45f) * g_dt);
        feel(.5f + .05f * hits);
        if (slip > 3) { off = true; break; }
        if (g_now > next - .5 && !down) g_pose = &kPerchUp, g_quick = 12;
        if (g_now > next) {
            next = g_now + rnd(.95f, 1.35f), hits++;
            g_pose = &kPerchDown, g_quick = 26, down = true;
            constexpr int kGlass[] = {-1, 0, 1, 6, 2, 3};
            if (hits < 6 && kGlass[hits] >= 0) _UNNAMED::SMASH_VEHICLE_WINDOW(car, kGlass[hits]);
            play(kSpeakL, hits > 1 ? "glass" : "bang", 1);
            PAD::SET_CONTROL_SHAKE(0, 160, 200);
            if (hits >= 7) break;
        }
        if (down && g_now > next - .75) down = false;
    }
    ENTITY::DETACH_ENTITY(him.ped, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(him.ped, TRUE);
    ENTITY::SET_ENTITY_COLLISION(him.ped, FALSE, FALSE, FALSE);
    if (!there(him.ped)) return;
    if (hits >= 7 && me.car == car) return sack("pulled out through the roof");
    const Vector3 way = off ? ahead(him.yaw - side * kPi / 2) : ahead(him.yaw + kPi / 2);
    say(off ? "they shook him off" : out ? "they left the car" : "he lets go of the car");
    tumble(way, off ? 7.f : 3.f);
    g_rest = g_now + (off ? 5 : 1.5), g_tosses++;
}

// ---- What a shot does to him ----

// He looks for his hat, picks it up, dusts it and puts it on again.
void hatOff() {
    const Vector3 from = up(him.at, 2.35f), away = ahead(heading(me.at, him.at) + rnd(-.5f, .5f));
    const float d = rnd(3.5f, 6);
    Vector3 lands;
    if (!floorAt(him.at.x + away.x * d, him.at.y + away.y * d, him.at.z, &lands, 2, 3)) lands = him.at;
    Object hat;
    if (!spawnObject(kHatProp, from, &hat)) return;
    Act act("hat");
    say("his hat flies off");
    keep(hat, 40, true);
    him.bare = true, dress();
    launch(hat, up(lands, .05f), 1.1f, vec(1.5f, 2, 15), true);
    halt(), quiet(.5f, false);
    play(kVoice, "hurt", std::clamp(.8f - him.dist / 90, .2f, .8f));
    const auto wait_ = [](double seconds) { for (const double end = g_now + seconds; g_now < end;) if (!step()) return false; return true; };
    bool on = wait_(1.4) && walkTo(lands, 2.6f, .75f, 8);
    g_pose = &kPick;
    on = on && wait_(.8);
    for (const double begun = g_now; on && there(hat) && g_now < begun + 2.2;) {
        on = step();
        const float t = static_cast<float>(g_now - begun);
        const Vector3 f = ahead(him.yaw), l = ahead(him.yaw + kPi / 2);
        place(hat, vec(him.at.x + f.x * .52f + l.x * .1f, him.at.y + f.y * .52f + l.y * .1f, him.at.z + mix(.4f, 1.62f, ease(t / .5f))));
        if (t > .5f) between(kDustA, kDustB, .5f + .5f * std::sin((t - .5f) * 17)), g_quick = 24;
        else g_pose = &kDustA, g_quick = 9;
        static double brushed;
        if (t > .5f && g_now > brushed) playAt("dust", him.at, 40), brushed = g_now + .37;
    }
    erase(hat);
    if (there(him.ped)) him.bare = false, dress();
    g_pose = nullptr;
    if (on) wait_(.4);
    g_tired = 0, g_burst = g_now + 6;  // and now he runs
}

// The sack falls, and he has to gather the bones.
void dropSack() {
    Act act("sack drop");
    him.light = true, dress();
    halt(), quiet(.5f, false);
    play(kVoice, "hurt", std::clamp(.9f - him.dist / 90, .25f, .9f));
    std::vector<Object> lost;
    const Vector3 at = him.at, back = ahead(him.yaw + kPi);
    Vector3 spot;
    Object o;
    if (floorAt(at.x + back.x * .8f, at.y + back.y * .8f, at.z, &spot) && spawnObject(kSackProp, up(spot, .15f), &o)) lost.push_back(keep(o, 60, true));
    for (int i = 0; i < 4 && there(him.ped); i++) {
        const Vector3 to = ahead(him.yaw + i * 1.5f + rnd(-.4f, .4f));
        const float d = rnd(1.3f, 3);
        if (!floorAt(at.x + to.x * d, at.y + to.y * d, at.z, &spot) || !spawnObject(kBoneProps[i], up(at, 1.3f), &o)) continue;
        lost.push_back(keep(o, 60, true));
        launch(o, up(spot, .05f), rnd(.5f, .8f), vec(rnd(3, 9), rnd(3, 9), 4), true);
    }
    bones(std::clamp(1 - him.dist / 60, .2f, 1.f));
    say("he drops the sack: %d things to gather", static_cast<int>(lost.size()));
    bool on = true;
    for (const double end = g_now + 1; g_now < end && on;) on = step();
    for (size_t i = lost.size(); i-- > 0;) {  // the sack comes last
        if (on && there(lost[i])) {
            const Vector3 w = where(lost[i]);
            walkTo(vec(w.x, w.y, him.at.z), 2.4f, .8f, 3);
            g_pose = &kPick, g_quick = 12;
            for (const double end = g_now + .65; g_now < end && on;) on = step();
            g_pose = nullptr;
            if (on) playAt("clack", him.at, 45);
        }
        erase(lost[i]);
    }
    if (there(him.ped)) him.light = false, dress();
}

// ---- What the world makes of him ----

Entity g_cop;       // one who shoots at him
int g_cops;         // how many

// He burns, and comes all the faster.
void burn() {
    say("he is on fire, %.0f m from them", him.dist);
    FIRE::START_ENTITY_FIRE(him.ped, 1.f, 0, 0);
    g_burns = g_now + 13, g_rage = std::max(g_rage, g_now + 11), g_hurt = 0, g_rest = 0, g_tired = g_rage + 4, g_until = std::max(g_until, g_burns);
    play(kVoice, "rage", std::clamp(1.2f - him.dist / 90, .4f, 1.f)), play(kLoop, "crackle", 0, true);
}

// A grenade beside him: he picks it out of the air, and back it goes.
bool catchIt() {
    static double next;
    const Vector3 lo = vec(him.at.x - 3.5f, him.at.y - 3.5f, him.at.z - 1), hi = vec(him.at.x + 3.5f, him.at.y + 3.5f, him.at.z + 4.5f);
    if (g_now < next || !MISC::IS_PROJECTILE_IN_AREA(lo, hi, FALSE)) return false;
    next = g_now + 2;
    alignas(16) Entity shell{};
    alignas(16) Vector3 at{};
    for (const uint32_t kind : {joaat("weapon_thrown_grenade"), joaat("weapon_thrown_molotov"), joaat("weapon_thrown_bomb"), joaat("weapon_thrown_flashbang")})
        if (MISC::GET_PROJECTILE_OF_PROJECTILE_TYPE_WITHIN_DISTANCE(him.ped, kind, 6.f, reinterpret_cast<Any>(&at), reinterpret_cast<Any>(&shell), FALSE, FALSE) && there(shell)) break;
    if (!there(shell)) return say("something was thrown at him, and the game does not say what"), false;
    Act act("grenade");
    halt();
    const auto hand = [] { const Vector3 r = ahead(him.yaw - kPi / 2); return vec(him.at.x + r.x * .55f, him.at.y + r.y * .55f, him.at.z + 2.1f); };
    g_pose = &kWind, g_quick = 24;
    ENTITY::FREEZE_ENTITY_POSITION(shell, TRUE);
    for (const double end = g_now + .3; g_now < end;) {
        if (!step() || !there(shell)) return true;
        turnTo(heading(him.at, me.at), 12);
        place(shell, hand());
    }
    float time;
    const Vector3 to = target(where(shell), 22, .8f, &time);
    launch(shell, to, std::min(time, 1.6f), vec(6, 0, 3), false);
    playAt("swish", him.at, 60);
    say("he throws it back");
    g_pose = &kThrow;
    for (const double end = g_now + .5; g_now < end && step();) {}
    return true;
}

// Every frame that he is about. TRUE when it was a trick of its own.
bool stir() {
    static double cars, people, fire;
    static std::pair<Entity, double> known[64];
    static int at;
    const auto again = [&](Entity e, double seconds) {  // not the same one all the time
        for (auto& k : known)
            if (k.first == e) return g_now > k.second ? k.second = g_now + seconds, true : false;
        known[at++ % 64] = {e, g_now + seconds};
        return true;
    };
    Entity list[64];
    if (g_set.on[kAlarm] && g_now > cars) {
        cars = g_now + .6;
        const int n = std::min(24, g_near(VH_WORLD_VEHICLES, &him.at, 13 * std::max(1.f, him.size * .6f), list, 24));
        for (int i = 0; i < n; i++)
            if (list[i] != me.car && VEHICLE::IS_VEHICLE_SEAT_FREE(list[i], -1) && VEHICLE::IS_THIS_MODEL_A_CAR(modelOf(list[i])) && again(list[i], 60)) VEHICLE::SET_VEHICLE_ALARM(list[i], TRUE), _UNNAMED::START_VEHICLE_ALARM(list[i]);
    }
    if (g_now > people && (g_set.on[kPeople] || g_set.on[kPolice])) {
        people = g_now + .8, g_cops = 0, g_cop = {};
        const int n = std::min(64, g_near(VH_WORLD_PEDS, &him.at, 45, list, 64));
        for (int i = 0; i < n; i++) {
            const Entity p = list[i];
            if (p == him.ped || p == me.ped || ENTITY::IS_ENTITY_DEAD(p) || !PED::IS_PED_HUMAN(p)) continue;
            if (g_set.on[kPolice] && std::binary_search(std::begin(kCops), std::end(kCops), modelOf(p))) {
                g_cops++, g_cop = p;
                if (again(p, 9)) TASK::TASK_COMBAT_PED(p, him.ped, 0, 16, 0, 0);
            } else if (g_set.on[kPeople] && flat(where(p), him.at) < 18 * std::max(1.f, him.size * .6f) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && again(p, 20)) {
                TASK::TASK_FLEE_PED(p, him.ped, 200, static_cast<Any>(-1));
                AUDIO::PLAY_PAIN(p, 7, 0, FALSE, FALSE);
            }
        }
    }
    if (g_set.on[kFire] && g_now > fire) {
        fire = g_now + .25;
        if (g_now > g_burns && g_burns) g_burns = 0, FIRE::STOP_ENTITY_FIRE(him.ped, FALSE, FALSE), fade(kLoop, 0, 1), say("the fire is out");
        else if (!g_burns && him.size == 1 && (FIRE::IS_ENTITY_ON_FIRE(him.ped) || FIRE::GET_NUMBER_OF_FIRES_IN_RANGE(up(him.at, .4f), 1.3f) > 0)) burn();
    }
    if (g_burns) fade(kLoop, std::clamp(1.1f - him.dist / 50, 0.f, 1.f), .2f);
    if (g_set.on[kGrenade] && him.size == 1 && catchIt()) return true;
    return g_cops && g_now > g_hurlAt && him.size == 1 && spareCar(him.at, 24, true).valid() && hurl(g_cop);  // their own car
}

}  // namespace
