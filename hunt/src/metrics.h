// How fast the game runs with him in it, for whoever made him. It is measured always and sent only when the player says yes to it in the
// menu: numbers and the names of the parts of the computer, nothing about them or their files. ElSilbon.dll sends it, to the address in
// ElSilbon\report.txt; that file is in the finished zip and not in this source, and without it there is not even the line in the menu.
#pragma once
#include <intrin.h>

#include <map>

#include "play.h"

namespace {

int (*g_report)(const char*);  // ElSilbon.dll: null asks whether there is an address, else the message of this run, new or written anew

struct Times {
    uint32_t of[1000], frames;         // how many pictures took so many quarters of a millisecond
    double time, longest, ours, most;  // seconds; and this mod's part of a picture in milliseconds: summed up once a second, and the most
    uint32_t asked;
} g_times[3];  // he is not there; he is; the player is him
const char* const kTimes[] = {"nélküle", "ha ott van", "a játékos ő"};

Times& times() { return g_times[g_be ? 2 : him.shown ? 1 : 0]; }
float fps(const Times& t) { return t.time > 0 ? static_cast<float>(t.frames / t.time) : 0; }
float low(const Times& t) {  // one picture in a hundred is slower than this
    uint32_t left = t.frames / 100;
    for (int i = 999; i >= 0; left -= t.of[i--])
        if (t.of[i] > left) return 4000 / (i + .5f);
    return 0;
}
float ours(const Times& t) { return t.asked ? static_cast<float>(t.ours / t.asked) : 0; }

std::string utf8(const wchar_t* s) {
    std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out.c_str();
}
std::string slurp(const std::wstring& path) {
    std::string all;
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return all;
    all.resize(std::min<DWORD>(GetFileSize(f, nullptr), 1 << 20));
    DWORD n = 0;
    if (!ReadFile(f, all.data(), static_cast<DWORD>(all.size()), &n, nullptr)) n = 0;
    return CloseHandle(f), all.resize(n), all;
}

std::string g_machine, g_ended;

// What the computer is, asked once: it takes a moment
void machine() {
    int id[4];
    char name[49] = "", text[200];
    for (int i = 0; i < 3; i++) __cpuid(id, static_cast<int>(0x80000002u + i)), memcpy(name + 16 * i, id, 16);
    std::string cpu = name + strspn(name, " ");
    cpu.resize(cpu.find_last_not_of(' ') + 1);
    std::string cards;
    DISPLAY_DEVICEW d{sizeof(d)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); i++)
        if (const std::string card = utf8(d.DeviceString); cards.find(card) == std::string::npos) cards += (cards.empty() ? "" : ", ") + card;
    MEMORYSTATUSEX m{sizeof(m)};
    GlobalMemoryStatusEx(&m);
    DEVMODEW s{};
    s.dmSize = sizeof(s), EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &s);
    snprintf(text, sizeof(text), "\n%.0f GB RAM\n%lu x %lu, %lu Hz", m.ullTotalPhys / 1073741824., s.dmPelsWidth, s.dmPelsHeight, s.dmDisplayFrequency);
    g_machine = cpu + "\n" + cards + text;
}

// How the last run of the game ended: the trick that was never over, by the log, and the module in ViceHook's crash file, if one is from then
void ended() {
    const std::string log = slurp(g_home + L"log.txt"), start = "  ---- El Silbon ";
    const size_t now = log.rfind(start), was = now && now != std::string::npos ? log.rfind(start, now - 1) : std::string::npos;
    if (was == std::string::npos || was < 19) return;
    std::vector<std::string> open;
    for (size_t at = was; (at = log.find("\n", at)) < now; at++) {
        const std::string line = log.substr(std::min(at + 22, now), log.find('\r', at + 1) - std::min(at + 22, now));
        if (!line.rfind("trick: ", 0)) open.push_back(line.substr(7, 30));
        else if (!line.rfind("trick over: ", 0) && !open.empty()) open.pop_back();
        else if (!line.rfind("the hunt ", 0)) open.clear();  // the plugins were reloaded
    }
    std::string module;
    wchar_t path[4096];
    std::wstring file(path, GetModuleFileNameW(GetModuleHandleW(L"ViceHook.dll"), path, 4096));
    file = file.substr(0, file.find_last_of(L'\\') + 1) + L"ViceHook-crash.txt";
    WIN32_FILE_ATTRIBUTE_DATA a;
    FILETIME here;
    SYSTEMTIME t;
    if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a) && FileTimeToLocalFileTime(&a.ftLastWriteTime, &here) && FileTimeToSystemTime(&here, &t)) {
        char when[40];
        snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        if (log.compare(was - 19, 19, when) <= 0 && log.compare(now - 19, 19, when) >= 0) {
            const std::string text = slurp(file);
            module = "?";
            if (const size_t in = text.find("In module:"); in != std::string::npos) {
                const std::string line = text.substr(in + 10, text.find_first_of("\r\n", in) - in - 10);
                module = line.substr(std::min(line.find_last_of("\\/") + 1, line.size())).substr(0, 80);  // the file's name, not where it is
            }
        }
    }
    if (module.empty() && open.empty()) return void(g_ended = "rendben");
    g_ended = module.empty() ? "nincs hibafájl" : "ÖSSZEOMLÁS: " + module;
    if (!open.empty()) g_ended += ", közben: " + open.front() + (open.size() > 1 ? " / " + open.back() : "");
}

// Every picture, from the second script: the first one waits while a model loads
void measure() {
    static double last, ask;
    const double now = seconds(), took = now - std::exchange(last, now);
    if (!g_painted || took <= 0 || took > .5) return;  // not the pause menu, and not while the game loads
    Times& t = times();
    t.of[std::min(999, static_cast<int>(took * 4000))]++, t.frames++, t.time += took, t.longest = std::max(t.longest, took);
    if (now < ask) return;
    ask = now + 1;
    static int me_ = -1;
    char name[64];
    uint32_t error;
    for (int i = getPluginCount(); me_ < 0 && --i >= 0;)
        if (getPluginInfo(i, name, sizeof(name), &error) > 0 && !_stricmp(name, "ElSilbon.asi")) me_ = i;
    float most = 0;
    if (const float ms = me_ < 0 ? -1.f : getPluginTime(me_, &most); ms >= 0) t.ours += ms, t.asked++, t.most = std::max<double>(t.most, most);
}

std::string quoted(const std::string& s) {  // for JSON
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) >= 32) out += c;
    }
    return out + "\"";
}

std::string report() {  // in Hungarian, whatever the player's Windows speaks: it is for the maker
    char text[300], build[60] = "", layer[60] = "";
    std::string fields, speed, share_, did;
    const auto field = [&](const char* name, const std::string& value, bool beside) {
        fields += (fields.empty() ? "{\"name\":" : ",{\"name\":") + quoted(name) + ",\"value\":" + quoted(value.empty() ? "-" : value) + ",\"inline\":" + (beside ? "true}" : "false}");
    };
    double all = 0;
    for (int i = 0; i < 3; i++) {
        const Times& t = g_times[i];
        all += t.time;
        if (t.frames < 300) continue;
        snprintf(text, sizeof(text), "%s: **%.0f FPS**, 1%% low %.0f, leglassabb %.0f ms (%.0f perc)\n", kTimes[i], fps(t), low(t), t.longest * 1000, t.time / 60), speed += text;
        if (t.asked) snprintf(text, sizeof(text), "%s: %.2f ms, legtöbb %.1f ms\n", kTimes[i], ours(t), t.most), share_ += text;
    }
    std::vector<std::pair<int, std::string>> acts;
    for (const auto& [name, n] : g_acts) acts.push_back({n, name});
    std::sort(acts.rbegin(), acts.rend());
    for (const auto& [n, name] : acts) did += (did.empty() ? "" : ", ") + name + " " + std::to_string(n);
    getGameBuildName(build, sizeof(build)), getLayerName(layer, sizeof(layer));
    if (char* const more = strstr(layer, " (")) *more = 0;  // the rest of it names files
    const uint32_t v = getHookVersion();
    snprintf(text, sizeof(text), "%s\nViceHook %u.%u.%u, %s\nmás modok: %d", *build ? build : "?", v >> 16, v >> 8 & 255, v & 255, *layer ? layer : "?", std::max(0, getPluginCount() - 1));
    field("Sebesség", speed, false);
    field("Ebből a mod ideje képkockánként", share_, false);
    field("Gép", g_machine, true);
    field("Játék", text, true);
    field("Az előző futás vége", g_ended, false);
    field("Trükkök", did.substr(0, 1000), false);
    snprintf(text, sizeof(text), "El Silbón %s, %.0f perc", EL_VERSION, all / 60);
    return "{\"embeds\":[{\"title\":" + quoted(text) + ",\"color\":13148256,\"fields\":[" + fields + "]}],\"allowed_mentions\":{\"parse\":[]}}";
}

bool canShare() { return g_report && g_report(nullptr) == 1; }

// Every five minutes what there is so far, if they agreed to it
void share() {
    static double next;
    if (g_set.share < 1 || g_now < next || g_times[0].time + g_times[1].time + g_times[2].time < 60 || !canShare()) return;
    next = g_now + 300;
    g_report(report().c_str());
}

}  // namespace
