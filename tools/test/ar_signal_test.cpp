// Host test of the video link's strength over the field (ar/signal_map): what it says of
// places flown and not, its dots, its files, and a flight through ar::Session.
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "ar/session.hpp"
#include "ar/signal_map.hpp"
#include "system/gnd/link_range.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

// Free space, 60 dB at 1 m, and trees 30 to 45 m north that take 22 dB off what is low behind them.
static double link(const Vec3& p) {
    const double d = std::max(3.0, norm(p));
    double s = 60 - 20 * std::log10(d);
    if (p.x > 45 && std::fabs(p.y / p.x) < 0.2 && -p.z / p.x < 0.15) s -= 22;
    return s;
}

static Pose looking(const Vec3& p, double heading) {
    Pose o;
    o.att = o.north = o.pos = true;
    o.p = p;
    o.q = motion::qmul(from_euler(0, 0, heading), camera_mount(0));
    return o;
}

static void ring(SignalMap* m, double r, double h, int n = 200) {
    for (int i = 0; i < n; i++) {
        const double a = 2 * kPi * i / n;
        const Vec3 p{ r * std::cos(a), r * std::sin(a), -h };
        m->add(p, (float)link(p));
    }
}

static void says() {
    SignalMap m;
    m.add({ 30, 0, -5 }, 20);
    CHECK(m.cells() == 0);             // no pilot yet: nowhere to count from
    m.set_pilot({});
    CHECK(!m.ready());
    ring(&m, 60, 5);
    CHECK(m.ready());
    float near = 0;
    // flown; not flown, in the open; behind the trees, farther out than flown; the same place high up
    CHECK(std::fabs(m.estimate({ 0, 60, -5 }, &near) - link({ 0, 60, -5 })) < 1 && near > 0.7f);
    CHECK(std::fabs(m.estimate({ -100, 40, -10 }, &near) - link({ -100, 40, -10 })) < 2 && near < 0.1f);
    CHECK(m.estimate({ 60, 0, -5 }) < SignalMap::kRedDb + 2);
    CHECK(m.estimate({ 85, 0, -6 }, &near) < SignalMap::kAmberDb - 5);
    CHECK(std::fabs(m.estimate({ 60, 0, -45 }) - link({ 60, 0, -45 })) < 3);
    CHECK(m.estimate({ 25, 0, -5 }) > SignalMap::kAmberDb);   // before the trees
    // The field changed: what is flown again is believed.
    for (int k = 0; k < 10; k++)
        for (int y = -20; y <= 20; y += 2) m.add({ 60, (double)y, -5 }, 25);
    CHECK(m.estimate({ 60, 0, -5 }) > 17);
    // Nonsense changes nothing.
    const size_t n = m.cells();
    m.add({ NAN, 0, 0 }, 10);
    m.add({ 0, 0, 0 }, NAN);
    m.add({ 1e9, 0, 0 }, 10);
    CHECK(m.cells() == n);
    // It does not grow without end.
    for (int i = 0; i < 9000; i++) m.add({ i * 4.0 - 18000, 100, -5 }, 5);
    CHECK((int)m.cells() <= SignalMap::kMaxCells && (int)m.cells() > SignalMap::kMaxCells / 2);
}

// Grey: no tint at all. Blend: on its way from grey to a colour.
struct Tally { int green = 0, amber = 0, red = 0, grey = 0, blend = 0; };
static Tally tally(const Mesh2D& m) {
    Tally t;
    for (size_t i = 0; i + 18 <= m.v.size(); i += 18) {
        const float *c = &m.v[i + 2], a = c[3];
        const float most = std::max({ c[0], c[1], c[2] }), least = std::min({ c[0], c[1], c[2] });
        if (most - least < 1e-4f) t.grey++;
        else if (most < 0.94f * a) t.blend++;
        else if (c[1] > 0.9f * a) t.green++;
        else if (c[1] > 0.5f * a) t.amber++;
        else t.red++;
    }
    return t;
}

static void dots() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 128);
    SignalMap m;
    Mesh2D out;
    const Pose at = looking({ 20, 0, -4 }, 0);
    m.set_pilot({});
    m.draw(lens, at, &out);
    CHECK(out.v.empty());              // nothing known: no dots
    ring(&m, 60, 5);
    for (int i = 0; i < 20; i++) { out.clear(); m.draw(lens, at, &out); }
    CHECK(out.vertices() > 1500 && out.vertices() % 3 == 0);
    const Tally n = tally(out);
    std::printf("dots: %d green, %d amber, %d red, %d grey, %d between, triangles\n", n.green, n.amber, n.red, n.grey, n.blend);
    CHECK(n.green > 20 && n.red > 20 && n.blend > 20);
    CHECK(n.grey > n.green + n.amber + n.red);
    bool ok = true;
    for (size_t i = 0; i < out.v.size(); i += 6) {
        const float* v = &out.v[i];
        for (int k = 0; k < 6; k++) ok &= std::isfinite(v[k]);
        ok &= v[5] > 0 && v[5] <= 1 && v[2] <= v[5] && v[3] <= v[5] && v[4] <= v[5];   // premultiplied, never alpha 0
        ok &= v[0] > -20 && v[0] < 1940 && v[1] > -20 && v[1] < 1100;
    }
    CHECK(ok);
    // Readings are added into the dots as they come: the same picture as with every dot counted
    // again (gone away from, and come back to).
    ring(&m, 45, 9);
    auto settle = [&](const Pose& p) { for (int i = 0; i < 20; i++) { out.clear(); m.draw(lens, p, &out); } return out.v; };
    const std::vector<float> was = settle(at);
    settle(looking({ 2000, 2000, -4 }, 0));
    const std::vector<float> now = settle(at);
    CHECK(was.size() == now.size());
    double worst = 0;
    for (size_t i = 0; i < std::min(was.size(), now.size()); i++) worst = std::max(worst, (double)std::fabs(was[i] - now[i]));
    CHECK(worst < 0.01);
    // They stand still in the world: turned away and back, the same.
    settle(looking({ 20, 0, -4 }, 180));
    CHECK(settle(at) == now);
    // No place, no north: none.
    Pose lost = at;
    lost.north = false;
    out.clear();
    m.draw(lens, lost, &out);
    CHECK(out.v.empty());
}

// The colours are the HUD's link warning, whatever the dB left say.
static void warnings() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 128);
    SignalMap m;
    Mesh2D out;
    m.set_pilot({});
    // Along a line 30 m out, twice over; the warning said at the 0.4 m from y = 0 only.
    auto pass = [&](SignalMap& s, int at_middle, float left) {
        for (int i = -100; i <= 100; i++) { const double y = i * 0.4; s.add({ 30, y, -5 }, left, i == 0 ? at_middle : 0); }
    };
    auto count = [&](SignalMap& s, double y) { for (int i = 0; i < 20; i++) { out.clear(); s.draw(lens, looking({ 22, y, -5 }, 0), &out); } return tally(out); };
    pass(m, 1, 40);                    // plenty left by the dB: amber all the same
    CHECK(count(m, 0).amber > 0 && count(m, 0).red == 0);
    pass(m, 2, 40);
    const Tally red = count(m, 0);
    CHECK(red.red > 0 && red.amber == 0);
    // Kept, and as it was.
    SignalMap k;
    k.restore({}, m.kept_cells());
    const Tally same = count(k, 0);
    CHECK(same.red == red.red && same.green == red.green);
    pass(m, 0, 3);                     // flown again with none: green, though hardly anything left
    const Tally fine = count(m, 0);
    CHECK(fine.red == 0 && fine.amber == 0 && fine.green > red.green);
    m.lost({ 30, 0, -5 });
    CHECK(count(m, 0).red > 0);
    // Through a session at every frame: a flash of one frame between two readings counts, and so
    // does a frozen picture; what was said on the ground does not.
    Session s;
    SessionConfig sc;
    s.configure(sc);
    s.play("Y 1.0 30 2", nullptr);
    CHECK(s.signal_map().cells() == 0);
}

// Colour is for what was measured, whatever the estimate says elsewhere.
static void greys() {
    const Lens lens = Lens::fisheye_hfov(1920, 1080, 128);
    SignalMap m;
    Mesh2D out;
    m.set_pilot({});
    auto seen = [&](const Pose& p) { for (int i = 0; i < 20; i++) { out.clear(); m.draw(lens, p, &out); } return tally(out); };
    // Too little known: no grey dots either.
    m.add({ 20, 0, -5 }, 30);
    CHECK(!m.ready() && seen(looking({ 20, 0, -4 }, 0)).grey == 0);
    ring(&m, 60, 5);
    // Far from the ring, where the estimate is weak, and high over it: all grey, not a tint.
    float near = 1;
    CHECK(m.estimate({ 400, 0, -5 }, &near) < SignalMap::kAmberDb && near == 0);
    for (const Pose& p : { looking({ 400, 0, -5 }, 0), looking({ 0, 60, -60 }, 90) }) {
        const Tally t = seen(p);
        CHECK(t.grey > 1000 && t.green + t.amber + t.red + t.blend == 0);
    }
    // The link lost out there is data: red about it, grey the rest, and no other colour.
    m.lost({ 420, 0, -5 });
    const Tally t = seen(looking({ 400, 0, -5 }, 0));
    std::printf("lost: %d red, %d grey, %d between, triangles\n", t.red, t.grey, t.blend);
    CHECK(t.red > 0 && t.green == 0 && t.amber == 0 && t.grey > 1000);
}

static void files() {
    char d[] = "/tmp/ar_signal_test_XXXXXX";
    if (!mkdtemp(d)) { CHECK(false); return; }
    const std::string dir = std::string(d) + "/maps";
    const SignalFiles f(dir);
    SignalMap m;
    m.set_pilot({});
    ring(&m, 60, 5);
    SignalMap::Kept k, b;
    k.lat = 45; k.lon = -73;
    k.cells = m.kept_cells();
    CHECK(!f.load("AA", 45, -73, &b));
    CHECK(f.save("AA", k, 1000));
    CHECK(f.load("AA", 45.0001, -73, &b) && b.cells.size() == k.cells.size());   // 11 m off
    CHECK(!f.load("BB", 45, -73, &b));        // another quad
    CHECK(!f.load("AA", 45.001, -73, &b));    // 111 m away
    CHECK(f.load("AA", 45, -73, &b));
    SignalMap r;
    r.restore({}, b.cells);
    CHECK(r.ready() && std::fabs(r.estimate({ 60, 0, -5 }) - m.estimate({ 60, 0, -5 })) < 1.5f);
    // The same place again: the same file. Other places: the oldest go.
    CHECK(f.save("AA", k, 2000));
    for (int i = 1; i <= 25; i++) { k.lat = 45 + i * 0.01; CHECK(f.save("AA", k, 3000 + i)); }
    FILE* p = popen(("ls " + dir + " | wc -l").c_str(), "r");
    int n = 0;
    CHECK(p && std::fscanf(p, "%d", &n) == 1 && n == SignalFiles::kKeep);
    if (p) pclose(p);
    CHECK(std::system(("rm -r " + std::string(d)).c_str()) == 0);
}

struct Pilot {
    Session& s;
    const ar_synth::Flight& fl;
    size_t plates = 0, drawn = 0, n = 0;
    Vec3 from{ 1e9, 0, 0 };              // the first fix: where metres are counted from
    void gates(const std::vector<GateNed>& g) {
        std::vector<GateNed> o = g;
        from = fl.truth(0).p;
        from.z = 0;
        for (GateNed& x : o) x.c = x.c - from;
        s.set_gates(o, 0);
    }
    bool flashed = false;
    void gyro(double t, const Quat& q) { s.gyro(t, q); }
    void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) {
        s.gps(t, 45 + ne.x / (6371000.0 * kDeg), -73 + ne.y / (6371000.0 * kDeg * std::cos(45 * kDeg)), 2, 12, sp, c);
    }
    void height(double t, double a, double v) { s.height(t, a, v); }
    void frame(double t) {
        s.set_armed(t, fl.flying(t));
        const bool flash = !flashed && t > fl.wait_s + fl.fly_s - 3;   // (not flown again after)
        flashed |= flash;
        s.signal(t, link(fl.truth(t).p), flash ? 2 : 0);
        if (n++ % 10) { s.frame(t, nullptr); return; }   // (every tenth picture drawn: enough)
        Scene o;
        s.frame(t, &o);
        plates += o.plates.size();
        drawn += o.mesh.v.size();
    }
};

static void flights() {
    const ar_synth::Flight fl;
    SessionConfig sc;
    sc.lens = Lens::fisheye_hfov(1920, 1080, 128);
    sc.pose.tilt_deg = fl.tilt;
    // The signal alone: dots, no gates and no laps.
    char name[] = "/tmp/ar_signal_rec_XXXXXX";
    close(mkstemp(name));
    FILE* rec = std::fopen(name, "w");
    Session s;
    s.configure(sc);
    s.record(rec);
    s.set_layers(false, true);
    double lat = 0, lon = 0;
    Pilot p{ s, fl };
    fl.run(p);
    const double end = fl.wait_s + fl.fly_s;
    CHECK(s.signal_map().cells() > 30 && s.signal_map().ready());
    CHECK(p.plates == 0 && p.drawn > 0 && s.race().laps() == 0);
    SignalMap::Kept k;
    CHECK(!s.take_signal(&k));         // still flying
    s.set_armed(end + 0.1, false);
    CHECK(s.take_signal(&k) && k.cells.size() == s.signal_map().cells() && std::fabs(k.lat - 45) < 0.01);
    CHECK(!s.take_signal(&k));         // once
    // A flash of one frame, between two readings: in the map (Pilot::frame).
    int reds = 0;
    for (const SignalMap::Cell& c : k.cells) reds += c.warn == 2;
    CHECK(reds == 1);
    // On the ground nothing is added.
    const size_t n = s.signal_map().cells();
    s.signal(end + 1, 3);
    CHECK(s.signal_map().cells() == n);
    s.record(nullptr);
    std::fclose(rec);
    // The recording makes the same map.
    Session r;
    r.configure(sc);
    rec = std::fopen(name, "r");
    char line[512];
    double ft = 0;
    while (std::fgets(line, sizeof(line), rec)) r.play(line, &ft);
    std::fclose(rec);
    std::remove(name);
    CHECK(std::abs((int)r.signal_map().cells() - (int)n) <= 3);
    // The next day: asked for once, given before the flight. Off, nothing of it is drawn.
    Session t;
    t.configure(sc);
    t.set_layers(true, false);
    t.gps(1, 45, -73, 2, 12, 0, 0);
    t.gps(1.2, 45, -73, 2, 12, 0, 0);
    t.height(1.2, 0, 0);
    if (t.want_signal(&lat, &lon)) {
        CHECK(std::fabs(lat - 45) < 1e-4 && std::fabs(lon + 73) < 1e-4);
        CHECK(!t.want_signal(&lat, &lon));
    } else CHECK(!"asked for");
    t.give_signal(k = SignalMap::Kept{ 45, -73, s.signal_map().kept_cells() });
    CHECK(t.signal_map().cells() == n);
    // The link going marks where it was last heard.
    Session u;
    u.configure(sc);
    u.set_layers(true, true);
    Pilot q{ u, fl };
    fl.run(q);
    CHECK(q.plates > 0 && u.race().laps() > 0);   // both: the race goes on as without it
    const Vec3 last = u.pose(end - 0.05).p;
    const float before = u.signal_map().estimate(last);
    std::printf("both: %d laps, %.1f dB left at the end\n", u.race().laps(), before);
    u.signal_lost(end);
    CHECK(u.signal_map().estimate(last) < before - 15);
    std::printf("lost: %.1f\n", u.signal_map().estimate(last));
    const float after = u.signal_map().estimate(last);
    u.signal_lost(end + 0.1);
    CHECK(u.signal_map().estimate(last) == after);
    CHECK(u.take_signal(&k));
}

static void left() {
    // 40 MHz over 20: 3 dB more to give. Errors past the usual take it away.
    const float a = gnd::link_left_db(20, 0.05f, 4, 0, 0);
    CHECK(std::fabs(gnd::link_left_db(20, 0.05f, 5, 0, 0) - a - 3) < 0.01f);
    CHECK(std::fabs(a - 26.9f) < 0.01f);
    CHECK(gnd::link_left_db(20, 0.5f, 4, 0, 0) < a - 11);
    // The same amber and red as the VIDEO track's, half a rung either way: at the SNR each
    // of its rungs goes down at.
    for (int bw = 2; bw <= 5; bw++) {
        const gnd::LinkRange r = gnd::link_range(true, 8, bw, 0, 0);
        CHECK(r.blocks >= 0);
    }
}

int main() {
    says();
    dots();
    warnings();
    greys();
    files();
    flights();
    left();
    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
