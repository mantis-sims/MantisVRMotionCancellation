#include "../src/driver.cpp"
#include <cassert>
struct FakeHost { virtual bool Added() { return true; } virtual void Pose(uint32_t d, const vr::DriverPose_t& p, uint32_t) { dev = d; got = p; }
                  uint32_t dev = 99; vr::DriverPose_t got{}; };
static bool near(double a, double b) { return std::fabs(a - b) < 1e-5; }
int main() {
    FakeHost* volatile h = new FakeHost;
    assert(hookHost(h));
    cfg.smooth=0; cfg.waitWorn=0; cfg.delaySeconds = 0; cfg.neckUp = cfg.neckForward = 0;
    vr::DriverPose_t p{}; p.poseIsValid = true; p.result = vr::TrackingResult_Running_OK;
    p.qRotation.w = p.qDriverFromHeadRotation.w = 1; p.vecPosition[1] = 1.2;
    h->Pose(0, p, sizeof p);
    p.vecPosition[0] = 0.4; p.vecPosition[2] = -0.3; p.vecVelocity[0] = 2; p.qRotation.y = 0.3826834; p.qRotation.w = 0.9238795;
    h->Pose(0, p, sizeof p);
    assert(near(h->got.vecPosition[0], 0) && near(h->got.vecPosition[2], 0) && h->got.vecVelocity[0] == 0);
    assert(near(h->got.qRotation.y, p.qRotation.y));
    h->Pose(3, p, sizeof p);  // controllers untouched
    assert(h->dev == 3 && near(h->got.vecPosition[0], 0.4));
    cfg.recentre++; h->Pose(0, p, sizeof p); assert(near(h->got.vecPosition[0], 0.4));
    cfg.enabled = 0; p.vecPosition[0] = 1; h->Pose(0, p, sizeof p); assert(near(h->got.vecPosition[0], 1));
    puts("DRIVER TESTS PASSED");
}
