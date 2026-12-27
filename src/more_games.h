// VR games outside Steam: Meta library, Epic and standalone installs.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "games.h"

namespace more {
// Looks for a VR support DLL a few folders deep, which marks a program folder as VR capable.
inline bool hasVrFiles(const std::string& dir, int depth, int& budget) {
    WIN32_FIND_DATAA f;
    HANDLE h = FindFirstFileA((dir + "*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do {
        if (--budget < 0) break;
        std::string n = games::lower(f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0 && n != "." && n != ".." && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                found = hasVrFiles(dir + f.cFileName + "\\", depth - 1, budget);
        } else {
            found = n == "openvr_api.dll" || n.rfind("openxr_loader", 0) == 0 || n.rfind("libovrplatform", 0) == 0 ||
                    n == "ovrplugin.dll";
        }
    } while (!found && FindNextFileA(h, &f));
    FindClose(h);
    return found;
}
inline bool isVr(const std::string& dir) {
    int budget = 6000;
    return hasVrFiles(dir, 4, budget);
}
inline std::string folder(std::string p) {
    for (auto& c : p) if (c == '/') c = '\\';
    while (!p.empty() && (p.back() == '"' || p.back() == ' ')) p.pop_back();
    if (!p.empty() && p.front() == '"') p.erase(0, 1);
    if (!p.empty() && p.back() != '\\') p += '\\';
    return p;
}
inline std::string regText(HKEY k, const char* sub, const char* name) {
    char v[1024] = {};
    DWORD n = sizeof v;
    return RegGetValueA(k, sub, name, RRF_RT_REG_SZ, nullptr, v, &n) ? "" : v;
}
inline std::vector<std::string> subKeys(HKEY root, const char* path, REGSAM view) {
    std::vector<std::string> out;
    HKEY k;
    if (RegOpenKeyExA(root, path, 0, KEY_READ | view, &k)) return out;
    for (DWORD i = 0;; i++) {
        char name[256];
        DWORD n = sizeof name;
        if (RegEnumKeyExA(k, i, name, &n, nullptr, nullptr, nullptr, nullptr)) break;
        out.push_back(name);
    }
    RegCloseKey(k);
    return out;
}
inline void add(std::vector<games::Game>& out, const std::string& path, const std::string& name, const char* source) {
    for (auto& g : out)
        if (games::matches(g, path) || games::lower(g.path) == games::lower(path)) return;
    games::Game g;
    g.path = path;
    g.name = name;
    g.source = source;
    out.push_back(g);
}

inline void meta(std::vector<games::Game>& out) {
    const char* base = "Software\\Oculus VR, LLC\\Oculus\\Libraries";
    for (auto& id : subKeys(HKEY_CURRENT_USER, base, 0)) {
        std::string lib = regText(HKEY_CURRENT_USER, (std::string(base) + "\\" + id).c_str(), "OriginalPath");
        if (lib.empty()) continue;
        std::string soft = folder(lib) + "Software\\";
        WIN32_FIND_DATAA f;
        HANDLE h = FindFirstFileA((soft + "*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::string n = f.cFileName;
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n[0] == '.' || n.find("_assets") != std::string::npos) continue;
            std::string shown = n;
            for (auto& c : shown) if (c == '-') c = ' ';
            add(out, soft + n + "\\", shown, "Meta library");
        } while (FindNextFileA(h, &f));
        FindClose(h);
    }
}
inline void epic(std::vector<games::Game>& out) {
    const char* pd = std::getenv("PROGRAMDATA");
    std::string dir = std::string(pd ? pd : "C:\\ProgramData") + "\\Epic\\EpicGamesLauncher\\Data\\Manifests\\";
    WIN32_FIND_DATAA f;
    HANDLE h = FindFirstFileA((dir + "*.item").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string j = games::slurp(dir + f.cFileName);
        auto value = [&](const std::string& key) -> std::string {  // "key": "value"
            size_t i = j.find("\"" + key + "\"");
            if (i == std::string::npos) return "";
            i = j.find('"', j.find(':', i));
            std::string v;
            for (i++; i && i < j.size() && j[i] != '"'; i++) {
                if (j[i] == '\\' && i + 1 < j.size()) i++;
                v += j[i];
            }
            return v;
        };
        std::string where = folder(value("InstallLocation")), name = value("DisplayName");
        if (!where.empty() && !name.empty() && isVr(where)) add(out, where, name, "Epic library");
    } while (FindNextFileA(h, &f));
    FindClose(h);
}
// Anything in Windows' installed programs list that ships VR support files (iRacing, for example).
inline void installed(std::vector<games::Game>& out) {
    static const char* const skip[] = {"steam", "oculus", "meta ", "meta quest", "virtual desktop", "driver", "openxr",
                                       "openvr", "mantis", "simhub", "pitool", "pimax", "varjo", "mixed reality"};
    const std::pair<HKEY, REGSAM> places[] = {{HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY}, {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY},
                                              {HKEY_CURRENT_USER, 0}};
    const char* base = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    for (auto& place : places) {
        for (auto& id : subKeys(place.first, base, place.second)) {
            HKEY k;
            if (RegOpenKeyExA(place.first, (std::string(base) + "\\" + id).c_str(), 0, KEY_READ | place.second, &k)) continue;
            std::string name = regText(k, nullptr, "DisplayName"), where = folder(regText(k, nullptr, "InstallLocation"));
            RegCloseKey(k);
            std::string low = games::lower(name), path = games::lower(where);
            bool no = name.empty() || where.size() < 4 || path.find("\\steamapps\\") != std::string::npos ||
                      path.find("\\windows\\") != std::string::npos;
            for (auto s : skip) no |= low.find(s) != std::string::npos;
            if (!no && isVr(where)) add(out, where, name, "Installed program");
        }
    }
}
inline std::vector<games::Game> scan() {
    std::vector<games::Game> out;
    meta(out);
    epic(out);
    installed(out);
    return out;
}
}  // namespace more
