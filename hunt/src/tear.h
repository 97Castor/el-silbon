// Someone in his hands, and then in two: how they lie there and struggle, where the other half comes from, the sack, and the blood.
// To the game they stand upright all the while, for no native is known to turn a ped safely: their bones do the rest. Torn, they are two
// peds in the same clothes, one without legs and one with nothing above them. And the blood is drawn, like the rest of the picture.
#pragma once
#include "tricks.h"

namespace {

void scatter(Vector3 at, float far_);  // play.h: whoever sees it runs

Vector3 toward(Vector3 a, Vector3 b, float t) { return vec(mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t)); }
Vector3 plus(Vector3 a, Vector3 b, float k = 1) { return vec(a.x + b.x * k, a.y + b.y * k, a.z + b.z * k); }

// ---- Blood ----

struct Drop {
    Vector3 at, way;
    float left, size;  // seconds, metres
};
struct Splash {
    float x, y, size, run;  // on the lens, and how far it runs down
    double from;
};
std::vector<Drop> g_drops;
std::vector<Splash> g_lens;
Vector3 g_mistAt;
double g_mistFrom = -9;
int g_blob = -1, g_mist = -1;

void makeBlood() {
    constexpr int N = 64;
    std::vector<uint32_t> blob(N * N), mist(N * N);
    const auto paint = [](float r, float g, float b, float a) {  // premultiplied
        const auto part = [&](float v) { return static_cast<uint32_t>(std::clamp(v * a, 0.f, 255.f)); };
        return static_cast<uint32_t>(255 * a) << 24 | part(r) << 16 | part(g) << 8 | part(b);
    };
    for (int i = 0; i < N * N; i++) {
        const float x = (i % N + .5f) / N * 2 - 1, y = (i / N + .5f) / N * 2 - 1, turn = std::atan2(y, x), d = std::hypot(x, y);
        const float rim = d / (.80f + .09f * std::sin(turn * 3) + .06f * std::sin(turn * 5 + 1)), shine = std::clamp(1 - std::hypot(x + .26f, y + .30f) * 5, 0.f, 1.f);
        blob[i] = paint(mix(138, 58, rim) + 90 * shine, 6 + 70 * shine, 6 + 70 * shine, std::clamp((1 - rim) * 9, 0.f, 1.f) * .92f);
        mist[i] = paint(118, 8, 8, std::pow(std::clamp(1 - d, 0.f, 1.f), 1.6f) * rnd(.6f, 1));
    }
    g_blob = createTextureFromPixels(blob.data(), N, N), g_mist = createTextureFromPixels(mist.data(), N, N);
}

void bleed(Vector3 at, int n, float hard, Vector3 way) {
    for (int i = 0; i < n && g_drops.size() < 260; i++) {
        const float turn = rnd(0, 2 * kPi), out = hard * std::sqrt(rnd(0, 1));
        g_drops.push_back({at, vec(way.x + std::cos(turn) * out, way.y + std::sin(turn) * out, way.z + hard * rnd(-.2f, .9f)), rnd(.5f, 1.2f), rnd(.005f, .017f)});
    }
}
void burst(Vector3 at) {
    bleed(at, 90, 4.6f);
    g_mistAt = at, g_mistFrom = seconds();
    for (int i = 0; i < 18; i++) g_lens.push_back({rnd(.03f, .97f), rnd(.02f, .85f), .012f + .055f * std::pow(rnd(0, 1), 3.f), rnd(0, .10f), seconds() + rnd(.02f, .16f)});
}

// Every picture, whichever script paints it
void blood() {
    static double last;
    const double now = seconds();
    const float dt = static_cast<float>(std::clamp(now - last, 0., .1)), old = static_cast<float>(now - g_mistFrom);
    last = now;
    float x, y, u, v;
    for (size_t i = 0; i < g_drops.size();) {
        Drop& d = g_drops[i];
        if ((d.left -= dt) < 0) {
            d = g_drops.back(), g_drops.pop_back();
            continue;
        }
        d.way.z -= 9.8f * dt, d.at = plus(d.at, d.way, dt);
        const Vector3 tail = plus(d.at, d.way, -.035f);
        if (g_screen(&d.at, &x, &y) && g_screen(&tail, &u, &v)) drawLine(u, v, x, y, std::clamp(d.size / std::max(.4f, dist(me.cam, d.at)), .0010f, .02f), 0x6E070700u | static_cast<uint32_t>(std::min(1.f, d.left * 4) * 235));
        i++;
    }
    if (old < .7f && g_mist >= 0 && g_screen(&g_mistAt, &x, &y)) {
        const float h = (.9f + 2.2f * old) / std::max(1.f, dist(me.cam, g_mistAt)), w = h * 9 / 16;
        drawImage(g_mist, x - w / 2, y - h / 2, w, h, .85f * (1 - old / .7f));
    }
    for (size_t i = 0; i < g_lens.size();) {
        const Splash s = g_lens[i];
        const float t = static_cast<float>(now - s.from), down = s.run * (1 - std::exp(-.8f * t)), shows = std::clamp((5 - t) / 2.5f, 0.f, 1.f), w = s.size * 9 / 16;
        if (t > 5) {
            g_lens[i] = g_lens.back(), g_lens.pop_back();
            continue;
        }
        if (t > 0 && g_blob >= 0) {
            if (down > s.size * .5f) drawLine(s.x, s.y, s.x, s.y + down, s.size * .34f, 0x50040400u | static_cast<uint32_t>(150 * shows));
            drawImage(g_blob, s.x - w / 2, s.y + down - s.size / 2, w, s.size, shows);
        }
        i++;
    }
}

// ---- The other half ----

struct {
    Ped of, made;
    bool wanted, done;
} g_twin;

uint32_t g_clothes;  // what it will wear, while the game makes it

void askTwin(Ped of) { g_twin = {of, {}, true, false}; }
void dropTwin() {
    if (there(g_twin.made)) erase(g_twin.made);
    g_twin = {};
}

// A script of its own: the game takes its time to make another one like them, and he must not stand still meanwhile.
void makeTwins() {
    for (;; WAIT(0)) {
        const Ped of = g_twin.of;
        if (!g_twin.wanted || g_twin.done) continue;
        if (!there(of)) {
            g_twin.done = true;
            continue;
        }
        const Vector3 back = ahead(me.yaw + kPi), at = vec(me.at.x + back.x * 30, me.at.y + back.y * 30, me.at.z);
        const uint64_t model = modelOf(of);
        const uint32_t clothes = g_clothes = outfitSave(of);
        Ped made{};
        const bool alike = clothes ? spawnPedOutfit(model, at, 0, clothes, &made) != FALSE : (spawnPed(model, at, 0, &made), false);
        if (clothes) outfitRelease(clothes), g_clothes = 0;
        if (there(made)) {
            ENTITY::SET_ENTITY_VISIBLE(made, FALSE);
            ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
            ENTITY::SET_ENTITY_COLLISION(made, FALSE, FALSE, FALSE);
            ENTITY::SET_ENTITY_INVINCIBLE(made, TRUE);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(made, TRUE);
            AUDIO::STOP_PED_SPEAKING(made, TRUE);
            keep(made, 60, true);
        }
        say("another one like them: %s", !there(made) ? "the game would not" : alike ? "in the same clothes" : "in clothes of its own");
        if (g_twin.of == of) g_twin.made = made, g_twin.done = true;
        else if (there(made)) erase(made);  // nobody waits for it any more
    }
}

// ---- In his hands ----

auto* const g_bones = newer<decltype(::pedBonesSet)>("pedBonesSet");
constexpr float kCollar = .45f, kThigh = .33f, kRod = .34f;  // metres from their hips to where his left hand has them, and his right one; and what swings below it
enum Part { kWhole, kTop, kLegsOnly };

// The turn that takes a bone from how it is in someone who stands to X along its length, with Y as near to forward as can be: right, forward
// and up as they see it. SENSE: 1 for the root of the spine, whose x points up, -1 for the pelvis, whose x points down
void aimBone(float* turn, float sense, Vector3 x) {
    const Vector3 ahead_ = std::fabs(x.y) < .95f ? vec(0, 1, 0) : vec(0, 0, 1);
    const float along_ = x.x * ahead_.x + x.y * ahead_.y + x.z * ahead_.z;
    Vector3 y = plus(ahead_, x, -along_);
    const float l = std::sqrt(y.x * y.x + y.y * y.y + y.z * y.z);
    y = vec(y.x / l, y.y / l, y.z / l);
    const Vector3 z = vec(x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x);
    const bool free = std::hypot(z.x, z.y) > .02f;  // else the first turn and the last one are the same
    turn[0] = (free ? std::atan2(-z.y, -sense * z.x) : std::atan2(-sense * y.x, y.y)) * 180 / kPi;
    turn[1] = std::asin(std::clamp(sense * z.z, -1.f, 1.f)) * 180 / kPi;
    turn[2] = free ? std::atan2(-sense * y.z, sense * x.z) * 180 / kPi : 0;
}

// PED as he holds them. HIP: where the upper half begins, and the legs; WAY: from there to the head, and to the feet. WILD: 1 they fight
// for their life, 0 they hang limp. SIZE: smaller, the deeper in the sack.
void lay(Ped ped, Part part, const Vector3 (&hip)[2], const Vector3 (&way)[2], float yaw, float wild, float size = 1) {
    const Vector3 at = part == kWhole ? toward(hip[0], hip[1], .5f) : hip[part == kLegsOnly], r = ahead(yaw - kPi / 2), f = ahead(yaw);
    const auto seen = [&](Vector3 v) { return vec(v.x * r.x + v.y * r.y, v.x * f.x + v.y * f.y, v.z); };
    place(ped, at), ENTITY::SET_ENTITY_HEADING(ped, yaw);
    VhBonePose b[12] = {};
    int n = 0;
    for (const int i : {0, 1}) {  // what carries them: the root of the spine, and the pelvis
        VhBonePose& p = b[n++];
        const bool gone = part != kWhole && i == (part == kTop);
        const Vector3 is = seen(way[i]), off = gone ? plus({}, seen(way[!i]), .06f * size) : seen(plus(hip[i], at, -1));  // what is not there hides in the other half
        p.tag = i ? kHipBone : kBackBone, p.flags = VH_BONE_ROTATION | VH_BONE_TRANSFORM;
        if (!gone) aimBone(p.rot, i ? -1.f : 1.f, is);
        p.pos[0] = std::clamp(off.x, -1.f, 1.f), p.pos[1] = std::clamp(off.y, -1.f, 1.f), p.pos[2] = std::clamp(off.z, -1.f, 1.f);
        p.scale[0] = p.scale[1] = p.scale[2] = gone ? .1f : size;
    }
    const auto limb = [&](int bone, float x, float y, float z) { b[n].tag = bone, b[n].flags = VH_BONE_ROTATION, gameTurn(x, y, z, b[n++].rot); };
    const float t = static_cast<float>(g_now) * 11, limp = 1 - wild;
    if (part != kLegsOnly) {
        limb(kBones[3], 0, limp * 14, 0), limb(kBones[kHead], 0, wild * (15 * std::sin(t * .7f) - 15) + limp * 34, wild * 20 * std::sin(t * .8f) + limp * 16);
        for (const int i : {0, 1}) {
            const float side = i ? -1.f : 1.f, a = t + i * 2.2f;
            limb(kBones[5 + i], 0, wild * (60 + 45 * std::sin(a)), side * wild * (20 + 30 * std::sin(a * 1.3f + 1)));
            limb(kBones[7 + i], 0, wild * (45 + 35 * std::sin(a * 1.1f + 2)), 0);
        }
    }
    if (part != kTop)
        for (const int i : {0, 1}) {
            const float a = t * .9f + i * kPi;
            limb(kLegs[0][i], 0, wild * (28 + 42 * std::sin(a)) + limp * 4, 0), limb(kLegs[1][i], 0, -wild * (40 + 38 * std::sin(a + 1)) - limp * 12, 0);
        }
    if (std::find(g_turned.begin(), g_turned.end(), ped) == g_turned.end()) g_turned.push_back(ped);
    static bool told;
    if ((!g_bones || g_bones(ped, b, n, sizeof(VhBonePose)) < n) && !told) told = true, say("some of their bones cannot be turned here");
}

// What hangs from his hand, a weight on a rod: the way from the hand down to it
struct Weight {
    Vector3 at, speed;
};
Vector3 dangle(Weight& w, Vector3 hand) {
    const Vector3 was = w.at;
    w.speed.z -= 9.8f * g_dt;
    const Vector3 to = plus(w.at, w.speed, g_dt);
    w.at = toward(hand, to, kRod / std::max(.02f, dist(hand, to)));
    if (g_dt > 0) w.speed = plus({}, plus(w.at, was, -1), std::exp(-1.5f * g_dt) / g_dt);
    return plus({}, plus(w.at, hand, -1), 1 / kRod);
}

// ---- The sack ----

struct Catch {
    Ped top, legs;  // LEGS: none when they went in whole
};
std::vector<Catch> g_full;  // whom he has in there

void swell(float more = 0) { him.full = std::min(1.9f, 1 + .12f * g_full.size() + more), dress(); }
void stow(Ped p) {
    if (!there(p)) return;
    ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
}

// He lifts WHOM up before him, pulls until they give, shows what he has, and puts one half after the other into the sack. The one who is
// to be the other half has been asked for. FALSE: it broke off, and they are free again, or gone.
bool pack(Ped whom) {
    const Vector3 first = where(whom);
    const float turned = std::remainder(ENTITY::GET_ENTITY_HEADING(whom) - him.yaw - kPi, 2 * kPi);
    const auto mouth = [] { const Vector3 b = ahead(him.yaw + kPi); return vec(him.at.x + b.x * .5f, him.at.y + b.y * .5f, him.at.z + 2.15f); };
    const auto bulge = [](float t) { return std::sin(std::clamp(t / .3f, 0.f, 1.f) * kPi); };  // the sack, when something falls into it
    Vector3 hip[2], way[2];
    int heard = 0;
    const auto held = [&](float t) {
        if (!there(whom)) return false;
        const float a = ease((t - .10f) / .40f), pull = ease((t - .7f) / .5f), sag = (1 - pull) * (.05f * std::sin(static_cast<float>(g_now) * 9) - .13f);
        const Vector3 left = ahead(him.yaw + kPi / 2);
        const auto lean = [&](float turn) { return vec(left.x * std::sin(turn), left.y * std::sin(turn), std::cos(turn)); };
        way[0] = lean(a * (kPi / 2 + sag)), way[1] = lean(kPi + a * (kPi / 2 - sag));  // their head to his left, and their feet to his right
        for (const int i : {0, 1}) hip[i] = toward(first, plus(palm(i, *g_pose), way[i], i ? -kThigh : -kCollar), a);
        lay(whom, kWhole, hip, way, him.yaw + kPi + turned * (1 - a), ease((t - .1f) / .3f));
        him.shiver = 3.5f * pull;
        if (heard == 0 && t > .5f) heard = 1, AUDIO::PLAY_PAIN(whom, 7, 0, FALSE, FALSE);
        if (heard == 1 && t > .7f) heard = 2, play(kVoice, "groan", .8f), playAt("tear_1", him.at, 40);
        if (heard == 2 && t > 1) heard = 3, AUDIO::PLAY_PAIN(whom, 7, 0, FALSE, FALSE), playAt("tear_2", him.at, 40);
        return true;
    };
    bool well = perform({{.12f, &pose::Seize, kFaster}, {.50f, &pose::Hoist}, {.68f, &pose::Hoist}, {1.2f, &pose::Strain}}, 1, held);
    for (const double begun = g_now; well && !g_twin.done && g_now < begun + 1.2;) well = held(9) && step();  // they are tough
    const Ped legs = g_twin.done ? g_twin.made : Ped{};
    if (!well || !there(whom)) {
        dropTwin();
        return there(whom) ? release(whom), false : false;
    }
    if (!there(legs)) {  // in one piece, then: feet first
        dropTwin(), say("they do not tear");
        const bool in = perform({{.25f, &pose::OverR}, {.45f, &pose::StuffR}, {.7f, &pose::StuffR}, {.9f, &pose::Hitch}, {1.1f, &pose::Stand}}, 1, [&](float t) {
            if (!there(whom)) return false;
            const float a = ease(t / .25f), down = ease((t - .4f) / .3f), size = mix(1, .25f, down);
            way[0] = vec(0, 0, 1), way[1] = vec(0, 0, -1);
            hip[0] = hip[1] = up(toward(toward(hip[0], palm(1, *g_pose), a), mouth(), ease((t - .3f) / .2f)), -(kCollar + .5f * down) * size);
            if (t < .7f) lay(whom, kWhole, hip, way, him.yaw + kPi, 1, size);
            else stow(whom), swell(.12f + .2f * bulge(t - .7f));
            return true;
        });
        if (!there(whom)) return false;
        return in ? stow(whom), g_full.push_back({whom, {}}), swell(), true : (swell(), release(whom), false);
    }

    Weight hang[2];
    for (const int i : {0, 1}) hang[i] = {plus(palm(i, *g_pose), way[i], i ? kRod : -kRod), {}};
    bool torn = false, in[2] = {};
    perform({{.12f, &pose::Rip, kFaster}, {.32f, &pose::Gloat}, {.80f, &pose::Gloat}, {1, &pose::OverR}, {1.22f, &pose::StuffR}, {1.36f, &pose::StuffR}, {1.56f, &pose::OverL}, {1.78f, &pose::StuffL}, {1.92f, &pose::StuffL}, {2.12f, &pose::Hitch}, {2.4f, &pose::Stand}}, 1, [&](float t) {
        if (!there(whom) || !there(legs)) return false;
        if (t < .05f) return held(9);
        if (!torn) {
            torn = true, him.shiver = 0;
            keep(whom, 60, true), g_twin = {};  // what is left of them is his
            ENTITY::SET_ENTITY_INVINCIBLE(whom, TRUE), AUDIO::STOP_PED_SPEAKING(whom, TRUE);
            ENTITY::SET_ENTITY_VISIBLE(legs, TRUE);
            const Vector3 mid = toward(hip[0], hip[1], .5f);
            burst(mid), bleed(hip[0], 30, 1.5f, plus({}, way[0], -3)), bleed(hip[1], 30, 1.5f, plus({}, way[1], -3));
            playAt("split", him.at, 90), PAD::SET_CONTROL_SHAKE(0, 350, 255);
            FIRE::ADD_EXPLOSION(mid, 0, 0.f, FALSE, TRUE, .25f);  // unseen, unheard and harmless: the picture shakes
            say("torn in two"), scatter(him.at, 32);
        }
        if (heard == 3 && t > .34f) heard = 4, play(kVoice, "laugh", .9f);
        float more = 0;
        for (const int i : {1, 0}) {  // the legs go first
            const float from = i ? 1.08f : 1.64f, down = ease((t - from - .12f) / .24f), size = mix(1, .28f, down);
            const Ped half = i ? legs : whom;
            if (t > from + .36f) {
                if (!in[i]) in[i] = true, stow(half), playAt("dust", him.at, 30), playAt("thud", him.at, 30, .5f);
                more += .06f + .16f * bulge(t - from - .36f);
                continue;
            }
            const Vector3 hand = up(toward(palm(i, *g_pose), mouth(), ease((t - from) / .2f)), -.6f * down), falls = dangle(hang[i], hand);
            way[i] = plus({}, falls, i ? 1.f : -1.f);
            hip[i] = plus(hand, way[i], -(i ? kThigh : kCollar) * size);
            lay(half, i ? kLegsOnly : kTop, hip, way, him.yaw + kPi, i ? .5f * std::exp(-1.6f * t) : std::exp(-7 * t), size);
            if (down == 0 && rnd(0, 1) < g_dt * 45) bleed(hip[i], 1, .35f);
        }
        if (more) swell(more);
        return true;
    });
    if (!torn) return dropTwin(), there(whom) ? release(whom), false : false;
    for (const Ped p : {whom, legs}) stow(p);
    if (!there(whom) || !there(legs)) {
        for (const Ped p : {whom, legs}) if (there(p)) erase(p);
        return swell(), false;
    }
    return g_full.push_back({whom, legs}), swell(), true;
}

// One half flies, and lies there.
void hurlHalf(Ped half, Part part, Vector3 to, float time) {
    const Vector3 at = where(half), hip[2] = {at, at}, way[2] = {vec(0, 1, 0), vec(0, 1, 0)};
    lay(half, part, hip, way, 0, 0);  // when it comes down it lies on its back
    ENTITY::SET_ENTITY_VISIBLE(half, TRUE);
    launch(half, up(to, .14f), time, vec(rnd(5, 9), rnd(-3, 3), rnd(-3, 3)), true, Flight::kParts);
    bleed(at, 10, 1.5f);
}

}  // namespace
