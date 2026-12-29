// The state of the hunt, and everything one hears of him.
#pragma once
#include "dogs.h"
#include "him.h"

namespace {

enum class Mode { Away, Wait, Hunt } g_mode = Mode::Away;  // Wait: not here, he comes at g_next
double g_next, g_until;     // g_until: when he has had enough of it, if he is not near
double g_whistleAt, g_bonesAt, g_breathAt;
float g_whistleFrom, g_whistleLoud, g_bonesLoud;  // the heading it seems to come from
double g_hurtFrom, g_hurt;  // shot at, and wounded until; 0 when he is not
double g_burst, g_tired;    // he runs at them until; he has to walk until
double g_rest;              // he stands and watches where the car went, until
int g_tries, g_lost, g_tosses;  // looks for a place; how often tonight they got away; cars he threw since he is here
double g_tonight;           // when he sets out this night, 0 by day
bool g_held;                // the player is held still in the sack
int g_visits;               // times he came tonight
int g_caught;                // times they were in the sack tonight
bool g_five;                // he comes because of their five stars
double g_fiveUntil;         // first he sees to the police, until
double g_puzzled;           // he does not understand where they went, until
double g_hurlAt;            // he throws nothing before
float g_dice;               // what he does with a car this time
enum Kind { kAnyone, kUsual, kSmall, kTall, kCyclist, kGolfer, kDriver, kPassenger, kRoofs, kThrower, kJuggler, kBowler, kBather };
Kind g_want = kAnyone;      // what the menu called for
Kind g_kind = kAnyone;      // how he comes this time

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
    g_summoned = g_hurry = g_five = false, g_kind = kAnyone;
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
    const uint64_t model = modelOf(me.ped);
    return model == kLucia || (model != kJason && !PED::IS_PED_MALE(me.ped));
}

bool above() { return g_set.on[kAbove] && him.shown && him.at.z - (me.at.z - 1) > 2.6f; }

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
    both(kBonesL, (above() ? "up_bones_" : "bones_") + std::to_string(1 + static_cast<int>(rnd(0, 3.99f))), heading(me.at, him.at), g_bonesLoud = loud);
}

// A few words of Spanish at their ear: 1 I hear you, 2 don't run, 3 where are you, 4 give me your bones, 5 behind you
void whisper(int which = 0) {
    static int last;
    int n = which ? which : 1 + static_cast<int>(rnd(0, 3.99f));
    if (!which && n == last) n = n % 4 + 1;
    last = n;
    constexpr struct { const char *es, *en, *hu; } kSaid[] = {{"Te oigo...", "I hear you", "Hallak"}, {"No corras...", "Do not run", "Ne fuss"}, {"¿Dónde estás?", "Where are you?", "Hol vagy?"},
                                                             {"Dame tus huesos...", "Give me your bones", "Add ide a csontjaid"}, {"Detrás de ti...", "Behind you", "Mögötted"}};
    char text[120];
    snprintf(text, sizeof(text), "%s  (%s)", kSaid[n - 1].es, tr(kSaid[n - 1].en, kSaid[n - 1].hu));
    hudSubtitle(text, 2600);
    both(kSpeakL, "es_" + std::to_string(n), me.yaw + rnd(-1.9f, 1.9f), .9f);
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
    g_mode = Mode::Wait, g_next = g_now + seconds, g_tries = g_tosses = 0, g_hurry = false, g_kind = kAnyone;
    g_hurt = g_rage = g_burst = g_tired = g_rest = 0, g_whistleLoud = 0, g_life = -1;
    if (him.ped.valid()) him.bare = him.light = false, grow(1), dress();
}

// They got away from him
void lose() {
    const bool again = me.car.valid() && ++g_lost % 3;
    say("he lost them, %.0f m away", him.dist);
    if (glimpsed()) vanish();  // a bit of him is in sight still
    wait(again ? rnd(14, 30) * mix(1.2f, .7f, late()) : relief());
    quiet(.6f, false);
    say("peace for %.0f s", g_next - g_now);
    if (g_summoned && !isNight()) leave();
}

void begin(bool summoned) {
    g_summoned = summoned, g_lost = g_visits = g_caught = 0;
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
    if (!on) ENTITY::SET_ENTITY_VISIBLE(me.ped, TRUE);
    g_held = on;
}

void darkness(double until) {
    while (g_now < until) holdGameSaves(2000), frame();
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
            const uint64_t model = modelOf(peds[i]);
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

// He is there from now on.
void arrive(const char* how) {
    g_mode = Mode::Hunt, g_until = g_now + mix(90, 180, late());
    g_whistleAt = g_now + .1, g_bonesAt = g_breathAt = g_now + 4;
    g_hurlAt = g_now + (me.at.z - him.at.z > 4 ? 3 : rnd(6, 16)), g_dice = rnd(0, 1);
    say("he is here: %.0f m away at %.0f %.0f %.0f%s", him.dist, him.at.x, him.at.y, him.at.z, how);
    if (!g_summoned) return;
    char text[80];
    snprintf(text, sizeof(text), "El Silbón: %.0f m", him.dist);
    showNotification(text);
}

}  // namespace
