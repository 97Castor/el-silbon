// El Silbon hunts: ElSilbon.asi, a plugin for ViceHook 0.32 or newer. ElSilbon.dll beside it puts his figure into the game.
//
// From nine in the evening to four in the morning he comes for the player on his own two feet, always a little faster than
// they go. The nearer he is, the quieter he whistles; at the end there is no sound at all, and he runs. A bullet makes him
// clutch his wounds and limp, and then he comes much faster than before, on all fours. A car with them in it he lifts over his
// head and throws, and others he throws after them. Whom he gets hold of goes into the sack.
//
// game.h: the log, the settings, sound and picture. him.h: his figure and how he moves. night.h: the state of the hunt and his
// voice. tricks.h: what he lifts, throws and holds. sack.h: in the sack and out of it. shows.h: the mini, the giant and the
// fun. play.h: the player is him. menu.h: F4. Here they come together.
#include "menu.h"

namespace {

// On the road ahead of a moving car: at its edge, the next time in the middle of it
bool roadAhead(Vector3* spot, bool patient) {
    const Vector3 way = vec(me.way.x / me.speed, me.way.y / me.speed, 0);
    const float d = std::clamp(me.speed * 5, 70.f, 160.f) * rnd(.7f, 1);
    Vector3 at = vec(me.at.x + way.x * d, me.at.y + way.y * d, me.at.z);
    alignas(16) Vector3 node{};
    alignas(16) float nodeWay[4] = {};
    if (PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(nodeWay), 1, 3.f, FALSE) && flat(node, at) < 30) at = node;
    if (g_lost % 2 == 0) at.x -= way.y * 3.5f * him.side, at.y += way.x * 3.5f * him.side;
    if (!groundAt(at.x, at.y, d, spot) || flat(*spot, me.at) < 45) return false;
    return (!patient && flat(*spot, me.at) > 110) || !inView(*spot);  // a bend or a rise hides how he gets there, or else the night does
}

// How he comes this time
Kind choose() {
    if (g_want != kAnyone) return std::exchange(g_want, kAnyone);
    const bool drives = me.car.valid() && me.speed > 6;
    if (g_five || !g_visits++ || me.indoors) return kUsual;
    if (rnd(0, 1) < g_set.odds) {
        if (g_set.on[kGiant] && (!g_set.on[kMini] || drives || rnd(0, 1) < .42f)) return kTall;
        if (g_set.on[kMini] && !drives) return kSmall;
    }
    if (drives) return g_lost && g_set.on[kThief] && rnd(0, 1) < .45f ? kDriver : kUsual;
    const float r = rnd(0, 1);
    if (r < .10f) return g_set.on[kBicycle] ? kCyclist : kUsual;
    if (r < .19f) return g_set.on[kGolf] ? kGolfer : kUsual;
    if (r < .28f) return g_set.on[kJuggle] ? kJuggler : kUsual;
    if (r < .36f) return g_set.on[kBowl] ? kBowler : kUsual;
    return r < .62f && g_set.on[kPlaces] ? kRoofs : kUsual;
}

// Somewhere behind them, for one who is higher than the houses
bool tallSpot(Vector3* spot) {
    const float d = rnd(90, 140);
    const Vector3 to = ahead(me.yaw + kPi + rnd(-1, 1) * (g_tries < 60 ? .9f : 2.4f));
    *spot = vec(me.at.x + to.x * d, me.at.y + to.y * d, me.at.z - 1);
    if ((!floorAt(spot->x, spot->y, spot->z, spot, 12, 20) || deep(*spot, 3)) && g_tries < 150) return g_tries++, false;
    return g_tries >= 220 || !(onScreen(up(*spot, 4)) || onScreen(up(*spot, 12)) || onScreen(up(*spot, 24))) || (g_tries++, false);
}

// He comes into the world, where they do not see it.
void appear() {
    const bool first = g_kind == kAnyone;
    if (first) g_kind = choose();
    const bool tall = g_kind == kTall, tiny = g_kind == kSmall;
    if (!make(tall ? 10.f : tiny ? .27f : 1.f)) return leave(), void(g_tonight = g_now + 60);
    if (first) {
        const Kind k = g_kind;
        if (k == kBather) return beach(true), wait(2), void(isNight() || g_five ? void() : leave());
        const bool own = k == kDriver || k == kCyclist || k == kGolfer || k == kRoofs || k == kPassenger;  // these need no place from here
        for (int i = 0; own && i < (g_summoned ? 25 : 3); i++) {
            if (k == kRoofs ? roofs() : k == kPassenger ? backSeat() : ride(k)) return;
            if (k == kRoofs || k == kPassenger) break;
            frame(), seePlayer();
        }
        if (own) say("that cannot be done here"), g_kind = kUsual;
    }
    if (him.away && g_kind == kUsual && flat(him.at, me.at) < 140) {  // he goes on from where he stood
        if (inView(him.at)) return;
        const Vector3 at = him.at;
        return put(at), haunt(2), arrive(", as before");
    }
    Vector3 spot;
    bool walls = false;
    if (tall) {
        if (!tallSpot(&spot)) return;
    } else if (me.car.valid() && me.speed > 6 && !tiny) {
        if (!roadAhead(&spot, g_tries < 90)) {
            if (++g_tries > 200) g_tries = 0, g_next = g_now + 4;
            return;
        }
    } else if (!seek(tiny ? 20.f : g_kind == kThrower ? 34 : g_kind == kJuggler ? 58 : g_kind == kBowler ? 44 : g_summoned ? 36 : me.indoors ? 30 : mix(95, 60, late()), g_tries, &spot)) {
        if (g_tries < 300) return;
        const Vector3 back = ahead(me.yaw + kPi + rnd(-.5f, .5f));  // there is no such place: he comes through the walls
        spot = vec(me.at.x + back.x * 25, me.at.y + back.y * 25, me.at.z - 1), walls = true;
        if (onScreen(up(spot, .3f)) || onScreen(up(spot, 2.3f))) return;
    }
    const auto enter = [&] { dress(), put(spot); };
    if (tall && g_tries >= 220) blink(enter);  // he is seen wherever he stands
    else enter();
    if (walls) haunt(6);
    arrive(walls ? ", in the walls" : "");
    if (g_kind == kThrower) g_hurlAt = 0;
}

bool inSwamp() {
    return std::any_of(std::begin(kSwamp), std::end(kSwamp), [](const float* p) { return std::hypot(p[0] - me.at.x, p[1] - me.at.y) < 1200; });
}

// They drive, and he is far behind them, where nobody looks: he takes a car, or he runs as only the dead can, and is on the road
// before them. The dot on the map goes with him.
void overtake() {
    g_lost++, g_tosses = 0, g_dice = rnd(0, 1);
    const Vector3 from = him.at;
    if (g_set.on[kThief] && rnd(0, 1) < .35f && ride(kDriver)) return;
    hide(), him.away = true;
    Vector3 spot{};
    bool found = false;
    for (const double begun = g_now; !found && g_now < begun + 4;) {
        if (!step()) break;
        const float t = static_cast<float>(g_now - begun), part = ease(t);
        const Vector3 to = vec(me.at.x + me.way.x * 4, me.at.y + me.way.y * 4, me.at.z - 1);
        him.at = vec(mix(from.x, to.x, part), mix(from.y, to.y, part), mix(from.z, to.z, part)), place(him.ped, up(him.at, him.root));
        found = t > 1 && me.speed > 6 && roadAhead(&spot, t < 2.6f);
    }
    if (!there(him.ped)) return;
    put(found ? spot : from), g_until = g_now + mix(90, 180, late());
    say(found ? "he is before them on the road, %.0f m" : "no place before them: he stays %.0f m behind", him.dist);
}

void chase(bool barred) {
    static float behind, patience = 20;
    if (!him.ghost) him.at = up(where(him.ped), -him.root);
    watch();
    if (stir()) return;
    const Vector3 to = ahead(heading(him.at, me.at));
    const float away = me.way.x * to.x + me.way.y * to.y;  // how fast they leave him behind, m/s
    const float over = me.at.z - 1 - him.at.z;             // and how much higher they are
    const bool driving = me.car.valid() && me.speed > 6, idle = g_now < g_idle && him.dist > 22;
    behind = driving && !him.seen && him.dist > 150 && !barred && !idle ? behind + g_dt : 0;
    if (behind > patience) return behind = 0, patience = rnd(14, 28), overtake();
    if (g_now > g_until && !him.seen && him.dist > 25 && !g_hurt && g_now > g_rage) {  // enough for now: he stands there for a while
        g_idle = g_now + .4f * relief(), g_until = 1e9;
        say("he has a rest of %.0f s, %.0f m away", g_idle - g_now, him.dist);
    }
    if (g_until == 1e9 && g_now > g_idle && !him.seen && him.dist > 25 && !barred) return wait(0), void(him.away = true);  // and then he comes another way
    if (g_set.on[kHeli] && me.heli && me.high > 1.2f && me.high < 14 && him.dist < 10 && g_now > g_rest) return pullDown();

    if (const Hit hit = struck(); hit != kMissed) {
        static double spared;
        if (!g_hurt && g_now > g_rage && g_now > spared && g_now > g_burns) {
            const bool hat = hit == kHeadShot && g_set.on[kHat] && !him.bare && costume() == kPlain, arm = hit == kArmShot && g_set.on[kArm] && !him.light;
            if (hat || arm) return spared = g_now + 22, umbrella(false), hat ? hatOff() : dropSack();
        }
        wound();
    }
    if (g_hurt && g_now > g_hurt) {
        say("he comes for them now, from %.0f m", him.dist);
        g_hurt = 0, g_rest = g_now + 1, g_rage = g_rest + 12, g_tired = g_rage + 5, g_until = std::max(g_until, g_rage);  // he screams, he runs, and then he has to walk
        play(kVoice, "rage", std::clamp(1.2f - him.dist / 90, .4f, 1.f));
    }
    const bool hurt = g_hurt > 0, rage = g_now < g_rage;
    if (g_five && g_cops && g_now < g_fiveUntil && !hurt && flat(where(g_cop), him.at) < 35) return fling(g_cop);  // first the police
    if (!hurt && !rage && !driving && him.seen && him.dist < 60 && g_now > g_photoAt && photo()) return poses();
    if (!barred && !hurt && !rage && !me.indoors && him.seen && g_now > g_hurlAt && g_now > g_rest) {
        if (g_set.on[kHurl] && ((him.dist > 18 && him.dist < 90) || over > 3) && hurl()) return over > 3 ? void(g_hurlAt = g_now + rnd(7, 11)) : void();
        if (g_set.on[kDoor] && !me.car.valid() && him.dist > 8 && him.dist < 28 && door()) return;
    }
    if (!barred && !hurt && g_now > g_rest && std::fabs(over) < 3) {
        if (!me.car.valid() && him.dist < 1.6f && std::fabs(over) < 2) return sack(rage ? "run down" : "on foot");
        if (me.car.valid()) {
            const Vector3 c = where(me.car), nose = ahead(ENTITY::GET_ENTITY_HEADING(me.car));
            const float d = std::min(him.dist, flat(him.at, c)), front = ((him.at.x - c.x) * nose.x + (him.at.y - c.y) * nose.y) / std::max(.1f, flat(him.at, c));
            if (d < 6.5f && g_tosses < 2 && !me.bike && !me.big && !me.heli) {
                if (g_set.on[kBumper] && g_dice < .38f && me.speed < 5 && front < -.35f) return g_dice = rnd(.4f, 1), bumper();
                if (g_set.on[kRoof] && g_dice > .42f && me.speed > 9) return g_dice = rnd(0, .4f), roofRide();
            }
            const bool lifts = g_tosses < 2 && (g_set.on[kBus] || !me.big);
            if (d < (me.speed > 12 ? 2.4f : me.big ? 4.6f : 3.3f)) return lifts ? toss() : sack("pulled out of the car");
        }
    }

    float want = std::clamp(away + (him.seen ? mix(1.4f, 2.6f, late()) : mix(1.9f, 3.6f, late())), 1.9f, 6.f), least = .35f;
    bool low = false;
    const bool stays = g_menuOpen || (barred && him.dist < (me.adrift ? him.behind ? 115 : 170 : him.gait ? 45 : 60));
    if (stays || idle || g_now < g_rest || (driving && away < 0)) want = 0;  // a car that comes at him he waits for
    else if (hurt) want = g_now < g_hurtFrom + .8 ? 0 : .9f;
    else if (rage) want = 10.5f, least = .7f, low = g_set.on[kCrawl];
    else if (g_hurry) want = 6.8f;
    else if (g_now < g_tired) want = 1.9f;
    else if (him.dist < 14 || g_burst) {
        if (!g_burst) say("he runs at them"), g_burst = g_now + 7;
        want = 6.8f;
        if (g_now > g_burst) g_burst = 0, g_tired = g_now + 5;
    } else if (g_set.on[kPlaces] && inSwamp()) want = std::max(want, 2.6f), low = true;  // through the reeds
    const bool dry = g_set.on[kUmbrella] && !low && !hurt && !driving && want < 4 && raining();
    umbrella(dry);
    pant(want > 6.5f && him.dist < 45);
    if (hurt || rage || (want > 6.5f && him.dist < 45)) g_whistleLoud = g_bonesLoud = 0;  // not a sound
    else {
        if (g_now > g_whistleAt) whistle(him.dist);
        if (g_now > g_bonesAt && !playing(kBonesL)) {
            if (him.dist < 28 && !low) bones(mix(.7f, .15f, him.dist / 28));
            g_bonesAt = g_now + rnd(2, 5);
        }
        if (!him.seen && (him.dist < 9 || (me.indoors && him.dist < 20)) && g_now > g_breathAt) {
            if (g_set.on[kSpanish] && rnd(0, 1) < .65f) whisper(me.indoors && him.dist > 9 ? 3 : 0);
            else play(kVoice, "breath", .5f);
            g_breathAt = g_now + 18;
        }
    }
    him.tilt = std::clamp(him.tilt + (him.faced && !hurt && !rage && !dry ? 8 : -60) * g_dt, 0.f, 30.f);
    g_pose = hurt ? g_now < g_hurtFrom + .3 ? &pose::Stagger : &pose::Wounded : rage && g_now < g_rest ? &pose::Roar : g_now < g_puzzled ? g_now < g_puzzled - 2 ? &pose::Scratch : &pose::Shrug
             : dry ? &pose::Hold : want > 6 && him.dist < 6 && !low ? &pose::Reach : nullptr;
    him.lean = hurt && want > 0 ? 7 * std::sin(static_cast<float>(g_now) * 4.2f) : 0;  // he limps
    feel(std::clamp((him.faced ? .95f : him.seen ? .75f : .55f) * (1.1f - him.dist / 50), rage ? .4f : 0.f, 1.f));
    come(want, least, low);
}

void hunt() {
    static double sat, seatAt;
    if (him.ped.valid() && !there(him.ped)) {
        const Vector3 at = him.at;
        const float size = him.kind == 1 ? 10.f : him.kind == 2 ? .27f : 1.f;
        const bool about = him.shown && !him.seat.valid();
        say("the game took him away: he comes back");
        remove();
        if (about && g_mode == Mode::Hunt && make(size)) put(at), haunt(3);
        else wait(5);
    }
    const bool barred = dogNear() || me.adrift || g_menuOpen;  // a dog is with them, or they are in the air or on the water, or read the menu
    turn(kWhistleL, g_whistleFrom, g_whistleLoud, .2f);
    if (him.shown) turn(kBonesL, heading(me.at, him.at), g_bonesLoud, .05f);
    if (me.car.valid() && me.entered != sat && (g_mode == Mode::Wait || (g_kind == kUsual && !him.seen && him.dist > 40))) {  // they have just got in
        sat = me.entered;
        if (g_set.on[kBack] && g_now > seatAt && g_want == kAnyone && rnd(0, 1) < .4f && backSeat()) return void(seatAt = g_now + 240);
    }
    if (g_mode == Mode::Hunt) {
        if (g_kind == kSmall) return miniHunt();
        if (g_kind == kTall) return giantHunt();
        if (g_kind == kJuggler) return g_kind = kUsual, juggle();
        if (g_kind == kBowler) return g_kind = kUsual, bowl();
        return chase(barred);
    }
    feel(0);
    if (barred && g_next < g_now + 5 && g_want == kAnyone) whistle(100), g_next = g_now + rnd(40, 70);  // far off, now and then
    if ((!barred || g_want != kAnyone) && g_now > g_next) appear();
}

// ---- The script and the keys ----

void key(DWORD vk, WORD, BYTE, BOOL, BOOL alt, BOOL wasDown, BOOL isUp) {
    const int k = static_cast<int>(vk);
    if (isUp) return;
    if (g_menuOpen)
        for (const auto& m : kMenuKeys)
            if ((k == m.vk || k == m.pad) && (!wasDown || m.bit < kEnterKey)) g_menuKeys |= m.bit;
    if (wasDown) return;
    if (k == 'E' || k == 0xC3) g_presses++;  // VK_GAMEPAD_A
    if (g_be && !g_menuOpen)
        for (const auto& d : kDeeds)
            if (k == d.vk || k == d.pad) g_deeds |= d.deed, g_byPad = k == d.pad;
    if (g_set.menu && k == g_set.menu && !alt) g_menuKeys |= kToggle;
    if (g_set.key && k == g_set.key) g_press = GetAsyncKeyState(VK_SHIFT) < 0 ? 2 : 1;
}

// May he hunt now? Not in a cutscene, a menu, or while the player is dead; in a mission only when they called him.
bool mayHunt(bool called) {
    static double since, longest = 60;
    const uint32_t state = busy();
    const bool runs = mission();
    if (!state && (!runs || called || g_summoned)) return since = 0, true;
    if (called) g_want = kAnyone, showNotification(tr("El Silbón: not now", "El Silbón: most nem lehet")), say("called, but the player is not free: state %x", state);
    if (!since) since = g_now, longest = 60;
    if (g_now > since + longest) longest *= 4, say("not free for %.0f s: state %x%s", g_now - since, state, runs ? ", a mission" : "");
    if (g_mode != Mode::Away && g_now > since + .5) {  // a hitch of the game is no reason to go
        say("he has to wait: %s, state %x", state ? "the player is not free" : "a mission runs", state);
        if (!state && him.seen) blink(hide);
        leave();
    }
    if (g_tonight) g_tonight = std::max(g_tonight, g_now + 12);
    return false;
}

// ViceMenu opens with F4 too. Where both are there and want the same key, this one takes F6.
void ownKey() {
    HMODULE other = GetModuleHandleW(L"ViceMenu.asi");
    if (!other || g_set.menu != VK_F4) return;
    wchar_t path[4096];
    const DWORD n = GetModuleFileNameW(other, path, 4096);
    std::wstring ini(path, n);
    ini = ini.substr(0, ini.find_last_of(L'\\') + 1) + L"ViceMenu.ini";
    wchar_t open[32];
    GetPrivateProfileStringW(L"keys", L"open", L"F4", open, 32, ini.c_str());
    if (_wcsicmp(open, L"F4") && _wcsicmp(open, L"0x73")) return;
    g_set.menu = VK_F6;
    say("ViceMenu opens with F4: this menu takes F6");
    showNotification(tr("El Silbón: his menu opens with F6 (F4 is ViceMenu's)", "El Silbón: a menüje az F6 (az F4 a ViceMenüé)"));
}

void script() {
    g_set.read();
    say("the hunt " EL_VERSION " with ViceHook %06x: from %d to %d, key %d, menu %d", getHookVersion(), g_set.from, g_set.to, g_set.key, g_set.menu);
    if (!g_ray || !g_screen || !g_state || !g_near || !g_down) {
        say("ViceHook is too old: 0.32.0 or newer is needed");
        showNotification(tr("El Silbón needs ViceHook 0.32.0 or newer", "El Silbónhoz a ViceHook 0.32.0 vagy újabb kell"));
        for (;;) WAIT(1000);
    }
    while (g_state(nullptr) & (VH_STATE_NOT_READY | VH_STATE_LOADING)) WAIT(250);
    WAIT(3000);
    if (HMODULE dll = GetModuleHandleW(L"ElSilbon.dll")) {
        g_figure = reinterpret_cast<int (*)()>(GetProcAddress(dll, "ElSilbon_Figure"));
        g_went = reinterpret_cast<void (*)(int)>(GetProcAddress(dll, "ElSilbon_Went"));
        g_report = reinterpret_cast<int (*)(const char*)>(GetProcAddress(dll, "ElSilbon_Report"));
    }
    if (!g_went) g_figure = nullptr;
    if (g_figure && g_figure() == 1) g_went(1);
    say("the world runs, his figure is %s", g_figure && g_figure() == 1 ? "in the game" : "not in the game: a stand-in will come");
    makePictures(), makeBlood(), machine(), ended();
    startHushTimer();
    ownKey();
    phoneScreenOpen(), phoneFocusedApp();  // from the first call on ViceHook watches the phone
    eventSubscribe(g_module, "phone_select", phoneSelect, nullptr);
    if (g_set.share < 0 && g_set.menu && canShare()) {  // once
        const std::string key = g_set.menu >= VK_F1 && g_set.menu <= VK_F12 ? " (F" + std::to_string(g_set.menu - VK_F1 + 1) + ")" : "";
        tell((tr("In his menu", "A menüjében") + key + tr(" you can agree to send performance data to the mod's maker. Until you do, nothing is sent.", " engedélyezheted, hogy a mod teljesítményadatokat küldjön a készítőjének. Amíg nem engeded, semmit sem küld.")).c_str());
        g_set.share = 0, g_set.write();
    }
    double ask = 0, sand = 0, nextBeach = 0, nextFive = 0;
    int stars = 0;
    for (;;) {
        frame();
        seePlayer();
        soft();
        const int press = g_press.exchange(0);
        if (press == 3) {
            be();
            continue;
        }
        if (press == 1 && g_want != kAnyone && me.adrift && !me.heli) {
            g_want = kAnyone, say("called, but there is no ground for him");
            showNotification(tr("El Silbón: not here, on the water or in the air", "El Silbón: ide, a vízre vagy a levegőbe nem jön"));
            continue;
        }
        if (!mayHunt(press == 1)) continue;
        const bool night = isNight();
        if (g_now > ask) ask = g_now + .5, stars = g_set.on[kFive] ? PLAYER::GET_PLAYER_WANTED_LEVEL(me.ped) : 0;
        const bool five = stars >= 5 && g_now > nextFive;
        if (g_mode == Mode::Away) {
            if (!night) g_tonight = 0;
            else if (!g_tonight) g_tonight = g_now + rnd(8, 35);
            if (press == 1 || five || (night && g_now > g_tonight)) begin(press == 1);
            else if (night || !g_set.on[kBeach] || me.car.valid() || CLOCK::GET_CLOCK_HOURS() < 9 || CLOCK::GET_CLOCK_HOURS() > 17 || !atBeach()) sand = 0;
            else if (!sand) sand = g_now;
            else if (g_now > sand + 15 && g_now > nextBeach) beach(false), nextBeach = g_now + 45, sand = 0;
            if (g_mode == Mode::Away) continue;
        }
        if (five) {
            nextFive = g_now + 420, g_five = true, g_fiveUntil = g_now + 40, g_next = std::min(g_next, g_now);
            say("five stars");
            showNotification(tr("Five stars? El Silbón wants to see that too.", "Öt csillag? Ezt El Silbón is látni akarja."));
        }
        if (!night && !g_summoned && (!g_five || (stars < 5 && g_now > g_fiveUntil))) {
            dawn();
            continue;
        }
        if (press == 2) {
            say("sent away by the key");
            watch(), vanish(), leave();
            g_tonight = g_now + 180;
            continue;
        }
        if (press == 1) {
            if (g_want != kAnyone && g_mode == Mode::Hunt) watch(), vanish(), wait(0);  // he is here already, but they want him otherwise
            g_summoned = true, g_hurry = g_want == kAnyone, g_next = std::min(g_next, g_now);
        }
        hunt();
    }
}

// Before ViceHook reloads its plugins: the game as it was
void unload() {
    camera(false);
    if (g_held) hold(false);
    if (g_be) dropIt();
    if (g_soft) ENTITY::SET_ENTITY_INVINCIBLE(me.ped, FALSE);
    g_air.clear();
    tidy(true);
    remove();
    endHushTimer();
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        wchar_t path[4096];
        const DWORD n = GetModuleFileNameW(module, path, 4096);
        g_home.assign(path, n);
        g_home.erase(g_home.find_last_of(L'\\') + 1);
        g_home += L"ElSilbon\\";
        scriptRegister(module, script);
        scriptRegisterAdditionalThread(module, keepPainting);
        scriptRegisterAdditionalThread(module, makeTwins);
        keyboardHandlerRegister(key);
        unloadHandlerRegister(module, unload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(key);
        scriptUnregister(module);
    }
    return TRUE;
}
