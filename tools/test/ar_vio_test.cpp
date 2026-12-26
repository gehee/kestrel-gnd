// Host test of the place without a GPS (ar/vio), and of a session that goes by it: pictures of a
// made-up field from where a made-up quad truly is, and what its flight controller would answer.
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include "ar/session.hpp"
#include "ar/solve.hpp"
#include "tools/test/ar_quad.hpp"

using namespace ar;
using namespace ar_quad;

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

namespace {

struct Flight {
    double sideways = 0, height = 0, turn = 0, jump = 0;   // the worst of it
    int seen = 0, known = 0, drawn = 0, most = 0;
    double low = 1e9;
    VioFlight::Word word = VioFlight::kOk;
};

SessionConfig config() {
    SessionConfig c;
    c.lens = Lens::fisheye_hfov(kW, kH, 127);
    c.pose.tilt_deg = kTilt + 3;       // (not quite how it sits)
    return c;
}

// 15 pictures a second to the eye, 60 drawn. gone: no picture and no answers between the two.
Flight fly(Session& s, double arm, double until, double gone0 = 1e9, double gone1 = 1e9) {
    static const ar_field::World world;
    Flight o;
    Quad q{ &s };
    VioFlight eye;
    std::vector<uint8_t> grey;
    Extras x;
    x.game = GameId::kPopup;
    x.coin_files = x.area_files = true;
    s.set_layers(false, false, false);
    s.set_extras(x);
    Scene scene;
    Pose before;
    for (int i = 0; i / 60.0 < until; i++) {
        const double t = i / 60.0;
        if (t >= gone0 && t < gone1) { q.k = (int)(t * 75); before = Pose(); continue; }
        q.until(t);
        s.set_armed(t, t >= arm);
        if (i % 4 == 0) {
            shoot(world, t, i, &grey);
            VioFeed f;
            s.take_feed(t, &f);
            f.lens_known = true;
            const VioFlight::Out r = eye.step(f, grey.data(), nullptr, kW, kH, Lens::fisheye_hfov(kW, kH, 127), t);
            s.vio(r.s, r.flight);
            o.word = r.word;
        }
        s.set_need(t, o.word == VioFlight::kOk ? Need::kNone : o.word == VioFlight::kStill ? Need::kStill : Need::kLost, 0);
        const Pose p = s.pose(t), r = truth(t);
        s.frame(t, &scene);
        o.drawn += scene.world;
        if (const Game* g = s.games().game()) {
            Vec3 to[2];
            const int n = g->targets(to, 2);
            o.most = std::max(o.most, n);
            for (int j = 0; j < n; j++) o.low = std::min(o.low, -to[j].z);
        }
        if (t < arm) continue;
        o.seen++;
        if (!p.pos) { before = p; continue; }
        o.known++;
        const Vec3 d = p.p - r.p, f = p.forward(), g = r.forward();
        o.sideways = std::max(o.sideways, std::hypot(d.x, d.y));
        o.height = std::max(o.height, std::fabs(d.z));
        o.turn = std::max(o.turn, std::acos(std::min(1.0, dot(f, g))) / kDeg);
        if (before.pos) o.jump = std::max(o.jump, norm(p.p - before.p - (r.p - truth(t - 1 / 60.0).p)));
        before = p;
    }
    return o;
}

void say(const char* what, const Flight& f) {
    std::printf("  %s: %.2f m sideways, %.2f m of height, %.2f degrees at the worst; %.0f mm from one picture to the next; known in %d of %d, drawn in %d\n",
                what, f.sideways, f.height, f.turn, f.jump * 1e3, f.known, f.seen, f.drawn);
}

void whole_flight() {
    char path[] = "/tmp/ar_vio_XXXXXX";
    const int fd = mkstemp(path);
    FILE* rec = fdopen(fd, "w");
    Session s;
    s.configure(config());
    s.record(rec);
    s.set_by_picture(0, true);
    const Flight f = fly(s, 3.0, 30);
    say("a flight", f);
    CHECK(f.word == VioFlight::kOk && f.known > f.seen * 0.98);
    // It wanders: 200 m flown in half a minute, and a few per cent of that off.
    CHECK(f.sideways < 10.0 && f.height < 4.0 && f.turn < 6.0);
    CHECK(f.jump < 0.15);                       // (nothing that is put up is seen to jump)
    CHECK(f.most > 0 && f.drawn > 300);
    CHECK(f.low >= Field::kClearM + 2);         // higher over the ground than with a GPS
    // Nothing that needs a place on the map, or a height that counts.
    std::string why;
    CHECK(!s.command(30, "area new", &why) && !s.command(30, "drop 10", &why) && !s.command(30, "record", &why));
    CHECK(!s.area_maker().on() && !s.recording() && s.gates().empty());
    Extras x;
    x.ceiling_on = x.map = x.ghost = true;
    x.ceiling.metres = 120;
    s.set_extras(x);
    s.set_layers(true, true, true);
    Scene out;
    s.frame(30, &out);
    CHECK(out.mesh.v.empty() && !out.home.show && !out.map.show && std::strstr(out.ceiling.text, "NO CEILING"));
    double lat, lon;
    CHECK(!s.want_area(&lat, &lon) && !s.want_coins(&lat, &lon) && !s.want_signal(&lat, &lon));
    const Pose end = s.pose(29.9);
    std::fclose(rec);

    // Played from its recording it is in the same place.
    Session again;
    again.configure(config());
    rec = std::fopen(path, "r");
    char line[1024];
    int bad = 0;
    double ft;
    while (std::fgets(line, sizeof line, rec)) {
        ft = -1;
        if (line[0] != '#' && !again.play(line, &ft)) bad++;
        if (ft >= 0) again.frame(ft, nullptr);
    }
    std::fclose(rec);
    unlink(path);
    CHECK(!bad && again.by_picture() && norm(again.pose(29.9).p - end.p) < 0.1);
}

void gaps() {
    Session s;
    s.configure(config());
    s.set_by_picture(0, true);
    Flight f = fly(s, 3.0, 22, 14.0, 15.0);     // the video gone for a second: on from there
    say("a second without video", f);
    CHECK(f.word == VioFlight::kOk && f.known > f.seen * 0.8 && f.sideways < 12 && f.turn < 8);
    Session l;
    l.configure(config());
    l.set_by_picture(0, true);
    f = fly(l, 3.0, 36, 12.0, 34.0);            // far too long: it says so, and draws nothing
    CHECK(f.word == VioFlight::kLost && !l.pose(35.9).pos);
    Session m;
    m.configure(config());
    m.set_by_picture(0, true);
    f = fly(m, 0.5, 8);                         // armed before it had stood still for long enough
    CHECK(f.word == VioFlight::kStill && f.known == 0 && f.most == 0);
}

// A quad with a GPS is as it was: going by the picture and back leaves nothing behind.
void and_back() {
    Session s;
    s.configure(config());
    s.set_by_picture(1, true);
    s.set_by_picture(2, false);
    CHECK(!s.by_picture() && !s.pose(2).att);
    Facts k;
    k.unit_known = k.unit_takes_ar = k.fc_alive = k.have_sensors = true;
    std::strcpy(k.variant, "BTFL");
    k.sensors = 1;
    CHECK(no_gps(k) && need_of(k) == Need::kGps);
    k.by_picture = true;
    CHECK(need_of(k) == Need::kNone);
    k.word = VioFlight::kStill;
    CHECK(need_of(k) == Need::kStill && !need_text(Need::kStill, 0).empty());
    k.word = VioFlight::kLost;
    CHECK(need_of(k) == Need::kLost && !need_text(Need::kLost, 0).empty());
    k.sensors = 0;
    CHECK(need_of(k) == Need::kAcc);
    k.sensors = 1 | 2 | 8;
    CHECK(!no_gps(k));
}

}  // namespace

int main() {
    whole_flight();
    gaps();
    and_back();
    std::printf(fails ? "%d failed\n" : "ar_vio_test: all passed\n", fails);
    return fails != 0;
}
