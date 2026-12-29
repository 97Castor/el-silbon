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

// A function newer than the ViceHook.lib this links to: null when the player's ViceHook is too old for it.
template <class F>
F* newer(const char* name) {
    return reinterpret_cast<F*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), name));
}
inline auto* const g_ray = newer<decltype(::raycast)>("raycast");
inline auto* const g_screen = newer<decltype(::worldToScreen)>("worldToScreen");
inline auto* const g_state = newer<decltype(::gameState)>("gameState");
inline auto* const g_near = newer<decltype(::worldGetNear)>("worldGetNear");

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

// ElSilbon\settings.ini; without it, or without a line in it, what is here
struct Settings {
    int key = VK_DELETE, from = 21, to = 4;
    float volume = 1, light = 1, height = 0;
    void read() {
        auto number = [](const wchar_t* name, float otherwise, float least, float most) {
            wchar_t text[32], *end;
            GetPrivateProfileStringW(L"ElSilbon", name, L"", text, 32, (g_home + L"settings.ini").c_str());
            const float v = std::wcstof(text, &end);
            return end == text || !std::isfinite(v) ? otherwise : std::clamp(v, least, most);
        };
        key = static_cast<int>(number(L"key", VK_DELETE, 0, 254));
        from = static_cast<int>(number(L"from", 21, 0, 23)), to = static_cast<int>(number(L"to", 4, 0, 23));
        volume = number(L"volume", 100, 0, 100) / 100, light = number(L"light", 100, 0, 1000) / 100, height = number(L"height", 0, -100, 100) / 100;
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

enum Channel { kWhistleL, kWhistleR, kBonesL, kBonesR, kRushL, kRushR, kStare, kVoice, kSack, kGoing };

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
inline int g_edges = -1, g_grain[4], g_faceId = -1;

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
    std::string face;
    const std::wstring path = g_home + L"face.jpg";
    face.resize(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr)));
    WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, face.data(), static_cast<int>(face.size()), nullptr, nullptr);
    g_faceId = createTexture(face.c_str());
}

inline void runPicture() {
    if (g_fear > .01f && g_edges >= 0) drawImage(g_edges, 0, 0, 1, 1, g_fear * .95f);
    const int grain = g_grain[static_cast<int>(rnd(0, 3.99f))];
    if (g_fear > .05f && grain >= 0) drawImage(grain, 0, 0, 1, 1, g_fear * .3f);
    if (g_black > 0) drawRect(0, 0, 1, 1, static_cast<uint32_t>(std::min(g_black, 1.f) * 255));
    if (g_face > 0 && g_faceId >= 0) drawImage(g_faceId, -.5f * g_face, -.5f * g_face, 1 + g_face, 1 + g_face, 1);  // it comes at them
}
