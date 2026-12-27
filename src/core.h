// Shared by the OpenXR layer, the SteamVR driver and the control app.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace q3 {
struct V { float x, y, z; };
struct Q { float x, y, z, w; };
inline V add(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V sub(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V rot(Q q, V v) {
    V u{q.x, q.y, q.z}, t = cross(u, v);
    t = {2 * t.x, 2 * t.y, 2 * t.z};
    V c = cross(u, t);
    return {v.x + q.w * t.x + c.x, v.y + q.w * t.y + c.y, v.z + q.w * t.z + c.z};
}
inline Q yawOnly(Q q) {
    V f = rot(q, {0, 0, -1});
    float yaw = std::atan2(-f.x, -f.z);
    return {0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
}

struct Settings {
    int enabled = 1, recentre = 0, keys = 1, startEnabled = 1;
    int smooth = 1, waitWorn = 1;
    float neckUp = 0.075f, neckForward = 0.080f, delaySeconds = 10.0f;
    float strength = 1.0f;            // share of head movement removed
    float leanZone = 0.0f;            // metres cancelled before a lean shows; 0 = cancel everything
    float deadZone = 0.0f;            // metres tracked normally before the view locks; 0 = off
    float seatUp = 0.0f, seatBack = 0.0f;  // view nudge, metres
};

inline float length(V v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
inline V mul(V v, float k) { return {v.x * k, v.y * k, v.z * k}; }

// Holds the locked head position and returns (fake head - real head).
struct Lock {
    bool have = false, immediate = false;
    V pos{};
    Q yaw{0, 0, 0, 1};
    double first = -1, last = -1;
    int seenEnabled = -1, seenRecentre = -1;
    float blend = 0;          // 0 normal tracking .. 1 locked
    V carry{}, previous{};    // smooths the jump when recentring
    // Switching never moves the view: the offset in use is frozen on unlock and kept on relock.
    V base{};                 // view offset kept while locked
    V loose{};                // view offset used while unlocked
    V looseSeat{}, lastSeat{};
    bool wasLocked = false;
    bool outside = false;     // deadzone: head has left the zone
    V anchor{};               // where it left, relative to the centre
    // headset-worn detection
    V refPos{};
    Q refRot{0, 0, 0, 1};
    double refTime = -1, moved = -1e9;
    // results for beeps and the live graph
    float held = 0;           // how much of the movement is being removed right now
    float headMoved = 0, seenMoved = 0;
    int countdown = 0;
    bool justLocked = false;

    void reset(bool now) {
        have = false; immediate = now; first = -1;
        base = loose = {0, 0, 0};
        wasLocked = outside = false;
    }

    void watchWorn(V head, Q q, double t) {
        float dot = std::fabs(q.x * refRot.x + q.y * refRot.y + q.z * refRot.z + q.w * refRot.w);
        bool changed = refTime >= 0 && (length(sub(head, refPos)) > 0.003f || dot < 0.999990f);  // 3 mm or ~0.5 degrees
        if (changed) moved = t;
        if (refTime < 0 || changed || t - refTime > 1.0) { refPos = head; refRot = q; refTime = t; }
    }

    V update(V head, Q q, double t, const Settings& s, bool hold = false) {
        float dt = last < 0 ? 0.0f : (float)(t - last);
        dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
        if (t > last) last = t;
        justLocked = false;
        countdown = 0;
        const V neck{0, s.neckUp, -s.neckForward};
        if (seenEnabled != -1) {
            if (s.recentre != seenRecentre) {
                reset(true);  // recentre is the one action that is meant to move the view
            } else if (s.enabled && !seenEnabled) {
                if (have && s.deadZone > 0) {
                    // the deadzone keeps its original centre, so no recentre is ever needed
                } else if (have) {   // lock again exactly where the view is now
                    pos = sub(head, sub(rot(q, neck), rot(yaw, neck)));
                    base = sub(loose, looseSeat);
                    blend = hold ? 0.0f : 1.0f;
                } else {
                    immediate = true;
                }
            }
        }
        seenEnabled = s.enabled;
        seenRecentre = s.recentre;

        watchWorn(head, q, t);
        if (s.waitWorn && have && t - moved > 60.0 && moved > -1e8) reset(false);  // headset taken off

        if (s.enabled && !have) {
            if (s.waitWorn && !immediate && t - moved > 3.0) {
                first = -1;
            } else {
                if (first < 0) first = t;
                double left = s.delaySeconds - (t - first);
                if (!immediate && left > 0) {
                    if (left <= 3.0) countdown = (int)std::ceil(left);
                } else {
                    yaw = yawOnly(q);
                    pos = sub(head, sub(rot(q, neck), rot(yaw, neck)));  // no movement at the moment of locking
                    have = true;
                    immediate = false;
                    justLocked = true;
                }
            }
        }

        const bool locked = s.enabled && !hold && have;
        if (wasLocked && !locked) {  // unlocking: stay where we are
            loose = previous;
            looseSeat = lastSeat;
            carry = {0, 0, 0};
            blend = 0;
        }
        wasLocked = locked;
        float step = s.smooth ? dt / 0.35f : 1.0f;
        blend = !locked ? 0.0f : blend + step > 1.0f ? 1.0f : blend + step;
        float eased = blend * blend * (3 - 2 * blend);

        V dev{0, 0, 0}, seat{0, 0, 0}, target = loose;
        bool inZone = true, rejoined = false;
        if (!locked || s.deadZone <= 0) outside = false;
        if (have) {
            dev = sub(sub(head, pos), sub(rot(q, neck), rot(yaw, neck)));
            V cancel = dev;
            float d = length(dev);
            if (s.deadZone > 0) {
                // Tracked normally inside; outside, the view holds where the head left.
                if (locked && !outside && d > s.deadZone) {
                    outside = true;
                    anchor = mul(dev, s.deadZone / d);
                } else if (outside && d < s.deadZone - std::fmin(0.01f, s.deadZone * 0.2f)) {  // margin stops flicker
                    outside = false;
                    rejoined = true;
                }
                cancel = outside ? sub(dev, anchor) : V{0, 0, 0};
                inZone = outside;    // movement is only being removed out here
            } else if (s.leanZone > 0 && d > s.leanZone) {
                cancel = mul(dev, s.leanZone / d);
                inZone = false;
            }
            seat = rot(yaw, {0, s.seatUp, s.seatBack});
            target = add(base, add(mul(cancel, -s.strength), seat));
        }
        lastSeat = seat;
        V shift = add(loose, mul(sub(target, loose), eased));
        if ((justLocked || rejoined) && s.smooth) carry = sub(previous, shift);
        if (!s.smooth) carry = {0, 0, 0};
        shift = add(shift, carry);
        float decay = 1.0f - dt / 0.12f;
        carry = mul(carry, decay > 0 ? decay : 0);
        previous = shift;
        held = inZone ? eased * s.strength : 0.0f;
        headMoved = have ? length(dev) : 0.0f;
        seenMoved = have ? length(sub(add(dev, shift), add(base, mul(seat, eased)))) : 0.0f;
        return shift;
    }
};

#ifdef _WIN32
inline std::string dataDir() {
    const char* l = std::getenv("LOCALAPPDATA");
    std::string d = std::string(l ? l : ".") + "\\MantisHeadTracking";
    CreateDirectoryA(d.c_str(), nullptr);
    return d;
}
inline std::string iniPath() { return dataDir() + "\\settings.ini"; }
inline void writeInt(const char* key, int v) {
    WritePrivateProfileStringA("settings", key, std::to_string(v).c_str(), iniPath().c_str());
}
inline float readFloat(const char* key, float def) {
    char b[32];
    GetPrivateProfileStringA("settings", key, "", b, sizeof b, iniPath().c_str());
    return b[0] ? (float)std::atof(b) : def;
}
inline float readIn(const std::string& section, const char* key, float def) {
    char b[32];
    GetPrivateProfileStringA(section.c_str(), key, "", b, sizeof b, iniPath().c_str());
    return b[0] ? (float)std::atof(b) : def;
}
inline void writeText(const std::string& section, const char* key, const std::string& v) {
    WritePrivateProfileStringA(section.c_str(), key, v.c_str(), iniPath().c_str());
}
// Ini section that remembers the seat position for one game.
inline std::string seatSection(std::string game) {
    for (auto& c : game) c = c == '[' || c == ']' || c == '=' ? '_' : (char)std::tolower((unsigned char)c);
    return "seat " + game;
}
inline std::string currentGame() {
    char b[1024] = {};
    GetPrivateProfileStringA("state", "current_game", "", b, sizeof b, iniPath().c_str());
    return b;
}
// Value from a game's "key=value;key=value" overrides.
inline float option(const std::string& opts, const char* key, float def) {
    const std::string all = ";" + opts, k = ";" + std::string(key) + "=";
    size_t i = all.find(k);
    return i == std::string::npos ? def : (float)std::atof(all.c_str() + i + k.size());
}
// Settings for one game (its overrides on top of the general ones), read now.
inline void read(Settings& s, const std::string& opts, const std::string& game) {
    s.enabled = (int)readFloat("enabled", 1);
    s.keys = (int)readFloat("keyboard", 1);
    s.startEnabled = (int)readFloat("start_enabled", 1);
    s.recentre = (int)readFloat("recentre_count", 0);
    s.smooth = (int)readFloat("smooth", 1);
    s.waitWorn = (int)readFloat("wait_worn", 1);
    bool neck = option(opts, "neck", readFloat("neck_up_m", 0.075f) > 0 ? 1.0f : 0.0f) != 0;
    s.neckUp = neck ? 0.075f : 0.0f;
    s.neckForward = neck ? 0.080f : 0.0f;
    s.delaySeconds = option(opts, "delay", readFloat("start_delay_s", 10.0f));
    s.strength = option(opts, "strength", readFloat("strength", 100.0f)) / 100.0f;
    s.leanZone = option(opts, "lean", readFloat("lean_cm", 0.0f)) / 100.0f;
    // A game with its own settings ignores the general deadzone; only one kind of zone can be on.
    s.deadZone = option(opts, "dead", opts.empty() ? readFloat("dead_cm", 0.0f) : 0.0f) / 100.0f;
    if (s.deadZone > 0) s.leanZone = 0;
    const std::string seat = seatSection(game);
    s.seatUp = readIn(seat, "up", 0.0f);
    s.seatBack = readIn(seat, "back", 0.0f);
}
// Re-reads at most 4 times a second.
inline void reload(Settings& s, const std::string& opts = "", const std::string& game = "") {
    static ULONGLONG next = 0;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 250;
    read(s, opts, game);
}
// True while a hold-to-lean button is down (set by whichever component is reading the wheel).
inline bool holding() {
    static HANDLE e = CreateEventA(nullptr, TRUE, FALSE, "Local\\MantisHT_Hold");
    return e && WaitForSingleObject(e, 0) == WAIT_OBJECT_0;
}
// Each new game or SteamVR session starts in the mode the user chose.
inline void applyStartMode(Settings& s) {
    s.enabled = readFloat("start_enabled", 1) != 0;
    writeInt("enabled", s.enabled);
}
#endif
}  // namespace q3
