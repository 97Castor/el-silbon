// What the hunt needs around the game: points, the log, the settings, a clock that stops with the game, sound, picture.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "natives.h"

constexpr float kPi = 3.14159265f;

inline Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x, v.y = y, v.z = z;
    return v;
}
inline Vector3 up(Vector3 v, float h) { return vec(v.x, v.y, v.z + h); }
inline float flat(Vector3 a, Vector3 b) { return std::hypot(a.x - b.x, a.y - b.y); }
inline float dist(Vector3 a, Vector3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
// Headings are radians: 0 is north, +y, and they turn left.
inline Vector3 ahead(float heading) { return vec(-std::sin(heading), std::cos(heading), 0); }
inline float heading(Vector3 from, Vector3 to) { return std::atan2(from.x - to.x, to.y - from.y); }

constexpr uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) h += static_cast<uint8_t>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11, h += h << 15;
    return h;
}

// A function newer than the ViceHook.lib this links to: null when the player's ViceHook is too old for it.
template <class F>
F* newer(const char* name) {
    return reinterpret_cast<F*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), name));
}
inline auto* const g_ray = newer<decltype(::raycast)>("raycast");
inline auto* const g_screen = newer<decltype(::worldToScreen)>("worldToScreen");
inline auto* const g_state = newer<decltype(::gameState)>("gameState");
inline auto* const g_near = newer<decltype(::worldGetNear)>("worldGetNear");
inline auto* const g_down = newer<decltype(::keyIsDown)>("keyIsDown");

inline std::wstring g_home;  // the ElSilbon folder beside the plugin, with a \ at its end

// Adds a line to ElSilbon\log.txt, the log of ElSilbon.dll too.
template <class... A>
void say(const char* format, A... a) {
    char text[400], line[460];
    snprintf(text, sizeof(text), format, a...);
    SYSTEMTIME t;
    GetLocalTime(&t);
    const int n = snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d  %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, text);
    HANDLE f = CreateFileW((g_home + L"log.txt").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD done;
    WriteFile(f, line, static_cast<DWORD>(n), &done, nullptr);
    CloseHandle(f);
}

inline const char* tr(const char* english, const char* hungarian) {
    static const bool hu = GetUserDefaultUILanguage() == 0x040E;
    return hu ? hungarian : english;
}

// What he can do, each with a switch in the menu and in settings.ini, section [Tricks]
enum Trick { kHurl, kGator, kDoor, kTwirl, kBus, kHeli, kBumper, kRoof, kBack, kThief, kAlarm, kPolice, kFive, kPeople, kCrawl, kHat, kArm, kFire, kGrenade,
             kEscape, kHole, kWhere, kMini, kGiant, kBicycle, kGolf, kUmbrella, kPhoto, kJuggle, kBowl, kBeach, kSpanish, kAbove, kPlaces, kHoliday, kTricks };
inline constexpr struct { const wchar_t* key; const char *en, *hu; } kTrick[kTricks] = {
    {L"hurl", "Throws cars at you from afar", "Messziről kocsit dob utánad"},
    {L"alligator", "Sometimes throws a live alligator", "Néha élő aligátort dob"},
    {L"door", "Tears a car door off and throws it", "Letépi az ajtót, és hozzád vágja"},
    {L"bike_twirl", "Swings your bike round his head", "Megpörgeti a motorodat"},
    {L"bus", "Lifts buses and trucks too", "A buszt is felemeli"},
    {L"helicopter", "Pulls your helicopter down", "Visszarántja a helikoptert"},
    {L"bumper", "Holds your car by the bumper", "Megfogja hátul a lökhárítót"},
    {L"car_roof", "Jumps on the roof of your car", "Felugrik a kocsid tetejére"},
    {L"back_seat", "Sits on your back seat", "Hátul ül a kocsidban"},
    {L"car_thief", "Steals a car and drives after you", "Kocsit lop, és azzal üldöz"},
    {L"alarms", "Car alarms go off near him", "Riasztók szólnak, amerre jár"},
    {L"police", "The police shoot at him", "A rendőrök lőnek rá"},
    {L"five_stars", "Comes when you have five stars", "Öt csillagnál ő is megjön"},
    {L"people", "People run from him", "Az emberek menekülnek előle"},
    {L"all_fours", "Runs on all fours in his rage", "Négykézláb rohan, ha begurul"},
    {L"hat", "A shot in the head: his hat flies off", "Fejlövésnél lerepül a kalapja"},
    {L"sack_drop", "A shot in the arm: he drops the sack", "Karlövésnél elejti a zsákot"},
    {L"fire", "He can burn", "Meg lehet gyújtani"},
    {L"grenade", "Throws grenades back", "Visszadobja a gránátot"},
    {L"escape", "You can break out of the sack", "Ki lehet szabadulni a zsákból"},
    {L"sack_hole", "You see out through a hole in it", "A zsák lyukán kilátsz"},
    {L"wake_up", "You wake up in odd places", "Fura helyeken ébredsz"},
    {L"mini", "Mini Silbón", "Mini Silbón"},
    {L"giant", "Giant Silbón", "Óriás Silbón"},
    {L"bicycle", "Comes by bicycle", "Biciklivel is jön"},
    {L"golf_cart", "Chases you in a golf cart", "Golfkocsival is üldöz"},
    {L"umbrella", "Opens an umbrella in the rain", "Esernyőt nyit, ha esik"},
    {L"photo", "Poses for your photo", "Pózol, ha lefotózod"},
    {L"juggling", "Juggles with cars", "Kocsikkal zsonglőrködik"},
    {L"bowling", "Bowls with cars", "Kocsival bowlingozik"},
    {L"beach", "Sunbathes by day", "Nappal a strandon napozik"},
    {L"spanish", "Whispers in Spanish", "Spanyolul suttog a füledbe"},
    {L"above", "You hear when he is above you", "Hallod, ha fölötted van"},
    {L"places", "Crawls in the swamp, leaps over roofs", "Mocsárban kúszik, tetőkön ugrál"},
    {L"holidays", "Dresses up for the holidays", "Ünnepekkor beöltözik"},
};

// ElSilbon\settings.ini; without it, or without a line in it, what is here
struct Settings {
    int key = VK_DELETE, menu = VK_F4, from = 21, to = 4;
    float volume = 1, light = 1, height = 0, strength = 1, odds = .2f;  // odds: how many of his visits are the mini's or the giant's
    int costume = 0;  // 0 by the calendar, 1 none, 2 Christmas, 3 Halloween
    int share = -1;  // the performance data: 1 they agreed, 0 not, -1 they have never been told
    bool on[kTricks];
    void read() {
        auto number = [](const wchar_t* name, float otherwise, float least, float most, const wchar_t* section = L"ElSilbon") {
            wchar_t text[32], *end;
            GetPrivateProfileStringW(section, name, L"", text, 32, (g_home + L"settings.ini").c_str());
            const float v = std::wcstof(text, &end);
            return end == text || !std::isfinite(v) ? otherwise : std::clamp(v, least, most);
        };
        menu = static_cast<int>(number(L"menu", VK_F4, 0, 254));
        strength = number(L"strength", 100, 30, 300) / 100, odds = number(L"special", 20, 0, 100) / 100;
        costume = static_cast<int>(number(L"costume", 0, 0, 3)), share = static_cast<int>(number(L"performance_data", -1, -1, 1));
        for (int i = 0; i < kTricks; i++) on[i] = number(kTrick[i].key, 1, 0, 1, L"Tricks") > 0;
        key = static_cast<int>(number(L"key", VK_DELETE, 0, 254));
        from = static_cast<int>(number(L"from", 21, 0, 23)), to = static_cast<int>(number(L"to", 4, 0, 23));
        volume = number(L"volume", 100, 0, 100) / 100, light = number(L"light", 100, 0, 1000) / 100, height = number(L"height", 0, -100, 100) / 100;
    }
    void write() const {  // what the menu can change
        auto put = [](const wchar_t* name, float v, const wchar_t* section = L"ElSilbon") {
            WritePrivateProfileStringW(section, name, std::to_wstring(std::lround(v)).c_str(), (g_home + L"settings.ini").c_str());
        };
        put(L"from", static_cast<float>(from)), put(L"to", static_cast<float>(to)), put(L"volume", volume * 100), put(L"light", light * 100);
        put(L"strength", strength * 100), put(L"special", odds * 100), put(L"costume", static_cast<float>(costume));
        if (share >= 0) put(L"performance_data", static_cast<float>(share));
        for (int i = 0; i < kTricks; i++) put(kTrick[i].key, on[i], L"Tricks");
    }
};
inline Settings g_set;

inline float rnd(float a, float b) {
    static std::mt19937 r(static_cast<unsigned>(GetTickCount64()));
    return std::uniform_real_distribution<float>(a, b)(r);
}

inline double seconds() {
    static LARGE_INTEGER rate;
    LARGE_INTEGER now;
    if (!rate.QuadPart) QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / static_cast<double>(rate.QuadPart);
}
inline double g_now;  // seconds the game has run: the clock of the whole hunt stands while the game does
inline float g_dt;    // the last frame's part of it

// ---- Sound. Every sound has a channel, and a new one there takes the old one's place. ----

enum Channel { kWhistleL, kWhistleR, kBonesL, kBonesR, kRushL, kRushR, kStare, kVoice, kSack, kSpeakL, kSpeakR, kLoop, kGoing };

struct Sound {
    int channel, id;
    float volume, want, rate;
};
inline std::vector<Sound> g_sounds;
inline std::mutex g_soundLock;
inline ULONGLONG g_lastFrame;

inline bool playing(int channel) {
    return std::any_of(g_sounds.begin(), g_sounds.end(), [&](const Sound& s) { return s.channel == channel; });
}

inline void fade(int channel, float want, float seconds) {
    std::lock_guard<std::mutex> lock(g_soundLock);
    for (Sound& s : g_sounds)
        if (s.channel == channel && s.want != want) s.want = want, s.rate = std::fabs(want - s.volume) / seconds;
}

inline void quiet(float seconds, bool voiceToo = true) {
    for (int c = 0; c < kGoing; c++)
        if (c != kVoice || voiceToo) fade(c, 0, seconds);
}

inline void play(Channel channel, const std::string& name, float volume, bool loop = false) {
    fade(channel, 0, .08f);
    const std::wstring path = g_home + L"sounds\\" + std::wstring(name.begin(), name.end()) + (name[0] == 'w' || !name.rfind("beat", 0) ? L".mp3" : L".wav");  // whistles and the bones that go with them
    const int id = audioPlay(path.c_str(), volume * g_set.volume, loop);
    char why[200] = "";
    if (!id) return audioError(why, sizeof(why)), say("no sound %s: %s", name.c_str(), why);
    std::lock_guard<std::mutex> lock(g_soundLock);
    for (Sound& s : g_sounds)
        if (s.channel == channel) s.channel = kGoing;
    g_sounds.push_back({channel, id, volume, volume, 0});
}

// Once, from a place in the world
inline void playAt(const std::string& name, Vector3 at, float range, float loud = 1) {
    if (!audioPlayAt((g_home + L"sounds\\" + std::wstring(name.begin(), name.end()) + L".wav").c_str(), at, range, std::min(1.f, loud) * g_set.volume, FALSE)) say("no sound %s", name.c_str());
}

inline void runSounds() {
    std::lock_guard<std::mutex> lock(g_soundLock);
    g_lastFrame = GetTickCount64();
    for (Sound& s : g_sounds) {
        s.volume = s.volume < s.want ? std::min(s.want, s.volume + s.rate * g_dt) : std::max(s.want, s.volume - s.rate * g_dt);
        audioVolume(s.id, s.volume * g_set.volume);
        if (audioPlaying(s.id) <= 0 || (s.volume <= 0 && s.want <= 0)) audioStop(s.id), s.id = 0;
    }
    g_sounds.erase(std::remove_if(g_sounds.begin(), g_sounds.end(), [](const Sound& s) { return !s.id; }), g_sounds.end());
}

// No script runs while the pause menu is up, and ViceHook's sounds go on: this timer makes them silent there.
inline PTP_TIMER g_hushTimer;
inline void CALLBACK hushInPause(PTP_CALLBACK_INSTANCE, void*, PTP_TIMER) {
    std::lock_guard<std::mutex> lock(g_soundLock);
    if (g_lastFrame && GetTickCount64() - g_lastFrame > 400)
        for (const Sound& s : g_sounds) audioVolume(s.id, 0);
}
inline void startHushTimer() {
    if (!(g_hushTimer = CreateThreadpoolTimer(hushInPause, nullptr, nullptr))) return;
    FILETIME soon{};
    SetThreadpoolTimer(g_hushTimer, &soon, 150, 50);
}
inline void endHushTimer() {
    if (!g_hushTimer) return;
    SetThreadpoolTimer(g_hushTimer, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(g_hushTimer, TRUE);
    CloseThreadpoolTimer(g_hushTimer);
    g_hushTimer = nullptr;
}

// ---- Picture: black over everything, the dark that closes in while he stares, and his face ----

inline float g_black, g_fear, g_face;  // 0 to 1
inline float g_inside, g_sway;         // how much of the sack's inside is seen, and how it swings
inline float g_tear = -1, g_tearLeft;  // how far the sack is torn, -1 when nobody tears at it, and how much of the time is left
inline double g_painted;                // when runPicture last ran
inline float g_life = -1;              // what is left of the giant, -1 when he is not here
inline float g_away = -1;              // metres to him, -1 when he is not about
inline int g_edges = -1, g_grain[4], g_faceId = -1, g_cloth = -1;

inline void makePictures() {
    constexpr int W = 256, H = 144;
    std::vector<uint32_t> p(W * H);
    for (int i = 0; i < W * H; i++) {
        const float x = (i % W + .5f) / W * 2 - 1, y = (i / W + .5f) / H * 2 - 1;
        const float d = std::clamp((std::sqrt(x * x * .8f + y * y * .9f) - .38f) / .82f, 0.f, 1.f);
        p[i] = static_cast<uint32_t>(255 * d * d * (3 - 2 * d) + rnd(0, 1)) << 24;  // the noise keeps the edges from banding
    }
    g_edges = createTextureFromPixels(p.data(), W, H);
    for (int& g : g_grain) {
        std::vector<uint32_t> n(480 * 270);
        for (uint32_t& c : n) {
            const uint32_t v = static_cast<uint32_t>(rnd(0, 110));  // as strong as it is bright
            c = v << 24 | v << 16 | v << 8 | v;
        }
        g = createTextureFromPixels(n.data(), 480, 270);
    }
    constexpr int U = 640, V = 360;  // burlap, seen from inside, with a ragged hole in it
    std::vector<uint32_t> c(U * V);
    float rag[64];
    for (float& r : rag) r = rnd(.80f, 1.12f);
    for (int i = 0; i < U * V; i++) {
        const float x = (i % U + .5f) / U * 2 - 1, y = (i / U + .5f) / V * 2 - 1, turn = (std::atan2(y, x) / kPi + 1) * 32;
        const float edge = mix(rag[static_cast<int>(turn) % 64], rag[(static_cast<int>(turn) + 1) % 64], turn - std::floor(turn));
        const float d = std::sqrt(x * x * 3.4f + y * y * 2.1f) / edge;  // 1 at the rim of the hole
        const float weave = .55f + .25f * std::sin(i % U * 1.05f + .5f * std::sin(i / U * .11f)) * std::sin(i / U * 1.05f + .5f * std::sin(i % U * .09f)) + rnd(-.12f, .12f);
        const float lit = weave * std::clamp(1.35f - d * .42f, .10f, 1.f) * .5f, solid = std::clamp((d - .92f) * 9, 0.f, 1.f);
        const auto part = [&](float v) { return static_cast<uint32_t>(std::clamp(v * lit, 0.f, 255.f)); };
        c[i] = static_cast<uint32_t>(255 * solid) << 24 | part(176) << 16 | part(138) << 8 | part(86);
    }
    g_cloth = createTextureFromPixels(c.data(), U, V);
    std::string face;
    const std::wstring path = g_home + L"face.jpg";
    face.resize(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr)));
    WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, face.data(), static_cast<int>(face.size()), nullptr, nullptr);
    g_faceId = createTexture(face.c_str());
}

inline void runPicture() {
    g_painted = seconds();
    if (g_fear > .01f && g_edges >= 0) drawImage(g_edges, 0, 0, 1, 1, g_fear * .95f);
    const int grain = g_grain[static_cast<int>(rnd(0, 3.99f))];
    if (g_fear > .05f && grain >= 0) drawImage(grain, 0, 0, 1, 1, g_fear * .3f);
    if (g_inside > 0 && g_cloth >= 0) drawImage(g_cloth, -.14f + .02f * std::sin(g_sway), -.14f + .025f * std::sin(g_sway * 2 + .6f), 1.28f, 1.28f, g_inside);
    if (g_life >= 0) {
        drawRect(.3f, .045f, .4f, .012f, 0x00000090), drawRect(.302f, .048f, .396f * std::min(1.f, g_life), .006f, 0xB43020E0);
        drawTextFont(tr("GIANT SILBÓN", "ÓRIÁS SILBÓN"), .5f, .012f, .026f, 0xE8DCC0E8, 1, 2);
    }
    if (g_away >= 0) {  // the nearer the redder
        char text[60];
        g_away < 1000 ? snprintf(text, sizeof(text), "EL SILBÓN   %.0f m", g_away) : snprintf(text, sizeof(text), "EL SILBÓN   %.1f km", g_away / 1000);
        const float close = std::clamp((70 - g_away) / 60, 0.f, 1.f);
        const auto part = [&](float cold, float hot) { return static_cast<uint32_t>(mix(cold, hot, close)); };
        drawTextFont(text, .5f, g_life >= 0 ? .066f : .014f, .026f, part(232, 235) << 24 | part(224, 60) << 16 | part(206, 40) << 8 | 235, 1, 2);
    }
    if (g_black > 0) drawRect(0, 0, 1, 1, static_cast<uint32_t>(std::min(g_black, 1.f) * 255));
    if (g_face > 0 && g_faceId >= 0) drawImage(g_faceId, -.5f * g_face, -.5f * g_face, 1 + g_face, 1 + g_face, 1);  // it comes at them
    if (g_tear >= 0) {
        const float beat = .5f + .5f * std::sin(static_cast<float>(g_now) * 22);
        drawTextFont(tr("TEAR THE SACK!   E  /  A", "TÉPD KI A ZSÁKOT!   E  /  A"), .5f, .40f, .05f + .006f * beat, 0xF0E4C8FF, 1, 2);
        drawRect(.32f, .50f, .36f, .030f, 0xFFFFFF30), drawRect(.32f, .50f, .36f * std::min(1.f, g_tear), .030f, 0xC8A060FF), drawRect(.32f, .537f, .36f * std::clamp(g_tearLeft, 0.f, 1.f), .005f, 0xB03020FF);
    }
}
