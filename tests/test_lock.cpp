#include "../src/core.h"
#include <cassert>
using namespace q3;
static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
int main() {
    const Q q{0, 0, 0, 1};
    Settings s; s.neckUp = s.neckForward = 0; s.delaySeconds = 0; s.waitWorn = 0; s.smooth = 0;
    {   // strength and lean zone
        Lock l; l.update({0, 1, 0}, q, 0, s);
        s.strength = 0.8f; assert(near(l.update({0.1f, 1, 0}, q, .01, s).x, -0.08f));
        s.strength = 1; s.leanZone = 0.15f;
        assert(near(l.update({0.1f, 1, 0}, q, .02, s).x, -0.1f));   // inside the zone: cancelled
        assert(near(l.update({0.4f, 1, 0}, q, .03, s).x, -0.15f));  // past it: the lean shows
        assert(l.held == 0); s.leanZone = 0;
        s.seatUp = 0.05f; assert(near(l.update({0, 1, 0}, q, .04, s).y, 0.05f)); s.seatUp = 0;
    }
    {   // smooth switching and hold-to-lean
        s.smooth = 1; Lock l; double t = 0;
        for (; t < 1; t += .01) l.update({0, 1, 0}, q, t, s);
        for (; t < 2; t += .01) l.update({0.1f, 1, 0}, q, t, s);
        float prev = l.update({0.1f, 1, 0}, q, t, s).x; assert(near(prev, -0.1f));
        auto run = [&](float head, bool hold) {             // one second; returns view = head + shift
            float x = 0;
            for (double e = t + 1; t < e; t += .01) x = head + l.update({head, 1, 0}, q, t, s, hold).x;
            return x;
        };
        auto at = [&](float head, bool hold) { t += .01; return head + l.update({head, 1, 0}, q, t, s, hold).x; };
        assert(near(at(0.1f, true), 0));                    // pressing lean: no movement
        assert(near(run(0.1f, true), 0));
        assert(near(run(0.3f, true), 0.2f));                // leaning is tracked from there
        float view = at(0.3f, false), biggest = 0, was = view;
        assert(std::fabs(view - 0.2f) < 0.01f);             // release glides, no jump
        for (double e = t + 1; t < e; t += .01) {
            view = 0.3f + l.update({0.3f, 1, 0}, q, t, s).x;
            biggest = std::fmax(biggest, std::fabs(view - was)); was = view;
        }
        assert(near(view, 0) && biggest < 0.012f);          // back to the driving position
        run(0.1f, true); assert(near(run(0.1f, false), 0)); // press and release without moving

        s.enabled = 0; assert(near(at(0.1f, false), 0));    // switch off: no movement
        assert(near(run(0.25f, false), 0.15f));
        s.enabled = 1; assert(near(at(0.25f, false), 0.15f));  // switch on: no movement
        assert(near(run(0.4f, false), 0.15f));              // and locked there
        for (int i = 0; i < 3; i++) { s.enabled = 0; assert(near(at(0.4f, false), 0.15f)); s.enabled = 1; assert(near(at(0.4f, false), 0.15f)); }
        s.strength = 0.6f; s.leanZone = 0.05f; s.enabled = 0;
        float a0 = at(0.4f, false); s.enabled = 1; assert(near(at(0.4f, false), a0));
        s.strength = 1; s.leanZone = 0;

        s.recentre++; float x = at(0.4f, false); assert(std::fabs(x - a0) < 0.05f);  // recentre glides
        assert(near(run(0.4f, false), 0.4f));               // to the real position
    }
    {   // deadzone: tracked inside, held where you leave, original view on return
        Settings z; z.neckUp = z.neckForward = 0; z.delaySeconds = 0; z.waitWorn = 0; z.deadZone = 0.1f;
        Lock l; double t = 0;
        auto at = [&](float x) { t += .01; return x + l.update({x, 1, 0}, q, t, z).x; };
        auto run = [&](float x) { float v = 0; for (int i = 0; i < 100; i++) v = at(x); return v; };
        run(0);
        assert(near(run(0.06f), 0.06f) && l.held == 0);     // inside: normal tracking
        assert(near(run(0.12f), 0.1f));                     // crossing: holds at the edge
        assert(near(run(0.3f), 0.1f) && l.held == 1);      // further out: view stays put
        float was = run(0.3f), biggest = 0;
        for (int i = 29; i >= 0; i--) { float v = at(0.01f * i); biggest = std::fmax(biggest, std::fabs(v - was)); was = v; }
        assert(biggest < 0.03f);                            // comes back without a snap
        assert(near(run(0), 0));                            // centred again, no recentre needed
        run(0.3f); z.enabled = 0; run(0.02f); z.enabled = 1;
        assert(near(run(0.02f), 0.02f) && near(run(0), 0));  // switched off and on while outside
        z.enabled = 0; run(0.05f); z.enabled = 1; assert(near(at(0.05f), 0.05f));  // inside: no movement
        assert(near(run(-0.3f), -0.1f));                    // works in every direction
        z.deadZone = 0.02f; run(0); assert(near(run(0.015f), 0.015f) && near(run(0.1f), 0.02f) && near(run(0), 0));  // smallest zone
    }
    {   // looking down while switching must not move the view either
        Settings n; n.delaySeconds = 0; n.waitWorn = 0; n.smooth = 0;
        const Q down{-0.2588f, 0, 0, 0.9659f};
        Lock l; V a = l.update({0, 1, 0}, down, 0, n); assert(near(length(a), 0));
        V b = l.update({0.05f, 1.02f, 0}, down, .01, n);
        n.enabled = 0; V c = l.update({0.05f, 1.02f, 0}, down, .02, n); assert(near(b.x, c.x) && near(b.y, c.y) && near(b.z, c.z));
        n.enabled = 1; V d = l.update({0.05f, 1.02f, 0}, down, .03, n); assert(near(d.x, c.x) && near(d.y, c.y) && near(d.z, c.z));
    }
    {   // waits for the headset to be worn, then counts down
        s.smooth = 0; s.waitWorn = 1; s.delaySeconds = 5; Lock l; double t = 0;
        for (; t < 30; t += .02) l.update({0, 0.7f, 0}, q, t, s);
        assert(!l.have);                                            // lying still on the desk
        bool counted = false;
        for (double e = t + 7; t < e; t += .02) {
            l.update({0.01f * (float)std::sin(t * 7), 1.2f, 0}, q, t, s);
            counted |= l.countdown == 3;
        }
        assert(l.have && counted && near(l.pos.y, 1.2f));
    }
    puts("LOCK TESTS PASSED");
}
