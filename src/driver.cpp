// SteamVR driver: hooks the pose submission used by every headset driver and locks HMD position.
#include <openvr_driver.h>
#include "core.h"
#ifdef _WIN32
#include "input.h"
#include "live.h"
#endif
#include <chrono>
#include <cstring>
#include <mutex>
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#include <sys/mman.h>
#include <unistd.h>
#define EXPORT
#endif

namespace {
using PoseFn = void (*)(void* self, uint32_t device, const vr::DriverPose_t& pose, uint32_t size);
struct Hook { void** slot; PoseFn original; };
Hook hooks[2];
int hookCount = 0;
std::mutex mtx;
q3::Settings cfg;
q3::Lock lockState;

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
q3::Q mul(vr::HmdQuaternion_t a, vr::HmdQuaternion_t b) {
    return {float(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y), float(a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x),
            float(a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w), float(a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z)};
}

void modify(vr::DriverPose_t& p) {
    std::lock_guard<std::mutex> l(mtx);
    bool hold = false;
#ifdef _WIN32
    static input::Scene scene;
    input::updateScene(scene);
    q3::reload(cfg, scene.opts, scene.key);
    if (scene.off) { lockState.reset(false); return; }
    hold = q3::holding();
#endif
    if (!p.poseIsValid || p.result != vr::TrackingResult_Running_OK) return;
    q3::Q qr{float(p.qRotation.x), float(p.qRotation.y), float(p.qRotation.z), float(p.qRotation.w)};
    q3::V offset = q3::rot(qr, {float(p.vecDriverFromHeadTranslation[0]), float(p.vecDriverFromHeadTranslation[1]),
                                float(p.vecDriverFromHeadTranslation[2])});
    q3::V head = q3::add({float(p.vecPosition[0]), float(p.vecPosition[1]), float(p.vecPosition[2])}, offset);
    q3::V d = lockState.update(head, mul(p.qRotation, p.qDriverFromHeadRotation), now(), cfg, hold);
#ifdef _WIN32
    live::publish(lockState.headMoved, lockState.seenMoved);
    input::cue(lockState.countdown, lockState.justLocked);
#endif
    p.vecPosition[0] += d.x;
    p.vecPosition[1] += d.y;
    p.vecPosition[2] += d.z;
    for (int i = 0; i < 3; i++) {
        p.vecVelocity[i] *= 1.0 - lockState.held;
        p.vecAcceleration[i] *= 1.0 - lockState.held;
    }
}

template <int N>
void hooked(void* self, uint32_t device, const vr::DriverPose_t& pose, uint32_t size) {
    if (device == vr::k_unTrackedDeviceIndex_Hmd && size == sizeof(vr::DriverPose_t)) {
        vr::DriverPose_t copy = pose;
        modify(copy);
        hooks[N].original(self, device, copy, size);
    } else {
        hooks[N].original(self, device, pose, size);
    }
}

bool writeSlot(void** slot, void* value) {
#ifdef _WIN32
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &old);
#else
    long page = sysconf(_SC_PAGESIZE);
    if (mprotect((void*)((uintptr_t)slot & ~(uintptr_t)(page - 1)), page, PROT_READ | PROT_WRITE)) return false;
    *slot = value;
#endif
    return true;
}

// TrackedDevicePoseUpdated is the second entry in the IVRServerDriverHost vtable.
bool hookHost(void* host) {
    if (!host || hookCount >= 2) return false;
    void** slot = *reinterpret_cast<void***>(host) + 1;
    for (int i = 0; i < hookCount; i++)
        if (hooks[i].slot == slot) return true;
    PoseFn mine = hookCount == 0 ? &hooked<0> : &hooked<1>;
    hooks[hookCount] = {slot, reinterpret_cast<PoseFn>(*slot)};
    if (!writeSlot(slot, reinterpret_cast<void*>(mine))) return false;
    hookCount++;
    return true;
}

class Provider : public vr::IServerTrackedDeviceProvider {
#ifdef _WIN32
    HANDLE marker = nullptr;
#endif
    vr::EVRInitError Init(vr::IVRDriverContext* ctx) override {
        VR_INIT_SERVER_DRIVER_CONTEXT(ctx);
        bool ok = false;
        for (const char* v : {"IVRServerDriverHost_006", "IVRServerDriverHost_005"}) {
            vr::EVRInitError e = vr::VRInitError_None;
            void* host = ctx->GetGenericInterface(v, &e);
            if (e == vr::VRInitError_None) ok = hookHost(host) || ok;
        }
        vr::VRDriverLog()->Log(ok ? "MantisHT: pose hook installed\n" : "MantisHT: could not hook\n");
        if (!ok) return vr::VRInitError_Init_InterfaceNotFound;
        lockState = q3::Lock{};
#ifdef _WIN32
        marker = CreateMutexA(nullptr, FALSE, "Local\\MantisHT_SteamVR");
        q3::applyStartMode(cfg);
        input::watchGames = true;
        input::start();
#endif
        return vr::VRInitError_None;
    }
    void Cleanup() override {
        for (int i = 0; i < hookCount; i++) writeSlot(hooks[i].slot, reinterpret_cast<void*>(hooks[i].original));
        hookCount = 0;
#ifdef _WIN32
        input::stop();
        if (marker) CloseHandle(marker);
        marker = nullptr;
#endif
        VR_CLEANUP_SERVER_DRIVER_CONTEXT();
    }
    const char* const* GetInterfaceVersions() override { return vr::k_InterfaceVersions; }
    void RunFrame() override {}
    bool ShouldBlockStandbyMode() override { return false; }
    void EnterStandby() override {}
    void LeaveStandby() override {}
} provider;
}  // namespace

extern "C" EXPORT void* HmdDriverFactory(const char* name, int* code) {
    if (!std::strcmp(name, vr::IServerTrackedDeviceProvider_Version)) return &provider;
    if (code) *code = vr::VRInitError_Init_InterfaceNotFound;
    return nullptr;
}
