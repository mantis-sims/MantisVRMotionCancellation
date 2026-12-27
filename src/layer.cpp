// Mantis VR Motion Cancellation Tool - OpenXR API layer: keeps head rotation, locks head position.
#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>
#include "core.h"
#ifdef _WIN32
#include "input.h"
#include "live.h"
#endif
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif

namespace {
using XV = XrVector3f;
using V = XrVector3f;
using Q = XrQuaternionf;
q3::V in(XV v) { return {v.x, v.y, v.z}; }
q3::Q in(XrQuaternionf q) { return {q.x, q.y, q.z, q.w}; }
XV out(q3::V v) { return {v.x, v.y, v.z}; }
XV add(XV a, XV b) { return out(q3::add(in(a), in(b))); }
XV sub(XV a, XV b) { return out(q3::sub(in(a), in(b))); }
XV rot(XrQuaternionf q, XV v) { return out(q3::rot(in(q), in(v))); }

q3::Settings cfg;
q3::Lock lock_;
std::string gameOpts, gameKey;  // per-game settings
bool passThrough = false;  // true when the SteamVR driver already handles this session

FILE* logFile = nullptr;
void logLine(const char* s) {
    if (logFile) { std::fprintf(logFile, "%s\n", s); std::fflush(logFile); }
}

// ---------- state ----------
#define FUNCS(X) X(DestroyInstance) X(CreateSession) X(DestroySession) X(CreateReferenceSpace) X(DestroySpace) \
    X(LocateSpace) X(LocateViews) X(EndFrame) X(PollEvent) X(GetInstanceProperties)
PFN_xrGetInstanceProcAddr nextGipa = nullptr;
#define DECL(n) PFN_xr##n next##n = nullptr;
FUNCS(DECL)
PFN_xrLocateSpaces nextLocateSpaces = nullptr;
PFN_xrLocateSpaces nextLocateSpacesKHR = nullptr;

std::recursive_mutex mtx;
XrSession session = XR_NULL_HANDLE;
XrSpace myView = XR_NULL_HANDLE, myLocal = XR_NULL_HANDLE;
std::map<XrSpace, XrReferenceSpaceType> refSpaces;
std::deque<std::pair<XrTime, V>> history;  // shift applied for each display time, in myLocal

bool isView(XrSpace s) {
    auto i = refSpaces.find(s);
    return i != refSpaces.end() && i->second == XR_REFERENCE_SPACE_TYPE_VIEW;
}
bool isWorld(XrSpace s) {
    auto i = refSpaces.find(s);
    return i != refSpaces.end() && i->second != XR_REFERENCE_SPACE_TYPE_VIEW;
}

// Shift (fake head - real head) in myLocal coordinates.
V shiftLocal(XrTime time) {
    V zero{0, 0, 0};
    if (passThrough || !myView || !myLocal) return zero;
    XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(nextLocateSpace(myView, myLocal, time, &head))) return zero;
    const XrSpaceLocationFlags need = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
                                      XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    if ((head.locationFlags & need) != need) return zero;
    bool hold = false;
#ifdef _WIN32
    hold = q3::holding();
#endif
    V shift = out(lock_.update(in(head.pose.position), in(head.pose.orientation), time * 1e-9, cfg, hold));
    if (lock_.justLocked) logLine("Head position locked");
#ifdef _WIN32
    live::publish(lock_.headMoved, lock_.seenMoved);
    input::cue(lock_.countdown, lock_.justLocked);
#endif
    return shift;
}

// Re-express a myLocal vector in another space.
bool toSpace(XrSpace space, XrTime time, V v, V& out) {
    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(nextLocateSpace(myLocal, space, time, &loc)) ||
        !(loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) return false;
    out = rot(loc.pose.orientation, v);
    return true;
}

void remember(XrTime time, V shift) {
    for (auto& h : history)
        if (h.first == time) { h.second = shift; return; }
    history.push_back({time, shift});
    if (history.size() > 64) history.pop_front();
}

V shiftIn(XrSpace space, XrTime time) {
    V s = shiftLocal(time), out{0, 0, 0};
    remember(time, s);
    if (!myLocal || !toSpace(space, time, s, out)) return {0, 0, 0};
    return out;
}

void adjust(XrSpace space, XrSpace base, XrTime time, XrPosef& pose, XrSpaceLocationFlags flags) {
    if (!(flags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) return;
    if (isView(space) && isWorld(base)) {
        pose.position = add(pose.position, shiftIn(base, time));
    } else if (isWorld(space) && isView(base)) {
        pose.position = sub(pose.position, rot(pose.orientation, shiftIn(space, time)));
    }
}

// ---------- hooks ----------
XRAPI_ATTR XrResult XRAPI_CALL hkDestroyInstance(XrInstance i) {
#ifdef _WIN32
    input::stop();
#endif
    return nextDestroyInstance(i);
}

XRAPI_ATTR XrResult XRAPI_CALL hkCreateSession(XrInstance i, const XrSessionCreateInfo* ci, XrSession* s) {
    XrResult r = nextCreateSession(i, ci, s);
    if (XR_FAILED(r)) return r;
    std::lock_guard<std::recursive_mutex> l(mtx);
    session = *s;
    XrReferenceSpaceCreateInfo info{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    info.poseInReferenceSpace.orientation.w = 1;
    info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    XrResult a = nextCreateReferenceSpace(*s, &info, &myView);
    info.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    XrResult b = nextCreateReferenceSpace(*s, &info, &myLocal);
    if (XR_FAILED(a) || XR_FAILED(b)) { myView = myLocal = XR_NULL_HANDLE; logLine("Could not create spaces"); }
    lock_ = q3::Lock{};
    passThrough = false;
#ifdef _WIN32
    char exe[1024] = {};
    GetModuleFileNameA(nullptr, exe, sizeof exe);
    const std::string listFile = q3::dataDir() + "\\games.txt";
    auto list = games::load(listFile);
    if (!games::known(list, exe) && games::lower(exe).find("\\steamvr\\") == std::string::npos) {
        list.push_back({true, exe, games::nameFor(exe)});  // appears on the Games tab
        games::save(listFile, list);
    }
    const bool gameOff = !games::allowed(list, exe);
    if (gameOff) logLine("This game is switched off on the Games tab: normal tracking");
    else q3::applyStartMode(cfg);
    const games::Game* entry = games::find(list, exe);
    gameKey = entry ? entry->path : std::string(exe);
    gameOpts = entry ? entry->opts : "";
    q3::read(cfg, gameOpts, gameKey);
    XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(nextGetInstanceProperties(i, &props))) {
        logLine(props.runtimeName);
        HANDLE drv = OpenMutexA(SYNCHRONIZE, FALSE, "Local\\MantisHT_SteamVR");
        if (drv) {
            CloseHandle(drv);
            if (std::strstr(props.runtimeName, "SteamVR")) {
                passThrough = true;
                logLine("SteamVR driver is active, layer standing down");
            }
        }
    }
    if (gameOff) passThrough = true;
    if (!passThrough) {
        q3::writeText("state", "current_game", gameKey);
        input::start();
    }
    static HANDLE marker = nullptr;
    if (!passThrough && !marker) marker = CreateMutexA(nullptr, FALSE, "Local\\MantisHT_OpenXR");
#endif
    history.clear();
    logLine("Session started");
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL hkDestroySession(XrSession s) {
    {
        std::lock_guard<std::recursive_mutex> l(mtx);
        if (s == session) {
            session = XR_NULL_HANDLE;
            myView = myLocal = XR_NULL_HANDLE;  // destroyed with the session
            refSpaces.clear();
            history.clear();
        }
    }
    return nextDestroySession(s);
}

XRAPI_ATTR XrResult XRAPI_CALL hkCreateReferenceSpace(XrSession s, const XrReferenceSpaceCreateInfo* ci, XrSpace* out) {
    XrResult r = nextCreateReferenceSpace(s, ci, out);
    if (XR_SUCCEEDED(r)) {
        std::lock_guard<std::recursive_mutex> l(mtx);
        refSpaces[*out] = ci->referenceSpaceType;
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL hkDestroySpace(XrSpace s) {
    { std::lock_guard<std::recursive_mutex> l(mtx); refSpaces.erase(s); }
    return nextDestroySpace(s);
}

XRAPI_ATTR XrResult XRAPI_CALL hkLocateSpace(XrSpace space, XrSpace base, XrTime time, XrSpaceLocation* loc) {
    XrResult r = nextLocateSpace(space, base, time, loc);
    if (XR_FAILED(r)) return r;
    std::lock_guard<std::recursive_mutex> l(mtx);
    adjust(space, base, time, loc->pose, loc->locationFlags);
    if (!passThrough && lock_.held > 0 && isView(space) && isWorld(base))
        for (auto* n = (XrBaseOutStructure*)loc->next; n; n = n->next)
            if (n->type == XR_TYPE_SPACE_VELOCITY) {
                XrVector3f& v = ((XrSpaceVelocity*)n)->linearVelocity;
                v = out(q3::mul(in(v), 1.0f - lock_.held));
            }
    return r;
}

XrResult locateSpacesCommon(PFN_xrLocateSpaces next, XrSession s, const XrSpacesLocateInfo* info, XrSpaceLocations* out) {
    XrResult r = next(s, info, out);
    if (XR_FAILED(r)) return r;
    std::lock_guard<std::recursive_mutex> l(mtx);
    for (uint32_t i = 0; i < info->spaceCount && i < out->locationCount; i++)
        adjust(info->spaces[i], info->baseSpace, info->time, out->locations[i].pose, out->locations[i].locationFlags);
    return r;
}
XRAPI_ATTR XrResult XRAPI_CALL hkLocateSpaces(XrSession s, const XrSpacesLocateInfo* i, XrSpaceLocations* o) {
    return locateSpacesCommon(nextLocateSpaces, s, i, o);
}
XRAPI_ATTR XrResult XRAPI_CALL hkLocateSpacesKHR(XrSession s, const XrSpacesLocateInfo* i, XrSpaceLocations* o) {
    return locateSpacesCommon(nextLocateSpacesKHR, s, i, o);
}

XRAPI_ATTR XrResult XRAPI_CALL hkLocateViews(XrSession s, const XrViewLocateInfo* info, XrViewState* state,
                                             uint32_t cap, uint32_t* count, XrView* views) {
    XrResult r = nextLocateViews(s, info, state, cap, count, views);
    if (XR_FAILED(r) || cap == 0 || !views) return r;
    std::lock_guard<std::recursive_mutex> l(mtx);
    if (!isWorld(info->space) || !(state->viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT)) return r;
    V d = shiftIn(info->space, info->displayTime);
    for (uint32_t i = 0; i < *count; i++) views[i].pose.position = add(views[i].pose.position, d);
    return r;
}

// Undo the shift on submitted layers so the headset's reprojection stays head-locked in position.
XRAPI_ATTR XrResult XRAPI_CALL hkEndFrame(XrSession s, const XrFrameEndInfo* info) {
    std::unique_lock<std::recursive_mutex> l(mtx);
#ifdef _WIN32
    if (!passThrough) q3::reload(cfg, gameOpts, gameKey);
#endif
    V local{0, 0, 0};
    bool found = false;
    for (auto& h : history)
        if (h.first == info->displayTime) { local = h.second; found = true; }
    if (!found && !history.empty()) local = history.back().second;

    std::vector<const XrCompositionLayerBaseHeader*> layers(info->layers, info->layers + info->layerCount);
    std::deque<XrCompositionLayerProjection> proj;
    std::deque<std::vector<XrCompositionLayerProjectionView>> projViews;
    std::deque<XrCompositionLayerQuad> quads;
    for (auto& layer : layers) {
        if (!layer || !myLocal || !isWorld(layer->space)) continue;
        V d;
        if (!toSpace(layer->space, info->displayTime, local, d)) continue;
        if (layer->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            proj.push_back(*(const XrCompositionLayerProjection*)layer);
            auto& p = proj.back();
            projViews.emplace_back(p.views, p.views + p.viewCount);
            for (auto& v : projViews.back()) v.pose.position = sub(v.pose.position, d);
            p.views = projViews.back().data();
            layer = (const XrCompositionLayerBaseHeader*)&p;
        } else if (layer->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
            quads.push_back(*(const XrCompositionLayerQuad*)layer);
            quads.back().pose.position = sub(quads.back().pose.position, d);
            layer = (const XrCompositionLayerBaseHeader*)&quads.back();
        }
    }
    XrFrameEndInfo copy = *info;
    copy.layers = layers.data();
    l.unlock();
    return nextEndFrame(s, &copy);
}

XRAPI_ATTR XrResult XRAPI_CALL hkPollEvent(XrInstance i, XrEventDataBuffer* e) {
    XrResult r = nextPollEvent(i, e);
    if (r == XR_SUCCESS && e->type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
        std::lock_guard<std::recursive_mutex> l(mtx);
        lock_.reset(true);  // headset was recentred
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL hkGetInstanceProcAddr(XrInstance inst, const char* name, PFN_xrVoidFunction* fn) {
    XrResult r = nextGipa(inst, name, fn);
    if (XR_FAILED(r)) return r;
#define HOOK(n) if (!std::strcmp(name, "xr" #n)) *fn = reinterpret_cast<PFN_xrVoidFunction>(hk##n);
    HOOK(DestroyInstance) HOOK(CreateSession) HOOK(DestroySession) HOOK(CreateReferenceSpace) HOOK(DestroySpace)
    HOOK(LocateSpace) HOOK(LocateViews) HOOK(EndFrame) HOOK(PollEvent)
    if (!std::strcmp(name, "xrLocateSpaces")) {
        nextLocateSpaces = reinterpret_cast<PFN_xrLocateSpaces>(*fn);
        *fn = reinterpret_cast<PFN_xrVoidFunction>(hkLocateSpaces);
    }
    if (!std::strcmp(name, "xrLocateSpacesKHR")) {
        nextLocateSpacesKHR = reinterpret_cast<PFN_xrLocateSpaces>(*fn);
        *fn = reinterpret_cast<PFN_xrVoidFunction>(hkLocateSpacesKHR);
    }
    return r;
}

XRAPI_ATTR XrResult XRAPI_CALL createLayerInstance(const XrInstanceCreateInfo* ci, const XrApiLayerCreateInfo* li,
                                                   XrInstance* inst) {
    if (!li || !li->nextInfo) return XR_ERROR_INITIALIZATION_FAILED;
    nextGipa = li->nextInfo->nextGetInstanceProcAddr;
    XrApiLayerCreateInfo down = *li;
    down.nextInfo = li->nextInfo->next;
    XrResult r = li->nextInfo->nextCreateApiLayerInstance(ci, &down, inst);
    if (XR_FAILED(r)) return r;
#ifdef _WIN32
    if (!logFile) logFile = std::fopen((q3::dataDir() + "\\openxr.log").c_str(), "w");
#endif
#define LOAD(n) nextGipa(*inst, "xr" #n, reinterpret_cast<PFN_xrVoidFunction*>(&next##n));
    FUNCS(LOAD)
    logLine("Mantis VR Motion Cancellation layer loaded");
    logLine(ci->applicationInfo.applicationName);
    return r;
}
}  // namespace

extern "C" EXPORT XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(const XrNegotiateLoaderInfo* li, const char*,
                                                                         XrNegotiateApiLayerRequest* req) {
    if (!li || !req || li->minInterfaceVersion > XR_CURRENT_LOADER_API_LAYER_VERSION ||
        li->maxInterfaceVersion < XR_CURRENT_LOADER_API_LAYER_VERSION)
        return XR_ERROR_INITIALIZATION_FAILED;
    req->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    req->layerApiVersion = XR_CURRENT_API_VERSION;
    req->getInstanceProcAddr = hkGetInstanceProcAddr;
    req->createApiLayerInstance = createLayerInstance;
    return XR_SUCCESS;
}
