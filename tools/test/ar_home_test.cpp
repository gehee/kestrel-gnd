// Host test of the home point (ar/home): where it is from the arming and from Betaflight's
// answers, how it is drawn, and a flight through ar::Session.
#include <cstdio>

#include "ar/home.hpp"
#include "ar/session.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

// What Betaflight says of home from p: whole metres and degrees.
static void answer(const Vec3& p, const Vec3& home, double* dist, double* dir) {
    const Vec3 d = home - p;
    *dist = std::floor(std::hypot(d.x, d.y));
    *dir = std::floor(std::fmod(std::atan2(d.y, d.x) / kDeg + 360, 360));
}

static void tell(Home* h, const Vec3& p, const Vec3& home, int n = 1) {
    double dist, dir;
    answer(p, home, &dist, &dir);
    for (int i = 0; i < n; i++) h->told(p, dist, dir);
}

static void where() {
    Home h;
    CHECK(!h.known());
    for (int i = 0; i < 20; i++) h.told({ 50, 0, -10 }, 0, 0);   // no home in Betaflight
    CHECK(!h.known());
    h.armed({ 10, 20, -1 });
    CHECK(h.known() && norm(h.at() - Vec3{ 10, 20, 0 }) < 1e-9);
    // Answers that agree, all round and far out, leave it where it was armed.
    for (int a = 0; a < 360; a += 7)
        tell(&h, { 10 + 400 * std::cos(a * kDeg), 20 + 400 * std::sin(a * kDeg), -30 }, { 10, 20, 0 });
    CHECK(norm(h.at() - Vec3{ 10, 20, 0 }) < 1e-9);
    // Armed again elsewhere: there. But Betaflight kept the first: back to it, once sure.
    h.armed({ 80, -40, 0 });
    CHECK(norm(h.at() - Vec3{ 80, -40, 0 }) < 1e-9);
    tell(&h, { 80, -40, 0 }, { 10, 20, 0 }, 4);
    CHECK(norm(h.at() - Vec3{ 80, -40, 0 }) < 1e-9);
    tell(&h, { 80, -40, 0 }, { 10, 20, 0 });
    CHECK(norm(h.at() - Vec3{ 10, 20, 0 }) < 4);
    // Nearer answers say it better.
    tell(&h, { 15, 20, -3 }, { 10, 20, 0 });
    CHECK(norm(h.at() - Vec3{ 10, 20, 0 }) < 1.5);
    // Answers here and there are not a place.
    Home w;
    for (int i = 0; i < 50; i++) w.told({ 0, 0, 0 }, 100, i * 90);
    CHECK(!w.known());
    // The goggles on in flight.
    tell(&w, { 200, 100, -20 }, { 0, 0, 0 }, 5);
    CHECK(w.known() && norm(w.at()) < 6);
    w.told({ 0, 0, 0 }, NAN, 0);
    w.armed({ NAN, 0, 0 });
    CHECK(w.known() && finite(w.at()));
}

static void none() {
    Home h;
    h.armed({ 10, 20, 0 });
    for (int i = 0; i < 50; i++) h.told({ 16, 20, -5 }, 0, 0);   // by where it was armed: could be a distance
    CHECK(!h.none_in_fc());
    for (int i = 0; i < 4; i++) h.told({ 40, 20, -5 }, 0, 0);
    CHECK(!h.none_in_fc());
    h.told({ 40, 20, -5 }, 0, 0);
    CHECK(h.none_in_fc() && h.known());
    for (int i = 0; i < 9; i++) h.told({ 11, 20, -5 }, 0, 0);    // back over it: still none
    CHECK(h.none_in_fc());
    tell(&h, { 40, 20, -5 }, { 10, 20, 0 });                      // set since
    CHECK(!h.none_in_fc());
    for (int i = 0; i < 9; i++) h.told({ 40, 20, -5 }, 0, 0);
    CHECK(h.none_in_fc());
    h.armed({ 40, 20, 0 });
    CHECK(!h.none_in_fc());
}

static Pose looking(const Vec3& p, double heading, double pitch = 0) {
    Pose o;
    o.att = o.north = o.pos = true;
    o.p = p;
    o.q = motion::qmul(from_euler(0, pitch, heading), camera_mount(0));
    return o;
}

static void drawn() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 128);
    const SceneState st;
    Scene s;
    build_home(lens, looking({ -60, 0, -6 }, 0), {}, st, &s);
    CHECK(s.home.show && !s.mesh.v.empty());
    CHECK(std::fabs(s.home.dist_m - 60) < 0.01);
    CHECK(std::fabs(s.home.x - 960) < 1 && s.home.y > 300 && s.home.y < 540);
    CHECK(!s.home.none_in_fc);
    Scene w;
    build_home(lens, looking({ -60, 0, -6 }, 0), {}, st, &w, true);
    CHECK(w.home.none_in_fc && w.mesh.v.size() == s.mesh.v.size() && w.mesh.v != s.mesh.v);
    // behind, and to the right: the arrow, and its text, inside the picture on that side
    for (double hd : { 180.0, 270.0, 0.0, 135.0 }) {
        for (double pitch : { 0.0, -40.0, 60.0 }) {
            s.clear();
            build_home(lens, looking({ -60, 0, -6 }, hd, pitch), {}, st, &s);
            CHECK(s.home.show && s.home.x > 100 && s.home.x < 1820 && s.home.y > 0 && s.home.y < 1080);
            for (float v : s.mesh.v) CHECK(std::isfinite(v));
        }
    }
    s.clear();
    build_home(lens, looking({ -60, 0, -6 }, 270), {}, st, &s);
    CHECK(s.home.x > 1500);
    // on it, and with no north: nothing
    s.clear();
    build_home(lens, looking({ 1, 0, -1 }, 0), {}, st, &s);
    Pose p = looking({ -60, 0, -6 }, 0);
    p.north = false;
    build_home(lens, p, {}, st, &s);
    CHECK(!s.home.show && s.mesh.v.empty());
}

struct Feed {
    Session* s;
    bool on = true;
    int shown = 0, frames = 0, k = 0, said = -1;
    bool none = false;    // Betaflight has no home
    int warned = 0;
    bool quiet = false;   // no answers from 20 s on
    double worst = 0;
    Vec3 home;
    const ar_synth::Flight* f;
    void gates(const std::vector<GateNed>&) {}
    void gyro(double t, const Quat& q) { s->gyro(t, q); }
    void fc(double t, double r, double p, double h) { s->fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) { s->gps_ned(t, ne, 2, 14, sp, c); }
    void height(double t, double, double v) { s->height(t, 0, v); }
    void frame(double t) {
        if (t > 3.5) s->set_armed(t, true);
        if (++k % 13 == 0 && !(quiet && t > 20)) {
            double dist, dir;
            answer(f->truth(t - 0.1).p, home, &dist, &dir);
            if (none) dist = dir = 0;
            said = (int)dist;
            const int d = (int)dist, a = (int)dir;
            const uint8_t b[5] = { (uint8_t)d, (uint8_t)(d >> 8), (uint8_t)a, (uint8_t)(a >> 8), 1 };
            s->fc_answer(t, 107, b, 5);
        }
        Scene sc;
        s->frame(t, &sc);
        if (t < 10) return;
        frames++;
        shown += sc.home.show;
        if (s->home().known()) worst = std::max(worst, norm(s->home().at() - home));
        CHECK(sc.race.show == false);
        if (!sc.home.show) return;
        warned += sc.home.none_in_fc;
        // Betaflight's figure as it came; it silent for a while, the pose's
        if (!quiet || t < 20) CHECK(said == 0 || sc.home.dist_m == said);
        else if (t > 23) CHECK(std::fabs(sc.home.dist_m - norm(f->truth(t).p - Vec3{ home.x, home.y, -f->alt })) < 3);
    }
};

static void flown(bool kept, bool layer, bool quiet = false, bool none = false) {
    ar_synth::Flight f;
    f.fly_s = 30;
    Session s;
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(1920, 1080, 128);
    s.configure(c);
    s.set_layers(false, false, layer);
    Feed d;
    d.s = &s;
    d.f = &f;
    d.quiet = quiet;
    d.none = none;
    d.home = f.truth(0).p;
    if (kept) d.home = { -90, 30, 0 };   // Betaflight has it from an earlier arming
    d.home.z = 0;
    f.run(d);
    CHECK(s.home().known());
    CHECK(none ? d.warned > d.shown * 0.9 : d.warned == 0);
    CHECK(d.worst < (kept ? 8 : 1.5));
    CHECK(d.frames > 100 && (layer ? d.shown > d.frames * 0.8 : d.shown == 0));
    s.set_quad(40, Learned());
    CHECK(!s.home().known());
}

int main() {
    where();
    none();
    drawn();
    flown(false, true);
    flown(true, true);
    flown(false, false);
    flown(false, true, true);
    flown(false, true, false, true);
    std::printf(fails ? "%d FAILED\n" : "ar_home_test: ok\n", fails);
    return fails ? 1 : 0;
}
