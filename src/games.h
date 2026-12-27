// Per-game on/off list, shared by the app, the OpenXR layer and the SteamVR driver.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace games {
struct Game {
    bool use = true;    // false: this game gets normal tracking
    std::string path;   // an .exe, or a folder ending in a backslash
    std::string name;
    std::string source; // library it was found in (not stored); empty if added or seen in play
    std::string opts;   // per-game settings, "key=value;key=value"
};

inline std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return c == '/' ? '\\' : (char)std::tolower(c); });
    return s;
}
inline bool matches(const Game& g, const std::string& exe) {
    std::string p = lower(g.path), e = lower(exe);
    if (p.empty()) return false;
    return p.back() == '\\' ? e.compare(0, p.size(), p) == 0 : e == p;
}
// Off wins if any entry covering this program is switched off.
inline bool allowed(const std::vector<Game>& list, const std::string& exe) {
    for (auto& g : list)
        if (!g.use && matches(g, exe)) return false;
    return true;
}
inline bool known(const std::vector<Game>& list, const std::string& exe) {
    for (auto& g : list)
        if (matches(g, exe)) return true;
    return false;
}
// The entry that describes this program, or nullptr.
inline const Game* find(const std::vector<Game>& list, const std::string& exe) {
    for (auto& g : list)
        if (matches(g, exe)) return &g;
    return nullptr;
}
inline std::vector<Game> load(const std::string& file) {
    std::vector<Game> out;
    std::ifstream f(file);
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t a = line.find('\t'), b = line.find('\t', a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        Game g;
        g.use = line.substr(0, a) != "0";
        g.path = line.substr(a + 1, b - a - 1);
        size_t c = line.find('\t', b + 1);
        g.name = line.substr(b + 1, c == std::string::npos ? std::string::npos : c - b - 1);
        if (c != std::string::npos) g.opts = line.substr(c + 1);
        out.push_back(g);
    }
    return out;
}
inline bool save(const std::string& file, const std::vector<Game>& list) {
    std::ofstream f(file, std::ios::trunc);
    for (auto& g : list) f << (g.use ? 1 : 0) << '\t' << g.path << '\t' << g.name << '\t' << g.opts << '\n';
    return (bool)f;
}

// Every value of "key" "value" in a Steam .vdf or .acf file.
inline std::vector<std::string> values(const std::string& text, const std::string& key) {
    std::vector<std::string> out;
    const std::string k = "\"" + key + "\"";
    for (size_t i = text.find(k); i != std::string::npos; i = text.find(k, i + 1)) {
        size_t j = i + k.size();
        while (j < text.size() && std::isspace((unsigned char)text[j])) j++;
        if (j >= text.size() || text[j] != '"') continue;
        std::string v;
        for (j++; j < text.size() && text[j] != '"'; j++) {
            if (text[j] == '\\' && j + 1 < text.size()) j++;
            v += text[j];
        }
        out.push_back(v);
    }
    return out;
}
inline std::string slurp(const std::string& file) {
    std::ifstream f(file, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
// Installed Steam games that SteamVR lists as VR titles. `sep` is for testing off Windows.
inline std::vector<Game> steamLibrary(const std::string& steam, char sep = '\\') {
    std::vector<Game> out;
    const std::string s(1, sep);
    std::string manifest = slurp(steam + s + "config" + s + "steamapps.vrmanifest");
    std::vector<std::string> libs = values(slurp(steam + s + "steamapps" + s + "libraryfolders.vdf"), "path");
    libs.push_back(steam);
    std::vector<std::string> done;
    const std::string tag = "steam.app.";
    for (size_t i = manifest.find(tag); i != std::string::npos; i = manifest.find(tag, i + 1)) {
        size_t j = i + tag.size();
        std::string id;
        while (j < manifest.size() && std::isdigit((unsigned char)manifest[j])) id += manifest[j++];
        if (id.empty() || id == "250820" /* SteamVR itself */ ||
            std::find(done.begin(), done.end(), id) != done.end()) continue;
        done.push_back(id);
        for (auto& lib : libs) {
            std::string acf = slurp(lib + s + "steamapps" + s + "appmanifest_" + id + ".acf");
            auto name = values(acf, "name"), dir = values(acf, "installdir");
            if (name.empty() || dir.empty() || dir[0].empty()) continue;
            Game g;
            g.name = name[0];
            g.path = lib + s + "steamapps" + s + "common" + s + dir[0] + s;
            g.source = "Steam library";
            out.push_back(g);
            break;
        }
    }
    return out;
}
// Combines the saved list with the Steam library. A saved .exe inside a Steam folder is folded into it.
inline std::vector<Game> merge(const std::vector<Game>& saved, std::vector<Game> library) {
    std::vector<Game> rest;
    for (auto& g : saved) {
        bool folded = false;
        for (auto& l : library)
            if (matches(l, g.path)) {
                l.use = l.use && g.use;
                if (!g.opts.empty()) l.opts = g.opts;
                folded = true;
                break;
            }
        if (!folded) rest.push_back(g);
    }
    library.insert(library.end(), rest.begin(), rest.end());
    std::sort(library.begin(), library.end(), [](const Game& a, const Game& b) { return lower(a.name) < lower(b.name); });
    return library;
}
// A readable name for a program: its Steam folder if it has one, otherwise the file name.
inline std::string nameFor(const std::string& exe) {
    std::string l = lower(exe);
    size_t c = l.find("\\steamapps\\common\\");
    if (c != std::string::npos) {
        size_t start = c + 18, end = l.find('\\', start);
        if (end != std::string::npos) return exe.substr(start, end - start);
    }
    size_t start = l.find_last_of('\\') + 1, dot = l.find_last_of('.');
    return exe.substr(start, dot != std::string::npos && dot > start ? dot - start : std::string::npos);
}
}  // namespace games
