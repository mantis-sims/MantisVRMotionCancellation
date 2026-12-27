// Runtime detection and installation.
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <fstream>
#include <sstream>
#include "core.h"

namespace sys {
inline const char* KEY = "SOFTWARE\\Khronos\\OpenXR\\1";
inline const char* LAYERS = "SOFTWARE\\Khronos\\OpenXR\\1\\ApiLayers\\Implicit";

inline std::string appDir() {
    char p[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, p, MAX_PATH);
    std::string s = p;
    return s.substr(0, s.find_last_of('\\'));
}
inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}
inline bool running(const char* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 e{};
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL ok = Process32First(snap, &e); ok && !found; ok = Process32Next(snap, &e))
        found = lower(e.szExeFile) == lower(exe);
    CloseHandle(snap);
    return found;
}
inline bool mutexExists(const char* n) {
    HANDLE h = OpenMutexA(SYNCHRONIZE, FALSE, n);
    if (h) CloseHandle(h);
    return h != nullptr;
}
inline std::string openxrRuntime() {
    char v[1024] = {};
    DWORD n = sizeof v;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, KEY, "ActiveRuntime", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, v, &n))
        return "none set";
    std::string p = lower(v);
    if (p.find("virtualdesktop") != std::string::npos) return "Virtual Desktop (VDXR)";
    if (p.find("steam") != std::string::npos) return "SteamVR";
    if (p.find("oculus") != std::string::npos) return "Meta Quest Link";
    if (p.find("mixedreality") != std::string::npos) return "Windows Mixed Reality";
    if (p.find("pimax") != std::string::npos) return "Pimax";
    if (p.find("varjo") != std::string::npos) return "Varjo";
    return v;
}
inline bool layerInstalled() {
    std::string name = appDir() + "\\openxr\\MantisHT.json";
    DWORD val = 1, n = sizeof val;
    return !RegGetValueA(HKEY_LOCAL_MACHINE, LAYERS, name.c_str(), RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &val, &n) && val == 0;
}
// Adds or removes our layer (needs admin). Also clears entries left by older copies.
inline int setLayer(bool on) {
    HKEY k;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, LAYERS, 0, nullptr, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, nullptr, &k, nullptr))
        return 1;
    for (DWORD i = 0;;) {
        char name[1024];
        DWORD len = sizeof name;
        if (RegEnumValueA(k, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
        std::string n = lower(name);
        bool ours = n.find("\\quest3dof.json") != std::string::npos || n.find("\\mantisht.json") != std::string::npos;
        if (ours && !RegDeleteValueA(k, name)) continue;
        i++;
    }
    LONG r = 0;
    if (on) {
        DWORD zero = 0;
        std::string name = appDir() + "\\openxr\\MantisHT.json";
        r = RegSetValueExA(k, name.c_str(), 0, REG_DWORD, (const BYTE*)&zero, sizeof zero);
    }
    RegCloseKey(k);
    return r != 0;
}
inline std::string openvrPaths() {
    const char* l = std::getenv("LOCALAPPDATA");
    std::ifstream f(std::string(l ? l : ".") + "\\openvr\\openvrpaths.vrpath");
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
inline std::string steamvrDir() {
    std::string j = openvrPaths();
    size_t i = j.find("\"runtime\"");
    if (i == std::string::npos) return "";
    i = j.find('[', i);
    if (i == std::string::npos) return "";
    i = j.find('"', i);
    if (i == std::string::npos) return "";
    std::string out;
    for (i++; i < j.size() && j[i] != '"'; i++) {
        if (j[i] == '\\' && i + 1 < j.size()) i++;
        out += j[i];
    }
    return out;
}
inline bool driverInstalled() {
    std::string want = lower(appDir() + "\\steamvr\\mantis_ht"), j = openvrPaths(), flat;
    for (size_t i = 0; i < j.size(); i++) {
        if (j[i] == '\\' && i + 1 < j.size() && j[i + 1] == '\\') i++;
        flat += j[i];
    }
    return lower(flat).find(want) != std::string::npos;
}
inline bool vrpathreg(const std::string& args) {
    std::string tool = steamvrDir() + "\\bin\\win64\\vrpathreg.exe";
    if (GetFileAttributesA(tool.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    std::string cmd = "\"" + tool + "\" " + args;
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}
inline bool setDriver(bool on) {
    return vrpathreg(std::string(on ? "adddriver" : "removedriver") + " \"" + appDir() + "\\steamvr\\mantis_ht\"");
}
inline bool elevateLayer(HWND w, bool on) {
    std::string exe = appDir() + "\\MantisVRMotionCancellation.exe";
    SHELLEXECUTEINFOA s{};
    s.cbSize = sizeof s;
    s.fMask = SEE_MASK_NOCLOSEPROCESS;
    s.hwnd = w;
    s.lpVerb = "runas";
    s.lpFile = exe.c_str();
    s.lpParameters = on ? "--layer-on" : "--layer-off";
    if (!ShellExecuteExA(&s) || !s.hProcess) return false;
    WaitForSingleObject(s.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(s.hProcess, &code);
    CloseHandle(s.hProcess);
    return code == 0;
}
// Carries wheel mappings over from the earlier Quest3DoF build.
inline void importOldButtons() {
    std::string dest = q3::dataDir() + "\\buttons.txt";
    if (GetFileAttributesA(dest.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    HKEY k;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, LAYERS, 0, KEY_READ | KEY_WOW64_64KEY, &k)) return;
    for (DWORD i = 0;; i++) {
        char name[1024];
        DWORD len = sizeof name;
        if (RegEnumValueA(k, i, name, &len, nullptr, nullptr, nullptr, nullptr)) break;
        std::string n = name;
        size_t p = lower(n).find("\\quest3dof.json");
        if (p != std::string::npos && CopyFileA((n.substr(0, p) + "\\Quest3DoF_buttons.txt").c_str(), dest.c_str(), TRUE)) break;
    }
    RegCloseKey(k);
}
// The driver only registers reliably with SteamVR running, so start it if need be.
inline bool startSteamVR() {
    if (running("vrserver.exe")) return true;
    if ((INT_PTR)ShellExecuteA(nullptr, "open", "steam://rungameid/250820", nullptr, nullptr, SW_SHOWNORMAL) <= 32) return false;
    for (int i = 0; i < 600 && !running("vrserver.exe"); i++) {  // up to a minute, keeping the window alive
        MSG m;
        while (PeekMessageA(&m, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE)) DispatchMessageA(&m);
        Sleep(100);
    }
    if (!running("vrserver.exe")) return false;
    Sleep(5000);  // let it finish starting
    return true;
}
inline std::string install(HWND w, bool on) {
    if (on) importOldButtons();
    if (on && GetFileAttributesA((appDir() + "\\openxr\\MantisHT.dll").c_str()) == INVALID_FILE_ATTRIBUTES)
        return "Files are missing. Extract the whole zip before installing.";
    bool a = elevateLayer(w, on);
    std::string r = std::string("OpenXR layer: ") + (a ? (on ? "installed." : "removed.") : "failed or cancelled.");
    if (steamvrDir().empty()) return r + " SteamVR not found, so its driver was skipped.";
    if (on && !startSteamVR())
        return r + " SteamVR driver: not installed. SteamVR did not start: start it yourself, then click Install / repair again.";
    if (on) vrpathreg("removedriverswithname quest3dof");
    bool b = setDriver(on);
    return r + " SteamVR driver: " + (b ? (on ? "installed. Restart SteamVR." : "removed.") : "command failed.");
}
struct Status {
    std::string runtime, active;
    bool vd = false, steamvr = false, meta = false, layer = false, driver = false, inUse = false;
};
inline Status read() {
    Status s;
    s.runtime = openxrRuntime();
    s.vd = running("VirtualDesktop.Streamer.exe");
    s.steamvr = running("vrserver.exe");
    s.meta = running("OVRServer_x64.exe");
    s.layer = layerInstalled();
    s.driver = driverInstalled();
    bool xr = mutexExists("Local\\MantisHT_OpenXR"), vr = mutexExists("Local\\MantisHT_SteamVR");
    s.inUse = xr || vr;
    s.active = xr ? "OpenXR layer" : vr ? "SteamVR driver" : "Waiting for a VR game";
    return s;
}
}  // namespace sys
