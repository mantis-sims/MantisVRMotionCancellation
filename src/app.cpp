// Mantis VR Motion Cancellation Tool - control app.
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cmath>
namespace Gdiplus { using std::max; using std::min; }
#include <objidl.h>
#include <gdiplus.h>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>
#include "core.h"
#include "input.h"
#include "system.h"
#include "logo.h"
#include "games.h"
#include "more_games.h"
#include "diag.h"
#include "live.h"

using namespace Gdiplus;

static const Color BG(255, 17, 19, 22), SIDE(255, 23, 26, 30), CARD(255, 30, 34, 39), LINE(255, 46, 52, 59),
    INK(255, 236, 239, 242), MUTED(255, 147, 157, 168), GREEN(255, 148, 193, 31), DARK(255, 17, 22, 8),
    AMBER(255, 240, 180, 41), AMBERBG(255, 48, 39, 18), BTN(255, 45, 51, 58), RED(255, 232, 106, 95);
static const int W = 920, H = 620, SIDEW = 210;
static const char* VERSION = "v1.2";
enum Page { HOME, WHEEL, GAMES, TRACKING, LIVE, SETUP, PAGES };

struct Hit { RectF r; std::function<void()> fn; };
static std::vector<Hit> hits;
static HWND win;
static float scale = 1;
static PointF mouse(-1, -1);
static int page = HOME, waiting = -1;  // waiting: the action being assigned
static ULONGLONG waitUntil = 0, flash[input::ACTIONS];
static std::string note;
static input::Controllers pads;
static input::Bindings binds;
static sys::Status status;
static Image* logo = nullptr;
static std::vector<games::Game> library;
static int scrollTop = 0;
static const int ROWS = 6;
static std::vector<games::Game> others;  // non-Steam finds, scanned once per session
static bool othersScanned = false;
static int editing = -1;                 // game whose settings are open
static std::vector<diag::Check> checks;
static std::string update;               // newer release tag, if any
static std::vector<std::pair<float, float>> history;

static std::string dir() { return q3::dataDir() + "\\"; }
static int get(const char* k, int def) { return (int)q3::readFloat(k, (float)def); }
static void redraw() { InvalidateRect(win, nullptr, FALSE); }
static std::wstring wide(const std::string& s) {
    // Steam names are UTF-8; Windows paths are in the system code page.
    UINT cp = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, nullptr, 0) ? CP_UTF8 : CP_ACP;
    int n = MultiByteToWideChar(cp, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n ? n - 1 : 0, 0);
    if (n) MultiByteToWideChar(cp, 0, s.c_str(), -1, &w[0], n);
    return w;
}

// ---------- drawing ----------
static void rounded(GraphicsPath& p, RectF r, float rad) {
    float d = rad * 2;
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
static void box(Graphics& g, RectF r, Color fill, float rad = 10, const Color* border = nullptr) {
    GraphicsPath p;
    rounded(p, r, rad);
    SolidBrush b(fill);
    g.FillPath(&b, &p);
    if (border) { Pen pen(*border, 1.2f); g.DrawPath(&pen, &p); }
}
static void txt(Graphics& g, const std::string& s, RectF r, float size, Color c, bool bold = false, bool centre = false) {
    FontFamily fam(L"Segoe UI");
    Font f(fam.IsAvailable() ? &fam : FontFamily::GenericSansSerif(), size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat fmt;
    if (centre) { fmt.SetAlignment(StringAlignmentCenter); fmt.SetLineAlignment(StringAlignmentCenter); }
    fmt.SetTrimming(StringTrimmingEllipsisWord);
    SolidBrush b(c);
    std::wstring w = wide(s);
    g.DrawString(w.c_str(), -1, &f, r, &fmt, &b);
}
static void button(Graphics& g, RectF r, const std::string& label, std::function<void()> fn, bool primary = false) {
    bool over = r.Contains(mouse);
    Color c = primary ? (over ? Color(255, 170, 218, 45) : GREEN) : (over ? Color(255, 60, 68, 77) : BTN);
    box(g, r, c, 8);
    txt(g, label, r, 13.5f, primary ? DARK : INK, true, true);
    hits.push_back({r, fn});
}
static void toggle(Graphics& g, float x, float y, bool on, std::function<void()> fn) {
    RectF r(x, y, 52, 28);
    box(g, r, on ? GREEN : BTN, 14);
    SolidBrush knob(on ? DARK : MUTED);
    g.FillEllipse(&knob, x + (on ? 27.f : 4.f), y + 4, 20.f, 20.f);
    hits.push_back({r, fn});
}
static void dot(Graphics& g, float x, float y, bool on) {
    SolidBrush b(on ? GREEN : Color(255, 85, 93, 102));
    g.FillEllipse(&b, x, y, 9.f, 9.f);
}
static void flip(const char* key, int def) { q3::writeInt(key, !get(key, def)); }

// ---------- pages ----------
static void home(Graphics& g) {
    float x = SIDEW + 30;
    bool on = get("enabled", 1);
    txt(g, "Home", RectF(x, 24, 400, 36), 24, INK, true);
    box(g, RectF(x, 74, 650, 138), CARD, 14, on ? &GREEN : &LINE);
    txt(g, on ? "Positional tracking DISABLED" : "Positional tracking ENABLED", RectF(x + 24, 92, 500, 30), 21, on ? GREEN : INK, true);
    const int zone = get("dead_cm", 0);
    txt(g, on && zone ? "Deadzone: head movement is tracked within " + std::to_string(zone) + " cm and locked beyond it."
              : on ? "3DoF: your head position is locked. Pitch, roll and yaw stay live."
              : "6DoF: normal headset tracking.", RectF(x + 24, 124, 500, 22), 13.5f, MUTED);
    toggle(g, x + 572, 96, on, [] { flip("enabled", 1); });
    button(g, RectF(x + 24, 160, 150, 36), "Recentre view", [] {
        q3::writeInt("recentre_count", get("recentre_count", 0) + 1);
    });
    txt(g, "Sit in your normal driving position before recentring.", RectF(x + 190, 169, 440, 20), 12.5f, MUTED);

    box(g, RectF(x, 228, 317, 228), CARD, 14);
    txt(g, "Detected", RectF(x + 20, 242, 200, 22), 15, INK, true);
    txt(g, "OpenXR runtime", RectF(x + 20, 274, 200, 18), 12, MUTED);
    txt(g, status.runtime, RectF(x + 20, 292, 280, 22), 14, INK, true);
    const std::pair<const char*, bool> procs[] = {{"Virtual Desktop Streamer", status.vd}, {"SteamVR", status.steamvr}, {"Meta Quest Link", status.meta}};
    for (int i = 0; i < 3; i++) {
        float y = 334 + i * 32.f;
        dot(g, x + 22, y + 5, procs[i].second);
        txt(g, procs[i].first, RectF(x + 40, y, 180, 20), 13, INK);
        txt(g, procs[i].second ? "Running" : "Not running", RectF(x + 214, y, 100, 20), 12.5f, MUTED);
    }
    float x2 = x + 333;
    box(g, RectF(x2, 228, 317, 228), CARD, 14);
    txt(g, "Components", RectF(x2 + 20, 242, 200, 22), 15, INK, true);
    const std::pair<const char*, bool> comps[] = {{"OpenXR layer", status.layer}, {"SteamVR driver", status.driver}};
    for (int i = 0; i < 2; i++) {
        float y = 278 + i * 32.f;
        dot(g, x2 + 22, y + 5, comps[i].second);
        txt(g, comps[i].first, RectF(x2 + 40, y, 180, 20), 13, INK);
        txt(g, comps[i].second ? "Installed" : "Not installed", RectF(x2 + 214, y, 100, 20), 12.5f, MUTED);
    }
    txt(g, "In use now", RectF(x2 + 20, 354, 200, 18), 12, MUTED);
    txt(g, status.active, RectF(x2 + 20, 372, 280, 22), 14, status.inUse ? GREEN : INK, true);
    if (!status.layer)
        button(g, RectF(x2 + 20, 406, 170, 34), "Go to setup", [] { page = SETUP; }, true);
    if (!update.empty()) {
        box(g, RectF(x, 536, 650, 56), AMBERBG, 12, &AMBER);
        txt(g, "Version " + update + " is available", RectF(x + 20, 553, 400, 22), 14, AMBER, true);
        button(g, RectF(x + 486, 547, 144, 34), "Get update", [] {
            ShellExecuteA(win, "open", "https://github.com/mantis-sims/MantisVRMotionCancellation/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
        }, true);
    }
    txt(g, "The right component is chosen automatically when each game starts. Games using the old Oculus SDK are not supported: use their OpenXR or SteamVR mode.",
        RectF(x, 476, 650, 50), 12.5f, MUTED);
}

static void assign(int which) {
    pads.scan();
    for (auto& d : pads.list) d.read();
    if (pads.list.empty()) { note = "No controllers found. Plug in your wheel and try again."; return; }
    waiting = which;
    waitUntil = GetTickCount64() + 10000;
    note.clear();
}
static void controls(Graphics& g) {
    float x = SIDEW + 30;
    txt(g, "Wheel buttons", RectF(x, 24, 400, 36), 24, INK, true);
    box(g, RectF(x, 66, 650, 66), AMBERBG, 12, &AMBER);
    txt(g, "Choose buttons that are NOT already assigned in your game", RectF(x + 18, 74, 610, 22), 14.5f, AMBER, true);
    txt(g, "Your game still receives every press. Check its controls screen, your wheel software and SimHub first.",
        RectF(x + 18, 100, 620, 20), 12, INK);
    static const char* titles[] = {"Tracking on / off", "Recentre view", "Hold to lean", "Seat up", "Seat down", "Seat forward", "Seat back"};
    static const char* subs[] = {"3DoF or 6DoF", "Lock where you are now", "Normal tracking while held", "View up 2 cm",
                                 "View down 2 cm", "View forward 2 cm", "View back 2 cm"};
    for (int i = 0; i < input::ACTIONS; i++) {
        float y = 140 + i * 56.f;
        input::Binding& b = binds.at[i];
        bool lit = GetTickCount64() < flash[i];
        box(g, RectF(x, y, 650, 50), CARD, 10, waiting == i ? &AMBER : lit ? &GREEN : nullptr);
        txt(g, titles[i], RectF(x + 16, y + 7, 170, 20), 13.5f, INK, true);
        txt(g, subs[i], RectF(x + 16, y + 28, 175, 18), 11.5f, MUTED);
        if (waiting == i) {
            int left = (int)((waitUntil - GetTickCount64()) / 1000) + 1;
            txt(g, "Press a button now... " + std::to_string(left), RectF(x + 196, y + 15, 250, 22), 13.5f, AMBER, true);
            button(g, RectF(x + 534, y + 9, 102, 32), "Cancel", [] { waiting = -1; });
            continue;
        }
        if (b.set) {
            bool here = pads.match(b) != nullptr;
            box(g, RectF(x + 196, y + 11, 86, 28), GREEN, 7);
            txt(g, "Button " + std::to_string(b.button + 1), RectF(x + 196, y + 11, 86, 28), 12.5f, DARK, true, true);
            txt(g, b.name, RectF(x + 292, y + 7, 160, 20), 12, INK);
            txt(g, lit ? "Pressed" : here ? "Connected" : "Not connected", RectF(x + 292, y + 28, 160, 18), 11.5f,
                lit ? GREEN : here ? MUTED : RED);
            button(g, RectF(x + 456, y + 9, 70, 32), "Clear", [i] { binds.at[i] = {}; input::save(dir(), binds); });
        } else {
            txt(g, "Not assigned", RectF(x + 196, y + 15, 200, 20), 12.5f, MUTED);
        }
        button(g, RectF(x + 534, y + 9, 102, 32), b.set ? "Change" : "Assign", [i] { assign(i); }, !b.set);
    }
    txt(g, note, RectF(x, 536, 650, 20), 12.5f, AMBER);
    txt(g, "Press an assigned button to test it. D-pads and hat switches can't be assigned.", RectF(x, 560, 480, 36), 12, MUTED);
    button(g, RectF(x + 500, 558, 150, 32), "Rescan", [] { pads.scan(); note = std::to_string(pads.list.size()) + " controller(s) found"; });
}

// ---------- shared controls ----------
static void row(Graphics& g, float y, const char* title, const std::string& sub) {
    float x = SIDEW + 30;
    box(g, RectF(x, y, 650, 52), CARD, 10);
    txt(g, title, RectF(x + 18, y + 7, 450, 20), 13.5f, INK, true);
    txt(g, sub, RectF(x + 18, y + 29, 500, 18), 11.5f, MUTED);
}
static void stepper(Graphics& g, float y, const std::string& shown, std::function<void()> less, std::function<void()> more,
                    float shift = 0) {
    float x = SIDEW + 30 - shift;
    button(g, RectF(x + 492, y + 10, 32, 32), "-", less);
    txt(g, shown, RectF(x + 524, y + 10, 80, 32), 13, INK, true, true);
    button(g, RectF(x + 604, y + 10, 32, 32), "+", more);
}
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void seatRows(Graphics& g, float y, const std::string& section) {
    int up = (int)std::lround(q3::readIn(section, "up", 0) * 100), fwd = -(int)std::lround(q3::readIn(section, "back", 0) * 100);
    auto set = [section](const char* key, int cm) { q3::writeText(section, key, std::to_string(clamp(cm, -30, 30) / 100.0f)); };
    row(g, y, "Seat height", "Raises or lowers your view while locked.");
    stepper(g, y, std::to_string(up) + " cm", [set, up] { set("up", up - 2); }, [set, up] { set("up", up + 2); });
    row(g, y + 58, "Seat forward / back", "Positive is forward.");
    stepper(g, y + 58, std::to_string(fwd) + " cm", [set, fwd] { set("back", -(fwd - 2)); }, [set, fwd] { set("back", -(fwd + 2)); });
}
// Lean zone and deadzone: a switch plus a distance. Switching one on switches the other off.
static void zoneRows(Graphics& g, float y, int lean, int dead, std::function<void(int, int)> set) {
    float x = SIDEW + 30;
    row(g, y, "Lean zone", "Locked inside this distance; lean further and the view follows.");
    toggle(g, x + 578, y + 12, lean > 0, [=] {
        if (lean) set(0, dead);
        else set(get("lean_last", 15), 0);
    });
    row(g, y + 58, "Deadzone", "Tracks inside this distance; the view locks if you go further.");
    toggle(g, x + 578, y + 70, dead > 0, [=] {
        if (dead) set(lean, 0);
        else set(0, get("dead_last", 10));
    });
    auto distance = [&](float at, int cm, int least, int most, int step, std::function<void(int)> change) {
        if (!cm) return;
        stepper(g, at, std::to_string(cm) + " cm", [=] { change(clamp(cm - step, least, most)); },
                [=] { change(clamp(cm + step, least, most)); }, 68);
    };
    distance(y, lean, 10, 40, 5, [=](int v) { q3::writeInt("lean_last", v); set(v, 0); });
    distance(y + 58, dead, 2, 20, 2, [=](int v) { q3::writeInt("dead_last", v); set(0, v); });
}

static void tracking(Graphics& g) {
    float x = SIDEW + 30;
    txt(g, "Tracking", RectF(x, 24, 400, 36), 24, INK, true);
    txt(g, "These apply to every game unless you give a game its own settings.", RectF(x, 62, 650, 20), 12.5f, MUTED);
    float y = 90;
    int strength = get("strength", 100), lean = get("lean_cm", 0), dead = get("dead_cm", 0), delay = get("start_delay_s", 10);
    row(g, y, "Cancelling strength", "How much of your head movement is removed.");
    stepper(g, y, std::to_string(strength) + "%", [=] { q3::writeInt("strength", clamp(strength - 5, 50, 100)); },
            [=] { q3::writeInt("strength", clamp(strength + 5, 50, 100)); });
    zoneRows(g, y + 58, lean, dead, [](int l, int d) { q3::writeInt("lean_cm", l); q3::writeInt("dead_cm", d); });
    y += 116;
    row(g, y += 58, "Natural neck movement", "Allows for your eyes moving as you turn your head. Off = rigid lock.");
    bool neck = q3::readFloat("neck_up_m", 0.075f) > 0;
    toggle(g, x + 578, y + 12, neck, [neck] {
        q3::writeText("settings", "neck_up_m", neck ? "0" : "0.075");
        q3::writeText("settings", "neck_forward_m", neck ? "0" : "0.080");
    });
    row(g, y += 58, "Smooth switching", "Glide between locked and unlocked instead of jumping.");
    toggle(g, x + 578, y + 12, get("smooth", 1), [] { flip("smooth", 1); });
    row(g, y += 58, "Wait until the headset is worn", "The lock timer starts when the headset moves on your head.");
    toggle(g, x + 578, y + 12, get("wait_worn", 1), [] { flip("wait_worn", 1); });
    row(g, y += 58, "Lock delay", "Three beeps count you down before the position is captured.");
    stepper(g, y, std::to_string(delay) + " s", [=] { q3::writeInt("start_delay_s", clamp(delay - 5, 0, 60)); },
            [=] { q3::writeInt("start_delay_s", clamp(delay + 5, 0, 60)); });
    row(g, y += 58, "Start games with tracking disabled", "Applies each time a game or SteamVR starts.");
    toggle(g, x + 578, y + 12, get("start_enabled", 1), [] { flip("start_enabled", 1); });
    txt(g, "Seat position is remembered for each game. Set it with wheel buttons, or under Games > Settings.",
        RectF(x, y + 66, 650, 36), 12, MUTED);
}

static void livePage(Graphics& g) {
    float x = SIDEW + 30;
    txt(g, "Live", RectF(x, 24, 400, 36), 24, INK, true);
    txt(g, "Head movement away from the lock point, while a game is running.", RectF(x, 62, 650, 20), 12.5f, MUTED);
    float now = history.empty() ? 0 : history.back().first, seen = history.empty() ? 0 : history.back().second;
    const struct { const char* label; float cm; Color c; } tiles[] = {{"Your head is moving", now, AMBER}, {"The game sees", seen, GREEN}};
    for (int i = 0; i < 2; i++) {
        float tx = x + i * 333.f;
        box(g, RectF(tx, 90, 317, 76), CARD, 12);
        txt(g, tiles[i].label, RectF(tx + 18, 100, 250, 18), 12, MUTED);
        char b[32];
        std::snprintf(b, sizeof b, "%.1f cm", tiles[i].cm);
        txt(g, b, RectF(tx + 18, 120, 250, 34), 24, tiles[i].c, true);
    }
    RectF plot(x, 182, 650, 340);
    box(g, plot, CARD, 12);
    float top = 10;
    for (auto& h : history) top = std::max(top, std::max(h.first, h.second));
    top = std::ceil(top / 5) * 5;
    Pen grid(LINE, 1);
    for (int i = 0; i <= 4; i++) {
        float y = plot.Y + 20 + i * 75.f;
        g.DrawLine(&grid, plot.X + 56, y, plot.X + plot.Width - 16, y);
        char label[16];
        std::snprintf(label, sizeof label, "%g cm", top - top * i / 4);
        txt(g, label, RectF(plot.X + 10, y - 8, 46, 16), 10.5f, MUTED);
    }
    const Color colours[] = {AMBER, GREEN};
    for (int line = 0; line < 2 && history.size() > 1; line++) {
        std::vector<PointF> pts;
        for (size_t i = 0; i < history.size(); i++) {
            float v = line ? history[i].second : history[i].first;
            pts.push_back(PointF(plot.X + 56 + 578.0f * i / 599, plot.Y + 320 - 300 * v / top));
        }
        Pen pen(colours[line], 2);
        g.DrawLines(&pen, pts.data(), (INT)pts.size());
    }
    if (history.empty())
        txt(g, "Start a VR game to see movement here.", plot, 14, MUTED, false, true);
    txt(g, "Last 20 seconds. The gap between the lines is what is being cancelled. Rig rotation is not shown or removed.",
        RectF(x, 536, 650, 36), 12, MUTED);
}

// ---------- games ----------
static std::string gamesFile() { return dir() + "games.txt"; }
static std::string steamDir() {
    char v[1024] = {};
    DWORD n = sizeof v;
    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", RRF_RT_REG_SZ, nullptr, v, &n)) return "";
    std::string s = v;
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}
static void loadGames(bool rescan = false) {
    std::string steam = steamDir();
    std::vector<games::Game> found;
    if (!steam.empty()) found = games::steamLibrary(steam);
    if (rescan || !othersScanned) {
        HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
        others = more::scan();
        othersScanned = true;
        SetCursor(old);
    }
    for (auto& o : others) {
        bool have = false;
        for (auto& f : found) have |= games::lower(f.path) == games::lower(o.path);
        if (!have) found.push_back(o);
    }
    library = games::merge(games::load(gamesFile()), found);
    editing = -1;
}
static void saveGames() {
    if (!games::save(gamesFile(), library)) note = "Could not save the game list.";
}
static void addGame() {
    char file[1024] = {};
    OPENFILENAMEA o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = win;
    o.lpstrFilter = "Programs (*.exe)\0*.exe\0";
    o.lpstrFile = file;
    o.nMaxFile = sizeof file;
    o.lpstrTitle = "Choose the game's .exe";
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&o)) return;
    loadGames();
    if (games::known(library, file)) { note = "That game is already in the list."; return; }
    library.push_back({true, file, games::nameFor(file)});
    library = games::merge(library, {});
    note = "Added.";
    saveGames();
}
static std::string makeOpts(int strength, int lean, int dead, int neck, int delay) {
    return "strength=" + std::to_string(strength) + ";lean=" + std::to_string(lean) + ";dead=" + std::to_string(dead) +
           ";neck=" + std::to_string(neck) + ";delay=" + std::to_string(delay);
}
static void gameSettings(Graphics& g) {
    float x = SIDEW + 30;
    games::Game& e = library[editing];
    txt(g, e.name, RectF(x, 24, 520, 36), 22, INK, true);
    button(g, RectF(x + 540, 26, 110, 34), "Back", [] { editing = -1; });
    bool custom = !e.opts.empty();
    float y = 76;
    row(g, y, "Custom settings for this game", "Off = use the Tracking page settings.");
    int strength = (int)q3::option(e.opts, "strength", (float)get("strength", 100)), lean = (int)q3::option(e.opts, "lean", (float)get("lean_cm", 0));
    int dead = (int)q3::option(e.opts, "dead", custom ? 0.f : (float)get("dead_cm", 0));
    int neck = (int)q3::option(e.opts, "neck", q3::readFloat("neck_up_m", 0.075f) > 0 ? 1.f : 0.f);
    int delay = (int)q3::option(e.opts, "delay", (float)get("start_delay_s", 10));
    toggle(g, x + 578, y + 12, custom, [=] {
        library[editing].opts = custom ? "" : makeOpts(strength, lean, dead, neck, delay);
        saveGames();
    });
    auto put = [](int s, int l, int z, int n, int d) { library[editing].opts = makeOpts(s, l, z, n, d); saveGames(); };
    if (custom) {
        row(g, y += 58, "Cancelling strength", "How much of your head movement is removed.");
        stepper(g, y, std::to_string(strength) + "%", [=] { put(clamp(strength - 5, 50, 100), lean, dead, neck, delay); },
                [=] { put(clamp(strength + 5, 50, 100), lean, dead, neck, delay); });
        zoneRows(g, y + 58, lean, dead, [=](int l, int z) { put(strength, l, z, neck, delay); });
        y += 116;
        row(g, y += 58, "Natural neck movement", "Off = rigid lock.");
        toggle(g, x + 578, y + 12, neck, [=] { put(strength, lean, dead, !neck, delay); });
        row(g, y += 58, "Lock delay", "Time to get settled.");
        stepper(g, y, std::to_string(delay) + " s", [=] { put(strength, lean, dead, neck, clamp(delay - 5, 0, 60)); },
                [=] { put(strength, lean, dead, neck, clamp(delay + 5, 0, 60)); });
    }
    seatRows(g, y + 66, q3::seatSection(e.path));
    txt(g, "Seat changes apply straight away. Other changes apply the next time the game starts.", RectF(x, 566, 650, 20), 12, MUTED);
}
static void gamesPage(Graphics& g) {
    float x = SIDEW + 30;
    if (editing >= 0 && editing < (int)library.size()) { gameSettings(g); return; }
    txt(g, "Games", RectF(x, 24, 400, 36), 24, INK, true);
    txt(g, "On: head position is locked in that game. Off: normal tracking. Changes apply the next time the game starts.",
        RectF(x, 66, 650, 20), 12.5f, MUTED);
    int total = (int)library.size();
    scrollTop = std::max(0, std::min(scrollTop, total - ROWS));
    for (int i = scrollTop; i < total && i < scrollTop + ROWS; i++) {
        games::Game& e = library[i];
        float y = 96 + (i - scrollTop) * 62.f;
        box(g, RectF(x, y, 650, 56), CARD, 12);
        txt(g, e.name, RectF(x + 18, y + 9, 360, 20), 14, e.use ? INK : MUTED, true);
        std::string sub = e.source.empty() ? e.path : e.source;
        if (!e.opts.empty()) sub = "Custom settings  -  " + sub;
        txt(g, sub, RectF(x + 18, y + 31, 360, 18), 11.5f, MUTED);
        if (e.source.empty())
            button(g, RectF(x + 388, y + 13, 78, 30), "Remove", [i] { library.erase(library.begin() + i); saveGames(); });
        button(g, RectF(x + 476, y + 13, 86, 30), "Settings", [i] { editing = i; note.clear(); });
        toggle(g, x + 578, y + 14, e.use, [i] { library[i].use = !library[i].use; note.clear(); saveGames(); });
    }
    if (!total)
        txt(g, "No games found yet. OpenXR games appear here after you play them once, or use Add game.",
            RectF(x, 110, 650, 40), 14, INK);
    float by = 476;
    button(g, RectF(x, by, 130, 34), "Add game", [] { addGame(); }, true);
    button(g, RectF(x + 142, by, 110, 34), "Rescan", [] { loadGames(true); note.clear(); });
    if (total > ROWS) {
        button(g, RectF(x + 524, by, 58, 34), "Up", [] { scrollTop -= ROWS; });
        button(g, RectF(x + 592, by, 58, 34), "Down", [] { scrollTop += ROWS; });
        txt(g, std::to_string(scrollTop + 1) + " - " + std::to_string(std::min(total, scrollTop + ROWS)) + " of " + std::to_string(total),
            RectF(x + 400, by, 114, 34), 12.5f, MUTED, false, true);
    }
    txt(g, note, RectF(x, 522, 650, 20), 13, AMBER);
    txt(g, "Finds VR games in Steam, Meta, Epic and installed programs, plus games you've played. Add anything else by its .exe.",
        RectF(x, 560, 650, 36), 12, MUTED);
}

static void setup(Graphics& g) {
    float x = SIDEW + 30;
    txt(g, "Setup", RectF(x, 24, 400, 36), 24, INK, true);
    row(g, 70, "Keyboard shortcuts", "Ctrl+Alt + F8 hold to lean, F9 on/off, F10 recentre.");
    toggle(g, x + 578, 82, get("keyboard", 1), [] { flip("keyboard", 1); });
    row(g, 128, "Check for updates", "Asks GitHub for the latest version when the app opens.");
    toggle(g, x + 578, 140, get("check_updates", 1), [] { flip("check_updates", 1); if (!get("check_updates", 1)) update.clear(); });
    box(g, RectF(x, 188, 650, 134), CARD, 14);
    txt(g, "Installation", RectF(x + 18, 198, 300, 22), 15, INK, true);
    txt(g, "Close any VR games first. SteamVR is started automatically if needed; restart it when asked. Keep this folder where it is after installing.",
        RectF(x + 18, 224, 615, 40), 12.5f, MUTED);
    button(g, RectF(x + 18, 272, 150, 36), "Install / repair", [] {
        note = "Installing... SteamVR may take a moment to start.";
        redraw();
        UpdateWindow(win);
        note = sys::install(win, true);
        checks = diag::run();
    }, true);
    button(g, RectF(x + 178, 272, 110, 36), "Uninstall", [] { note = sys::install(win, false); checks.clear(); });
    button(g, RectF(x + 298, 272, 120, 36), "Check install", [] { checks = diag::run(); note.clear(); });
    button(g, RectF(x + 428, 272, 130, 36), "Copy diagnostics", [] {
        note = diag::toClipboard(win, diag::report(VERSION)) ? "Copied. It includes folder paths, which may contain your Windows user name."
                                                             : "Could not copy to the clipboard.";
    });
    button(g, RectF(x + 568, 272, 64, 36), "Logs", [] {
        ShellExecuteA(win, "open", q3::dataDir().c_str(), nullptr, nullptr, SW_SHOW);
    });
    txt(g, note, RectF(x, 328, 650, 36), 12.5f, AMBER);
    for (size_t i = 0; i < checks.size(); i++) {
        float y = 368 + i * 23.f;
        txt(g, checks[i].ok ? "PASS" : "FAIL", RectF(x, y, 44, 18), 12, checks[i].ok ? GREEN : RED, true);
        txt(g, checks[i].what, RectF(x + 52, y, 590, 18), 12.5f, INK);
    }
    txt(g, "SteamVR with Virtual Desktop: if the picture swims, try adding /DisableRenderPose to the end of the Streamer shortcut's Target.",
        RectF(x, 566, 650, 36), 12, MUTED);
}

static void paint(HDC hdc) {
    RECT rc;
    GetClientRect(win, &rc);
    Bitmap back(rc.right, rc.bottom, PixelFormat32bppPARGB);
    Graphics g(&back);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.Clear(BG);
    g.ScaleTransform(scale, scale);
    hits.clear();
    SolidBrush side(SIDE);
    g.FillRectangle(&side, 0, 0, SIDEW, H);
    if (logo) g.DrawImage(logo, RectF(14, 24, 182, 182.0f * logo->GetHeight() / logo->GetWidth()));
    txt(g, "VR Motion Cancellation Tool", RectF(0, 154, SIDEW, 22), 13.5f, GREEN, true, true);
    const char* names[PAGES] = {"Home", "Wheel buttons", "Games", "Tracking", "Live", "Setup"};
    for (int i = 0; i < PAGES; i++) {
        RectF r(14, 196 + i * 46.f, SIDEW - 28, 40);
        if (page == i) box(g, r, CARD, 9);
        else if (r.Contains(mouse)) box(g, r, Color(255, 28, 32, 37), 9);
        if (page == i) box(g, RectF(r.X, r.Y + 9, 4, 22), GREEN, 2);
        txt(g, names[i], RectF(r.X + 18, r.Y + 10, 160, 22), 14, page == i ? INK : MUTED, page == i);
        hits.push_back({r, [i] {
            page = i; waiting = -1; note.clear(); editing = -1;
            if (i == GAMES) loadGames();
        }});
    }
    txt(g, VERSION, RectF(20, H - 36.f, 180, 24), 11.5f, MUTED);
    if (page == HOME) home(g);
    if (page == WHEEL) controls(g);
    if (page == GAMES) gamesPage(g);
    if (page == TRACKING) tracking(g);
    if (page == LIVE) livePage(g);
    if (page == SETUP) setup(g);
    Graphics screen(hdc);
    screen.DrawImage(&back, 0, 0, rc.right, rc.bottom);
}

static void poll() {
    for (auto& d : pads.list) {
        if (!d.read()) continue;
        for (int i = 0; i < 128; i++) {
            if (!d.pressed(i)) continue;
            if (waiting >= 0) {
                bool used = false;
                for (int a = 0; a < input::ACTIONS; a++) {
                    input::Binding& o = binds.at[a];
                    used |= a != waiting && o.set && o.button == i && IsEqualGUID(o.instance, d.instance);
                }
                if (used) { note = "That button is already used by another action. Press a different one."; continue; }
                binds.at[waiting] = {true, d.instance, d.product, i, d.name};
                waiting = -1;
                note = input::save(dir(), binds) ? "Saved. Make sure this button is unused in your game." : "Could not save the mapping.";
            } else {
                for (int a = 0; a < input::ACTIONS; a++)
                    if (pads.match(binds.at[a]) == &d && i == binds.at[a].button) flash[a] = GetTickCount64() + 600;
            }
        }
    }
    if (waiting >= 0 && GetTickCount64() > waitUntil) { waiting = -1; note = "No button detected."; }
}
// Collects the Live graph, 30 points a second.
static void sample() {
    live::Data* d = live::data();
    if (!d) return;
    if (GetTickCount() - d->tick > 500) return;  // no game running: hold the last trace
    history.push_back({d->head * 100, d->seen * 100});
    if (history.size() > 600) history.erase(history.begin());
}
static DWORD WINAPI updateCheck(void*) {
    std::string tag = diag::latestTag();
    if (diag::newer(tag, VERSION)) PostMessageA(win, WM_APP, 0, (LPARAM)new std::string(tag));
    return 0;
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        paint(BeginPaint(w, &ps));
        EndPaint(w, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEWHEEL:
        if (page == GAMES && editing < 0) {
            scrollTop += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
            redraw();
        }
        return 0;
    case WM_MOUSEMOVE: {
        mouse = PointF(GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale);
        bool over = false;
        for (auto& h : hits) over |= h.r.Contains(mouse) != 0;
        SetCursor(LoadCursor(nullptr, over ? IDC_HAND : IDC_ARROW));
        redraw();
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) return TRUE;
        break;
    case WM_LBUTTONUP: {
        PointF p(GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale);
        for (auto& h : hits)
            if (h.r.Contains(p)) {
                auto fn = h.fn;
                fn();
                status = sys::read();
                redraw();
                break;
            }
        return 0;
    }
    case WM_TIMER:
        if (wp == 1) {  // fast: controller buttons
            ULONGLONG t = GetTickCount64();
            bool lit = waiting >= 0;
            for (auto f : flash) lit |= t < f + 100;
            poll();
            if (lit || waiting >= 0) redraw();
        } else if (wp == 3) {
            sample();
            if (page == LIVE) redraw();
        } else {
            status = sys::read();
            redraw();
        }
        return 0;
    case WM_APP: {
        std::string* tag = (std::string*)lp;
        update = *tag;
        delete tag;
        redraw();
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

int WINAPI WinMain(HINSTANCE h, HINSTANCE, LPSTR args, int) {
    std::string a = args;
    if (a == "--layer-on") return sys::setLayer(true);
    if (a == "--layer-off") return sys::setLayer(false);
    if (a.rfind("--page ", 0) == 0) page = std::atoi(a.c_str() + 7) % PAGES;
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    // Keep the whole window on screen at high Windows scaling.
    scale = std::min(scale, std::min((GetSystemMetrics(SM_CXSCREEN) - 40) / (float)W, (GetSystemMetrics(SM_CYSCREEN) - 90) / (float)H));
    ReleaseDC(nullptr, screen);
    GdiplusStartupInput gi;
    ULONG_PTR token;
    GdiplusStartup(&token, &gi, nullptr);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof kLogo);
    std::memcpy(GlobalLock(mem), kLogo, sizeof kLogo);
    GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) == S_OK) logo = Image::FromStream(stream);

    binds = input::load(dir());
    pads.scan();
    status = sys::read();
    loadGames();

    WNDCLASSA c{};
    c.lpfnWndProc = proc;
    c.hInstance = h;
    c.lpszClassName = "MantisHT";
    c.hIcon = LoadIconA(h, MAKEINTRESOURCEA(1));
    c.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassA(&c);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, (LONG)(W * scale), (LONG)(H * scale)};
    AdjustWindowRect(&r, style, FALSE);
    win = CreateWindowA("MantisHT", "Mantis VR Motion Cancellation Tool", style | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                        r.right - r.left, r.bottom - r.top, nullptr, nullptr, h, nullptr);
    // Pick the icon frames drawn for each size rather than letting Windows shrink the large one.
    for (int big = 0; big < 2; big++) {
        int px = GetSystemMetrics(big ? SM_CXICON : SM_CXSMICON);
        SendMessageA(win, WM_SETICON, big, (LPARAM)LoadImageA(h, MAKEINTRESOURCEA(1), IMAGE_ICON, px, px, LR_DEFAULTCOLOR));
    }
    SetTimer(win, 1, 15, nullptr);
    SetTimer(win, 2, 1000, nullptr);
    SetTimer(win, 3, 33, nullptr);
    if (get("check_updates", 1)) CloseHandle(CreateThread(nullptr, 0, updateCheck, nullptr, 0, nullptr));
    MSG msg;
    while (GetMessageA(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return 0;
}
