// Wheel buttons (DirectInput, up to 128 per device) and keyboard hotkeys.
#pragma once
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <tlhelp32.h>
#include "core.h"
#include "games.h"
#include <dinput.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace input {

inline std::string moduleDir(const void* addr) {
    HMODULE mod = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)addr, &mod);
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    std::string s(path);
    return s.substr(0, s.find_last_of("\\/") + 1);
}

struct Binding {
    bool set = false;
    GUID instance{}, product{};
    int button = 0;
    std::string name;
};
enum Action { TOGGLE, RECENTRE, HOLD, UP, DOWN, FORWARD, BACK, ACTIONS };
inline const char* const actionIds[ACTIONS] = {"toggle", "recentre", "hold", "up", "down", "forward", "back"};
struct Bindings { Binding at[ACTIONS]; };

inline std::string hex(const GUID& g) {
    char out[33];
    const unsigned char* p = (const unsigned char*)&g;
    for (int i = 0; i < 16; i++) std::snprintf(out + i * 2, 3, "%02x", p[i]);
    return out;
}
inline bool unhex(const char* s, GUID& g) {
    unsigned char* p = (unsigned char*)&g;
    for (int i = 0; i < 16; i++) {
        unsigned v;
        if (std::sscanf(s + i * 2, "%2x", &v) != 1) return false;
        p[i] = (unsigned char)v;
    }
    return true;
}
inline std::string buttonsFile(const std::string& dir) { return dir + "buttons.txt"; }
inline Bindings load(const std::string& dir) {
    Bindings b;
    FILE* f = std::fopen(buttonsFile(dir).c_str(), "r");
    if (!f) return b;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        char action[16], inst[33], prod[33], name[260] = "";
        int button;
        if (std::sscanf(line, "%15s %32s %32s %d %259[^\r\n]", action, inst, prod, &button, name) < 4) continue;
        Binding x;
        x.set = button >= 0 && button < 128 && unhex(inst, x.instance) && unhex(prod, x.product);
        x.button = button;
        x.name = name;
        for (int i = 0; i < ACTIONS; i++)
            if (!std::strcmp(action, actionIds[i])) b.at[i] = x;
    }
    std::fclose(f);
    return b;
}
inline bool save(const std::string& dir, const Bindings& b) {
    FILE* f = std::fopen(buttonsFile(dir).c_str(), "w");
    if (!f) return false;
    auto put = [&](const char* action, const Binding& x) {
        if (x.set)
            std::fprintf(f, "%s %s %s %d %s\n", action, hex(x.instance).c_str(), hex(x.product).c_str(), x.button, x.name.c_str());
    };
    for (int i = 0; i < ACTIONS; i++) put(actionIds[i], b.at[i]);
    return std::fclose(f) == 0;
}

struct Device {
    IDirectInputDevice8A* dev = nullptr;
    GUID instance{}, product{};
    std::string name;
    DIJOYSTATE2 now{}, before{};
    bool primed = false;
    // False if unreadable. pressed() is only meaningful after two good reads.
    bool read() {
        DIJOYSTATE2 s{};
        dev->Poll();
        if (FAILED(dev->GetDeviceState(sizeof s, &s))) {
            dev->Acquire();
            primed = false;
            return false;
        }
        before = primed ? now : s;
        now = s;
        primed = true;
        return true;
    }
    bool pressed(int b) const { return primed && (now.rgbButtons[b] & 0x80) && !(before.rgbButtons[b] & 0x80); }
};

class Controllers {
    IDirectInput8A* di = nullptr;
    static BOOL CALLBACK found(const DIDEVICEINSTANCEA* d, void* self) {
        auto* c = (Controllers*)self;
        Device x;
        if (FAILED(c->di->CreateDevice(d->guidInstance, &x.dev, nullptr))) return DIENUM_CONTINUE;
        // No cooperative level set: the default is background, non-exclusive, so the game is unaffected.
        if (FAILED(x.dev->SetDataFormat(&c_dfDIJoystick2))) { x.dev->Release(); return DIENUM_CONTINUE; }
        x.dev->Acquire();
        x.instance = d->guidInstance;
        x.product = d->guidProduct;
        x.name = d->tszProductName;
        c->list.push_back(x);
        return DIENUM_CONTINUE;
    }
public:
    std::vector<Device> list;
    void scan() {
        for (auto& d : list) { d.dev->Unacquire(); d.dev->Release(); }
        list.clear();
        if (!di && FAILED(DirectInput8Create(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A,
                                             (void**)&di, nullptr))) return;
        di->EnumDevices(DI8DEVCLASS_GAMECTRL, found, this, DIEDFL_ATTACHEDONLY);
    }
    // Exact device first, then the same model (the instance ID can change with a different USB port).
    Device* match(const Binding& b) {
        if (!b.set) return nullptr;
        for (auto& d : list) if (IsEqualGUID(d.instance, b.instance)) return &d;
        for (auto& d : list) if (IsEqualGUID(d.product, b.product)) return &d;
        return nullptr;
    }
    ~Controllers() {
        for (auto& d : list) { d.dev->Unacquire(); d.dev->Release(); }
        if (di) di->Release();
    }
};

inline HANDLE thread = nullptr, quit = nullptr;
inline std::atomic<bool> watchGames{false};  // set by the SteamVR driver

// ---------- which game is SteamVR showing? (the driver lives in SteamVR, not in the game) ----------
struct Scene {
    std::string key, opts;
    bool off = false;
    int version = 0;
};
inline CRITICAL_SECTION* sceneLock() {
    static CRITICAL_SECTION c;
    static bool ready = (InitializeCriticalSection(&c), true);
    (void)ready;
    return &c;
}
inline Scene current;
inline std::atomic<int> sceneVersion{0};
inline void updateScene(Scene& out) {
    if (out.version == sceneVersion) return;
    EnterCriticalSection(sceneLock());
    out = current;
    LeaveCriticalSection(sceneLock());
}
// 1 loaded, 0 not loaded, -1 cannot tell (protected process).
inline int usesSteamVR(DWORD pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    MODULEENTRY32 m{};
    m.dwSize = sizeof m;
    int found = 0;
    for (BOOL ok = Module32First(snap, &m); ok && !found; ok = Module32Next(snap, &m)) {
        std::string n = games::lower(m.szModule);
        found = n == "vrclient_x64.dll" || n == "vrclient.dll";
    }
    CloseHandle(snap);
    return found;
}
// Picks the newest program that is connected to SteamVR and is not a tool or overlay.
inline void watchScene(const std::string& listFile) {
    static const char* const tools[] = {"\\steamvr\\", "virtualdesktop", "virtual desktop", "content manager.exe", "overlay",
                                        "ovradvanced", "ovr toolkit", "ovrtoolkit", "fpsvr", "simhub", "\\windows\\",
                                        "mantisvr", "steam.exe", "steamwebhelper"};
    auto list = games::load(listFile);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 e{};
    e.dwSize = sizeof e;
    std::string best;
    ULONGLONG newest = 0;
    bool bestSure = false;
    for (BOOL ok = Process32First(snap, &e); ok; ok = Process32Next(snap, &e)) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!p) continue;
        char path[1024];
        DWORD n = sizeof path;
        FILETIME made{}, a, b, c;
        if (QueryFullProcessImageNameA(p, 0, path, &n) && GetProcessTimes(p, &made, &a, &b, &c)) {
            const std::string low = games::lower(path);
            bool tool = false;
            for (auto t : tools) tool |= low.find(t) != std::string::npos;
            if (!tool) {
                int vr = usesSteamVR(e.th32ProcessID);
                bool listed = games::known(list, path);
                // A program seen loading SteamVR beats a listed one we are not allowed to inspect.
                bool sure = vr == 1;
                if (sure || (vr == -1 && listed)) {
                    ULONGLONG when = ((ULONGLONG)made.dwHighDateTime << 32) | made.dwLowDateTime;
                    if ((sure && !bestSure) || (sure == bestSure && when >= newest)) { best = path; newest = when; bestSure = sure; }
                }
            }
        }
        CloseHandle(p);
    }
    CloseHandle(snap);

    Scene next;
    if (!best.empty()) {
        if (!games::known(list, best)) {
            list.push_back({true, best, games::nameFor(best)});
            games::save(listFile, list);
        }
        const games::Game* g = games::find(list, best);
        next.key = g ? g->path : best;
        next.opts = g ? g->opts : "";
        next.off = !games::allowed(list, best);
    }
    EnterCriticalSection(sceneLock());
    if (next.key != current.key || next.opts != current.opts || next.off != current.off) {
        next.version = current.version + 1;
        current = next;
        sceneVersion = next.version;
        if (!next.key.empty()) q3::writeText("state", "current_game", next.key);
    }
    LeaveCriticalSection(sceneLock());
}

// ---------- sounds ----------
inline std::atomic<int> cueCount{0};
inline std::atomic<bool> cueLocked{false};
inline void cue(int countdown, bool locked) {
    static int last = 0;
    if (countdown && countdown != last) cueCount = countdown;
    last = countdown;
    if (locked) cueLocked = true;
}

// Runs inside the OpenXR layer or the SteamVR driver. A named mutex ensures that only
// one of them acts on a press, and the result is shared through settings.ini.
inline DWORD WINAPI run(void*) {
    Controllers c;
    Bindings b;
    q3::Settings s;
    const std::string dir = q3::dataDir() + "\\";
    HANDLE owner = CreateMutexA(nullptr, FALSE, "Local\\MantisHT_Input");
    HANDLE hold = CreateEventA(nullptr, TRUE, FALSE, "Local\\MantisHT_Hold");
    bool mine = false, wasKey[3] = {};
    ULONGLONG nextLoad = 0, nextScan = 0, nextWatch = 0;
    auto nudge = [](const char* key, float by) {
        const std::string section = q3::seatSection(q3::currentGame());
        float v = q3::readIn(section, key, 0) + by;
        v = v > 0.3f ? 0.3f : v < -0.3f ? -0.3f : v;
        q3::writeText(section, key, std::to_string(v));
        Beep(1000, 40);
    };
    while (WaitForSingleObject(quit, 15) == WAIT_TIMEOUT) {
        if (watchGames && GetTickCount64() >= nextWatch) {
            watchScene(dir + "games.txt");
            nextWatch = GetTickCount64() + 2000;
        }
        if (cueCount.exchange(0)) Beep(700, 70);
        if (cueLocked.exchange(false)) Beep(1400, 150);
        if (!mine) {
            DWORD w = WaitForSingleObject(owner, 0);
            mine = w == WAIT_OBJECT_0 || w == WAIT_ABANDONED;
            if (!mine) continue;
        }
        ULONGLONG t = GetTickCount64();
        if (t >= nextLoad) { b = load(dir); nextLoad = t + 1000; }
        bool missing = false;
        for (auto& x : b.at) missing |= x.set && !c.match(x);
        if (missing && t >= nextScan) { c.scan(); nextScan = t + 3000; }
        for (auto& d : c.list) d.read();
        auto pressed = [&](int a) { Device* d = c.match(b.at[a]); return d && d->pressed(b.at[a].button); };
        auto down = [&](int a) { Device* d = c.match(b.at[a]); return d && d->primed && (d->now.rgbButtons[b.at[a].button] & 0x80); };
        q3::reload(s);
        bool mods = s.keys && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_MENU) & 0x8000);
        const int keys[3] = {VK_F9, VK_F10, VK_F8};
        bool key[3];
        for (int i = 0; i < 3; i++) key[i] = mods && (GetAsyncKeyState(keys[i]) & 0x8000);
        if (down(HOLD) || key[2]) SetEvent(hold);
        else ResetEvent(hold);
        if (pressed(TOGGLE) || (key[0] && !wasKey[0])) {
            int on = !(int)q3::readFloat("enabled", 1);
            q3::writeInt("enabled", on);
            Beep(on ? 1200 : 500, 120);
        }
        if (pressed(RECENTRE) || (key[1] && !wasKey[1])) {
            q3::writeInt("recentre_count", (int)q3::readFloat("recentre_count", 0) + 1);
            Beep(900, 80);
        }
        if (pressed(UP)) nudge("up", 0.02f);
        if (pressed(DOWN)) nudge("up", -0.02f);
        if (pressed(FORWARD)) nudge("back", -0.02f);
        if (pressed(BACK)) nudge("back", 0.02f);
        for (int i = 0; i < 3; i++) wasKey[i] = key[i];
    }
    if (mine) { ResetEvent(hold); ReleaseMutex(owner); }
    CloseHandle(hold);
    CloseHandle(owner);
    return 0;
}
inline void start() {
    if (thread) return;
    quit = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr);
}
inline void stop() {
    if (!thread) return;
    SetEvent(quit);
    WaitForSingleObject(thread, 2000);
    CloseHandle(thread);
    CloseHandle(quit);
    thread = quit = nullptr;
}
}  // namespace input
