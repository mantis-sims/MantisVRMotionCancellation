// Install check, diagnostics report and update check.
#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include "games.h"
#include "system.h"

namespace diag {
struct Check { bool ok; std::string what; };

inline bool exists(const std::string& f) { return GetFileAttributesA(f.c_str()) != INVALID_FILE_ATTRIBUTES; }
// Loads a DLL far enough to confirm it is intact and exports the expected entry point.
inline bool loads(const std::string& dll, const char* entry) {
    HMODULE m = LoadLibraryA(dll.c_str());
    if (!m) return false;
    bool ok = GetProcAddress(m, entry) != nullptr;
    FreeLibrary(m);
    return ok;
}
inline std::string steamDir() {
    char v[1024] = {};
    DWORD n = sizeof v;
    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", RRF_RT_REG_SZ, nullptr, v, &n)) return "";
    std::string s = v;
    for (auto& c : s) if (c == '/') c = '\\';
    return s;
}
// True if SteamVR's settings have our driver switched off.
inline bool driverBlocked() {
    std::string j = games::slurp(steamDir() + "\\config\\steamvr.vrsettings");
    size_t i = j.find("\"driver_mantis_ht\"");
    if (i == std::string::npos) return false;
    std::string part = j.substr(i, j.find('}', i) - i);
    std::string flat;
    for (char c : part) if (!std::isspace((unsigned char)c)) flat += c;
    return flat.find("\"enable\":false") != std::string::npos || flat.find("\"blocked_by_safe_mode\":true") != std::string::npos;
}
inline std::vector<Check> run() {
    std::vector<Check> out;
    const std::string app = sys::appDir(), layer = app + "\\openxr\\MantisHT.dll",
                      driver = app + "\\steamvr\\mantis_ht\\bin\\win64\\driver_mantis_ht.dll";
    bool files = exists(layer) && exists(app + "\\openxr\\MantisHT.json") && exists(driver);
    out.push_back({files, files ? "All program files are present" : "Files are missing: extract the whole zip again"});
    out.push_back({loads(layer, "xrNegotiateLoaderApiLayerInterface"), "OpenXR component loads"});
    bool reg = sys::layerInstalled();
    out.push_back({reg, reg ? "OpenXR layer is registered" : "OpenXR layer not registered: click Install / repair"});
    bool off = std::getenv("DISABLE_MANTIS_HEAD_TRACKING") != nullptr;
    out.push_back({!off, off ? "DISABLE_MANTIS_HEAD_TRACKING is set on this PC" : "OpenXR layer is not disabled by Windows settings"});
    if (sys::steamvrDir().empty()) {
        out.push_back({true, "SteamVR not found, so no driver is needed"});
        return out;
    }
    out.push_back({loads(driver, "HmdDriverFactory"), "SteamVR component loads"});
    bool drv = sys::driverInstalled();
    out.push_back({drv, drv ? "SteamVR driver is registered" : "SteamVR driver not registered: click Install / repair"});
    bool blocked = driverBlocked();
    out.push_back({!blocked, blocked ? "SteamVR has mantis_ht switched off: see Manage Add-ons" : "SteamVR has not blocked the driver"});
    return out;
}
inline std::string tail(const std::string& file, size_t bytes, const char* only = nullptr) {
    std::string all = games::slurp(file);
    if (only) {
        std::string kept, line;
        for (size_t i = 0; i < all.size(); i++) {
            if (all[i] != '\n') { line += all[i]; continue; }
            if (line.find(only) != std::string::npos) kept += line + "\n";
            line.clear();
        }
        all = kept;
    }
    return all.size() > bytes ? all.substr(all.size() - bytes) : all;
}
inline std::string report(const char* version) {
    const std::string data = q3::dataDir() + "\\";
    std::string r = std::string("Mantis VR Motion Cancellation Tool ") + version + "\r\n\r\nCHECKS\r\n";
    for (auto& c : run()) r += std::string(c.ok ? "  PASS  " : "  FAIL  ") + c.what + "\r\n";
    r += "\r\nOpenXR runtime: " + sys::openxrRuntime() + "\r\nProgram folder: " + sys::appDir() + "\r\n";
    const std::pair<const char*, std::string> parts[] = {
        {"settings.ini", tail(data + "settings.ini", 4000)}, {"buttons.txt", tail(data + "buttons.txt", 2000)},
        {"games.txt", tail(data + "games.txt", 6000)},      {"openxr.log", tail(data + "openxr.log", 3000)},
        {"vrserver.txt (Mantis lines)", tail(steamDir() + "\\logs\\vrserver.txt", 3000, "antis")}};
    for (auto& p : parts) r += std::string("\r\n--- ") + p.first + " ---\r\n" + p.second;
    return r;
}
inline bool toClipboard(HWND w, const std::string& s) {
    if (!OpenClipboard(w)) return false;
    EmptyClipboard();
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, s.size() + 1);
    std::memcpy(GlobalLock(m), s.c_str(), s.size() + 1);
    GlobalUnlock(m);
    bool ok = SetClipboardData(CF_TEXT, m) != nullptr;
    CloseClipboard();
    return ok;
}

// "v1.10" is newer than "v1.9".
inline bool newer(const std::string& tag, const std::string& current) {
    auto parse = [](const std::string& s, int* out) {
        size_t i = s.find_first_of("0123456789");
        out[0] = out[1] = out[2] = 0;
        if (i != std::string::npos) std::sscanf(s.c_str() + i, "%d.%d.%d", out, out + 1, out + 2);
    };
    int a[3], b[3];
    parse(tag, a);
    parse(current, b);
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i]) return a[i] > b[i];
    return false;
}
// Asks GitHub for the newest release tag. Empty if it cannot be reached.
inline std::string latestTag() {
    std::string body, tag;
    HINTERNET s = WinHttpOpen(L"MantisVRMotionCancellation", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!s) return tag;
    WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    HINTERNET c = WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/mantis-sims/MantisVRMotionCancellation/releases/latest", nullptr,
                                         nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        char buf[4096];
        DWORD got = 0;
        while (body.size() < 200000 && WinHttpReadData(r, buf, sizeof buf, &got) && got) body.append(buf, got);
        size_t i = body.find("\"tag_name\"");
        if (i != std::string::npos) {
            i = body.find('"', body.find(':', i));
            for (i++; i && i < body.size() && body[i] != '"' && tag.size() < 20; i++) tag += body[i];
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return tag;
}
}  // namespace diag
