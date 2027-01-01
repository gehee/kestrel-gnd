#include <filesystem>

#include "tools/test/armod_same.hpp"

// AR Gates: the whole session beside the whole session, one with the race as the goggles have it by themselves
// and one with the mod's script over it. The same made-up flights: a course recorded with the button's commands,
// laps quicker and slower, Down in a lap, a landing with its summary, the course put away and chosen again (its
// best is kept), a second flight. The picture, every word and every sound must be the same.
namespace {

struct Two {
    Session s[2];
    Scene scene[2];
    Extras x[2];
    Pilot q;
    int pictures = 0, off = 0, plays = 0, flashes = 0, summaries = 0, mates = 0, recorded = 0, deltas = 0;
    std::string first, last_flash, dir[2];
    ~Two() { for (const std::string& d : dir) std::filesystem::remove_all(d); }
    std::map<std::string, int> heard;
    const ScriptGame& script() const { return static_cast<const ScriptGame&>(*s[1].games().game()); }

    Two(bool ghost, int rabbit, int lines, bool low_poly) {
        static const double kRabbit[] = { 0, 1, 2, 3, 5, 10 };
        static const int kLines[] = { 0, 1, 3 };
        for (int i = 0; i < 2; i++) {
            SessionConfig c;
            c.lens = Lens::fisheye_hfov(1920, 1080, 127);
            char tmp[] = "/tmp/armod_gates_XXXXXX";
            dir[i] = mkdtemp(tmp);                                  // (each its own courses)
            c.library_dir = dir[i];
            s[i].configure(c);
            s[i].set_layers(true, false, true);
            s[i].set_style(low_poly ? Look::kLowPoly : Look::kNeon);
            x[i].map = true;
        }
        x[0].ghost = ghost;
        x[0].rabbit = kRabbit[rabbit] / 100;
        x[0].lines = kLines[lines];
        auto src = std::make_shared<ScriptSource>();
        src->pkg = builtin("ar-gates");
        src->key = "ar-gates";
        x[1].game = GameId::kMod;
        x[1].mod = src;
        x[1].options = { { "ghost", (double)ghost }, { "rabbit", (double)rabbit }, { "lines", (double)lines } };
        for (int i = 0; i < 2; i++) {
            s[i].set_map_box(40, 100, 200);
            s[i].set_extras(x[i]);
            s[i].set_need(0, Need::kNone, 14);
            s[i].gps(0, 12, 34, 2, 14, 0, 0);                       // (the first fix, a made-up place: a course is kept by where it is)
        }
    }
    void run(const std::string& cmd) {
        std::string r[2];
        const bool a = s[0].command(q.t, cmd, &r[0]), b = s[1].command(q.t, cmd, &r[1]);
        CHECK(a == b && r[0] == r[1]);
        if (r[0] != r[1]) std::printf("  \"%s\": \"%s\" against \"%s\"\n", cmd.c_str(), r[0].c_str(), r[1].c_str());
    }
    void arm(bool on) { for (Session& e : s) e.set_armed(q.t, on); }
    static std::string words(const Scene& c) {
        const RaceText& r = c.race;
        char b[700];
        std::snprintf(b, sizeof(b), "show %d lap %d %d %.4f best %.4f gate %d/%d dist %.4f delta %d %.4f rec %d learn %d need '%s' course '%s' laps %zu flash '%s' %d wait %d turn %d head %d sum %d %.3f %.3f %.3f %.3f %.3f %d %.3f %zu game %d '%s' labels %d",
                      r.show, r.in_lap, r.lap, r.lap_s, r.best_s, r.gate, r.gates, r.dist_m, r.has_delta, r.delta_s, r.recording, r.learning, r.need.c_str(), r.course.c_str(), r.laps.size(),
                      r.flash.c_str(), r.flash_best, r.waiting, r.turning, r.no_heading, r.summary.show, r.summary.since, r.summary.best, r.summary.avg, r.summary.last, r.summary.total,
                      r.summary.new_best, r.summary.before, r.summary.laps.size(), c.game.show, c.game.flash, c.labels);
        std::string all = b;
        for (int i = 0; i < c.labels; i++) all += std::string(" ") + c.label[i].text;
        for (const Plate& p : c.plates) all += " #" + std::to_string(p.number);
        all += c.map.show ? std::string(" map ") + c.map.range : "";
        return all;
    }
    void picture() {
        pictures++;
        std::string sounds[2], say[2];
        for (int i = 0; i < 2; i++) {
            q.feed(s[i]);
            s[i].frame(q.t, &scene[i]);
            const CueSet cues = s[i].take_cues();
            base::SoundList l;
            s[i].take_sounds(&l);
            for (const base::SoundCmd& c : l)
                if (c.op == base::SoundCmd::kPlay) sounds[i] += std::string(c.name) + " ";
            sounds[i] += std::to_string(cues) + (s[i].in_flight() ? " flying" : "");
            say[i] = words(scene[i]);
        }
        const RaceText& r = scene[0].race;
        if (r.flash != last_flash && !r.flash.empty()) flashes += r.flash.find("LAP ") != std::string::npos;
        last_flash = r.flash;
        summaries += r.summary.show;
        mates += scene[0].labels > 0;
        recorded += r.recording;
        deltas += r.has_delta;
        if (sounds[0].find("pass") != std::string::npos) heard["pass"]++;
        for (const char* n : { "go ", "lap ", "best " }) heard[n] += sounds[0].find(n) != std::string::npos;
        if (say[0] == say[1] && sounds[0] == sounds[1] && scene[0].mesh.v == scene[1].mesh.v) return;
        if (!off++) first = "at " + std::to_string(q.t) + "\n    " + say[0] + " | " + sounds[0] + "\n    " + say[1] + " | " + sounds[1] + (scene[0].mesh.v == scene[1].mesh.v ? "" : "\n    (another picture)");
    }
    void rest(double secs) { for (const double to = q.t + secs; q.t < to;) { q.to(q.p, 1, true); picture(); } }
    void go(const Vec3& to, double speed, double near = 1.5) { for (const double most = q.t + 40; norm(q.p - to) > near && q.t < most;) { q.to(to, speed); picture(); } }
    void up() { arm(true); go({ q.p.x, q.p.y, -10 }, 5); rest(1); }
    void down() { go({ q.p.x, q.p.y, -0.3 }, 3, 0.5); arm(false); rest(17); }
    // Through the next gate, so many laps.
    void laps(int n, double speed) {
        const int had = s[0].race().laps();
        int next = -1;
        Vec3 to;
        for (const double most = q.t + 60 * n; s[0].race().laps() < had + n && q.t < most;) {
            const int at = s[0].race().next_gate();
            const GateNed& g = s[0].gates()[(size_t)at];
            if (at != next || norm(q.p - to) < 1.5) {               // through it and on, along the way the gate faces; missed: back again
                const Vec3 way = g.normal() * (dot(g.normal(), g.c - q.p) < 0 ? -1.0 : 1.0);
                to = g.c + way * 6;
                next = at;
            }
            q.to(norm(q.p - g.c) > 9 && dot(to - g.c, g.c - q.p) > 0 ? g.c : to, speed);
            picture();
        }
        CHECK(s[0].race().laps() == had + n);
    }
};

}  // namespace

void gates_same() {
    int pictures = 0, flashes = 0, steps = 0;
    size_t peak = 0;
    double slowest = 0;
    std::map<std::string, int> heard;
    int summaries = 0, mates = 0, recorded = 0, deltas = 0;
    for (int seed = 0; seed < 4; seed++) {
        Two w(seed & 1, seed == 2 ? 3 : seed == 3 ? 5 : 0, seed % 3, seed == 1);
        const int n = seed == 3 ? 2 : 3 + seed;                     // gates
        const double r = 28 + 6 * seed;
        w.rest(3);
        w.up();
        w.rest(0.5);
        w.run("record");
        for (int i = 0; i < n; i++) {
            const double a = 2 * kPi * i / n + 0.3 * seed;
            w.go({ r * std::cos(a), r * std::sin(a), -10.0 - i }, 8);
            w.run(i % 2 ? "user1 press" : "drop 0");                // (the pilot's button, and the menu's word for it)
            if (i == 1) { w.run("undo"); w.run("drop 0"); }
        }
        w.run(seed & 1 ? "user1 hold" : "finish");
        const std::string id = w.s[0].course_id();
        CHECK(id == w.s[1].course_id());
        CHECK(!id.empty() && w.s[0].gates().size() == (size_t)n);
        w.laps(1, 7);                                               // the first there is; better; one that is not; Down in the next
        w.laps(1, 9);
        w.laps(1, 6);
        w.rest(1);
        w.run("race");
        w.laps(1, 8);
        w.down();
        // Put away, and chosen again: what was best is still known.
        w.run("none");
        w.rest(1);
        w.run("select " + id);
        CHECK(w.s[0].course_best() > 0 && w.s[0].course_best() == w.s[1].course_best());
        w.up();
        w.laps(1, 6);
        w.laps(1, 11);
        w.laps(1, 7);
        w.run("area new");                                          // (nothing counts while one is made)
        w.rest(1);
        w.run("area cancel");
        w.laps(1, 8);
        for (int i = 0; i < 2; i++) w.s[i].set_need(w.q.t, Need::kSats, 3);
        w.rest(1);
        for (int i = 0; i < 2; i++) w.s[i].set_need(w.q.t, Need::kNone, 14);
        w.laps(1, 8);
        w.down();
        const ScriptGame& g = w.script();
        CHECK(!g.stopped() && w.off == 0);
        if (g.stopped()) std::printf("  ar-gates: %s\n", g.vm().why_text().c_str());
        if (w.off) std::printf("  ar-gates %d: %d of %d pictures differ; first %s\n", seed, w.off, w.pictures, w.first.c_str());
        pictures += w.pictures;
        flashes += w.flashes;
        summaries += w.summaries;
        mates += w.mates;
        recorded += w.recorded;
        deltas += w.deltas;
        for (const auto& h : w.heard) heard[h.first] += h.second;
        steps = std::max(steps, g.vm().worst());
        peak = std::max(peak, g.vm().peak());
        slowest = std::max(slowest, g.vm().slowest_ms());
    }
    std::printf("  ar-gates: %d pictures; heard %d go, %d gates, %d laps, %d best; %d times said, %d pictures of summaries, %d recording, %d with a gap, %d with names beside who flies along; "
                "%d steps a picture at the most, %.3f ms, %zu KB\n",
                pictures, heard["go "], heard["pass"], heard["lap "], heard["best "], flashes, summaries, recorded, deltas, mates, steps, slowest, peak >> 10);
    CHECK(heard["go "] >= 8 && heard["pass"] > 40 && heard["lap "] >= 12 && heard["best "] >= 6 && flashes >= 30 && summaries && recorded && deltas && mates);
}
