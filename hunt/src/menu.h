// The menu: be him, call him as they like him, switch his tricks, set how strong he is.
#pragma once
#include "play.h"

namespace {

enum { kUpKey = 1, kDownKey = 2, kLeftKey = 4, kRightKey = 8, kEnterKey = 16, kBackKey = 32, kToggle = 64 };
constexpr struct { int vk, pad, bit; } kMenuKeys[] = {
    {VK_UP, 0xCB, kUpKey}, {VK_DOWN, 0xCC, kDownKey}, {VK_LEFT, 0xCD, kLeftKey}, {VK_RIGHT, 0xCE, kRightKey}, {VK_RETURN, 0xC3, kEnterKey}, {VK_BACK, 0xC4, kBackKey}};  // VK_GAMEPAD_DPAD_*, _A, _B
std::atomic<int> g_menuKeys;

constexpr struct { Kind kind; const char *en, *hu; } kCalls[] = {
    {kUsual, "As always", "Ahogy szokott"},
    {kSmall, "Mini Silbón", "Mini Silbón"},
    {kTall, "Giant Silbón", "Óriás Silbón"},
    {kThrower, "Throwing cars", "Kocsit dobálva"},
    {kRoofs, "Over the roofs", "A tetőkön át"},
    {kDriver, "In a stolen car", "Lopott kocsival"},
    {kPassenger, "On your back seat", "A hátsó ülésen"},
    {kCyclist, "By bicycle", "Biciklivel"},
    {kGolfer, "In a golf cart", "Golfkocsival"},
    {kJuggler, "Juggling with cars", "Kocsikkal zsonglőrködve"},
    {kBowler, "Bowling", "Bowlingozva"},
    {kBather, "Sunbathing", "Napozva"},
};

void menu() {
    enum { kMain, kCall, kSwitch, kValues };
    static int page, at[4], top;
    const int keys = g_menuKeys.exchange(0);
    if (keys & kToggle) {
        g_menuOpen = !g_menuOpen, page = kMain;
        if (!g_menuOpen) g_set.write();
    }
    if (!g_menuOpen) return;
    for (const auto& k : kMenuKeys) blockGameKey(k.vk);
    blockGameInput(VH_BLOCK_PAD_NAV);

    struct Line { std::string text, value; };
    std::vector<Line> lines;
    const char* title = "";
    const auto onOff = [](bool on) { return on ? tr("on", "be") : tr("off", "ki"); };
    const auto percent = [](float v) { return std::to_string(std::lround(v * 100)) + "%"; };
    const auto hour = [](int h) { return std::to_string(h) + ":00"; };
    switch (page) {
    case kMain:
        lines = {{g_be ? tr("Be yourself again", "Légy megint önmagad") : tr("BE EL SILBÓN YOURSELF", "LÉGY TE EL SILBÓN"), ""}, {tr("Call him now", "Hívd ide most"), ">"},{tr("His tricks", "Trükkjei"), ">"}, {tr("Settings", "Beállítások"), ">"}, {tr("Send him away", "Küldd el"), ""}};
        break;
    case kCall:
        title = tr("CALL HIM NOW", "HÍVD IDE MOST");
        for (const auto& c : kCalls) lines.push_back({tr(c.en, c.hu), ""});
        break;
    case kSwitch: {
        title = tr("HIS TRICKS", "TRÜKKJEI");
        lines.push_back({tr("All of them", "Mind"), onOff(std::all_of(g_set.on, g_set.on + kTricks, [](bool on) { return on; }))});
        for (int i = 0; i < kTricks; i++) lines.push_back({tr(kTrick[i].en, kTrick[i].hu), onOff(g_set.on[i])});
        break;
    }
    default:
        title = tr("SETTINGS", "BEÁLLÍTÁSOK");
        const char* const clothes_[] = {tr("by the calendar", "naptár szerint"), tr("none", "nincs"), tr("Christmas", "karácsony"), tr("Halloween", "halloween")};
        lines = {{tr("He comes from", "Mikortól jön"), hour(g_set.from)}, {tr("Until", "Meddig"), hour(g_set.to)}, {tr("How far he throws", "Mekkorát dob"), percent(g_set.strength)},
                 {tr("Mini and giant visits", "Mini és óriás esélye"), percent(g_set.odds)}, {tr("Costume", "Jelmez"), clothes_[g_set.costume]}, {tr("Volume", "Hangerő"), percent(g_set.volume)},
                 {tr("Light on him", "Fény rajta"), percent(g_set.light)}};
    }

    const int n = static_cast<int>(lines.size()), shown = page;  // what is drawn this time, even when a key turns the page
    int& line = at[page];
    if (keys & kUpKey) line = (line + n - 1) % n;
    if (keys & kDownKey) line = (line + 1) % n;
    const int way = (keys & kRightKey ? 1 : 0) - (keys & kLeftKey ? 1 : 0);
    const bool enter = (keys & kEnterKey) != 0;
    if (keys & kBackKey) {
        if (page == kMain) g_menuOpen = false, g_set.write();
        page = kMain;
    } else if (page == kMain && (enter || way > 0)) {
        if (line >= kCall && line <= kValues) page = line;
        else if (enter) g_press = line ? 2 : 3, g_menuOpen = false, g_set.write();
    } else if (page == kCall && enter) {
        if (kCalls[line].kind == kPassenger && !me.car.valid()) showNotification(tr("Get into a car first", "Előbb ülj be egy kocsiba"));
        else g_want = kCalls[line].kind, g_press = 1, g_menuOpen = false, g_set.write();
    } else if (page == kSwitch && (enter || way)) {
        if (line) g_set.on[line - 1] = !g_set.on[line - 1];
        else std::fill_n(g_set.on, static_cast<int>(kTricks), !std::all_of(g_set.on, g_set.on + kTricks, [](bool on) { return on; }));
    } else if (page == kValues && (enter || way)) {
        const int d = way ? way : 1;
        const auto slide = [&](float& v, float step_, float least, float most) { v = std::clamp(v + d * step_, least, most); };
        switch (line) {
        case 0: g_set.from = (g_set.from + 24 + d) % 24; break;
        case 1: g_set.to = (g_set.to + 24 + d) % 24; break;
        case 2: slide(g_set.strength, .1f, .3f, 3); break;
        case 3: slide(g_set.odds, .05f, 0, 1); break;
        case 4: g_set.costume = (g_set.costume + 4 + d) % 4, dress(); break;
        case 5: slide(g_set.volume, .05f, 0, 1); break;
        default: slide(g_set.light, .1f, 0, 3);
        }
    }

    constexpr int kSeen = 16;
    constexpr float x = .022f, y = .075f, w = .262f, h = .0305f, head = .092f;
    const int rows = std::min(n, kSeen);
    top = std::clamp(top, std::max(0, line - kSeen + 1), std::min(line, n - rows));
    drawRect(x, y, w, head + h * rows + .052f, 0x0A0807EC);
    drawRect(x, y + head - .008f, w, .0022f, 0xC8A060FF);
    drawTextFont("EL SILBÓN", x + .012f, y + .012f, .042f, 0xEADFC4FF, 0, 5);
    drawTextFont(shown == kMain ? EL_VERSION : title, x + w - .010f, y + .030f, .020f, 0xC8A060FF, 2, 3);
    for (int i = 0; i < rows; i++) {
        const Line& l = lines[top + i];
        const bool chosen = top + i == line, off = shown == kSwitch && l.value == tr("off", "ki");
        const float ly = y + head + h * i;
        if (chosen) drawRect(x, ly, w, h, 0xC8A06038), drawRect(x, ly, .0022f, h, 0xC8A060FF);
        drawTextFont(l.text.c_str(), x + .012f, ly + .0045f, .0205f, chosen ? 0xFFF6E0FF : off ? 0x8A8172FF : 0xCFC4ACFF, 0, 3);
        const std::string value = chosen && shown == kValues ? "< " + l.value + " >" : l.value;
        if (!value.empty()) drawTextFont(value.c_str(), x + w - .010f, ly + .0045f, .0205f, off ? 0x8A8172FF : 0xC8A060FF, 2, 3);
    }
    if (n > rows) drawRect(x + w - .0022f, y + head + h * rows * top / n, .0022f, h * rows * rows / n, 0xC8A06090);
    drawTextFont(tr("Arrows, Enter    Back: Backspace", "Nyilak, Enter    Vissza: Backspace"), x + .012f, y + head + h * rows + .016f, .017f, 0x9A9080FF, 0, 4);
}

}  // namespace
