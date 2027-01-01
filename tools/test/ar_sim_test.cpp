// Host test of the gallery's AR simulation (hud/ar_sim), on a made-up flight: the clocks lined up, the
// flight's recording found among others, any game flown under it, a jump back the same as before it.
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "ar/games.hpp"
#include "hud/ar_sim.hpp"
#include "tools/test/ar_synth.hpp"

using namespace ar;
using hud::ArSim;
using hud::SimFlight;
using hud::SimVideo;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

namespace {

constexpr double kG = 500;        // the goggles' clock less the air unit's
const std::atomic<bool> kGo{ false };

struct Writer {
    Session& s;
    double clock = 0;             // the goggles', at the flight's 0
    double armed_at = 3;
    bool armed = false;
    void gates(const std::vector<GateNed>&) {}
    void gyro(double t, const Quat& q) { s.gyro(t, q); }
    void fc(double t, double r, double p, double h) { s.fc_attitude(t, r, p, h); }
    void fix(double t, const Vec3& ne, double sp, double c) { s.gps_ned(t, ne, 2, 12, sp, c); }
    void height(double t, double a, double v) { s.height(t, a, v); }
    void frame(double t) {
        if (!armed && t > armed_at) { armed = true; s.set_armed(t, true); }
        s.clock(t, clock + t);
        s.frame(t, nullptr);
    }
};

std::string record(const std::string& path, double clock, double from = 0) {
    FILE* f = std::fopen(path.c_str(), "w");
    Session s;
    SessionConfig c;
    s.configure(c);
    s.set_picture(1920, 1080, 1);
    s.record(f);
    s.set_armed(0, false);
    ar_synth::Flight fl;
    fl.fly_s = 40 + from;
    Writer w{ s, clock };
    fl.run(w);
    std::fclose(f);
    return path;
}

SimVideo video(double start, double seconds, bool screen = true) {
    SimVideo v;
    v.screen = screen;
    for (double t = 0; t < seconds; t += 5) v.goggles.push_back({ t, start + t + (std::fmod(t, 10) < 1 ? 0.002 : -0.002) });
    return v;
}

// Until it is drawn.
bool draw(ArSim& sim, double v, const ArSim::Play& p, Scene* out, SimFlight::Shown* pic) {
    for (int i = 0; i < 5000; i++) {
        if (sim.frame(v, p, nullptr, out, pic)) return true;
        if (sim.outside()) return false;
        usleep(2000);
    }
    return false;
}

}  // namespace

int main() {
    char tmp[] = "/tmp/ar_sim_testXXXXXX";
    const std::string dir = mkdtemp(tmp);
    // Two flights of two starts of the goggles whose clocks said the same, and one much later.
    const std::string a = record(dir + "/20260102-100000.kar", kG), b = record(dir + "/20260103-150000.kar", kG), c = record(dir + "/20260103-160000.kar", kG + 3600);

    // A sample of the track, and a header.
    SimVideo m;
    const std::string head = "{\"format\":\"fpvos.recording\",\"hud_in_picture\":true}", some = "{\"volt\":15,\"clock\":[5000000,510000000]}";
    m.take(head.data(), head.size());
    m.take(some.data(), some.size());
    CHECK(m.screen && m.goggles.size() == 1 && std::fabs(m.goggles[0].first - 5) < 1e-9 && std::fabs(m.goggles[0].second - 510) < 1e-9);

    // Which recording.
    CHECK(hud::find_sim_flight(dir, "fpvOS_20260102_100010.mp4", video(kG + 10, 25), kGo) == a);
    CHECK(hud::find_sim_flight(dir, "fpvOS_20260103_150010.mp4", video(kG + 10, 25), kGo) == b);
    CHECK(hud::find_sim_flight(dir, "fpvOS_20260103_160010.mp4", video(kG + 3610, 25), kGo) == c);
    CHECK(hud::find_sim_flight(dir, "fpvOS_20260103_160010.mp4", video(kG + 9000, 25), kGo).empty());
    CHECK(hud::find_sim_flight(dir, "fpvOS_20260105_100010.mp4", video(kG + 10, 25), kGo).empty());   // another day's start
    CHECK(hud::find_sim_flight(dir + "/none", "x.mp4", video(kG, 25), kGo).empty());

    auto f = std::make_shared<SimFlight>();
    CHECK(f->load(a, kGo));
    CHECK(f->timed() && !f->by_picture() && f->shown(0).w == 1920);
    double t = 0;
    size_t from = 0;
    CHECK(f->at(kG + 12, &t, &from) && std::fabs(t - 12) < 0.002 && from == 0);
    CHECK(!f->at(kG - 5, &t, &from) && !f->at(kG + 100, &t, &from));

    // The air unit started over in it: each stretch by its own.
    {
        SimFlight two;
        const std::string x = "# clock 100 200\nG 101 1 0 0 0\n# clock 110 210\n# clock 3 220\nG 4 1 0 0 0\n# clock 13 230\n";
        CHECK(two.parse(x.data(), 40) && two.parse(x.data() + 40, x.size() - 40));   // (cut anywhere)
        two.done();
        CHECK(two.at(205, &t, &from) && std::fabs(t - 105) < 1e-6 && from == 0);
        CHECK(two.at(225, &t, &from) && std::fabs(t - 8) < 1e-6 && from > 0);
        CHECK(two.picture(two.before(from, 3.5)) == 4);
    }

    const ar_synth::Flight fl;
    SessionConfig cfg;
    Scene sc;
    SimFlight::Shown pic;
    for (const bool screen : { true, false }) {
        ArSim sim(video(kG + 5, 30, screen), f, cfg, nullptr);
        double at = 0;
        CHECK(sim.when(10, &at, &from) && std::fabs(at - (15 - (screen ? ArSim::kScreenLateS : ArSim::kStreamLateS))) < 0.004);
    }
    // Every game, its picture where the quad was; then again, and after a jump back.
    for (int g = 1; g <= (int)GameId::kCanyon; g++) {
        if (!*game_name((GameId)g)) continue;   // (a number no game has)
        ArSim sim(video(kG + 5, 30), f, cfg, nullptr);
        ArSim::Play p;
        p.x.game = (GameId)g;
        CHECK(draw(sim, 12, p, &sc, &pic));
        CHECK(sc.game.show && pic.w == 1920);
        if (!sc.game.show) std::printf("game %d says nothing: %s\n", g, sc.race.need.c_str());
        CHECK(sim.armed());
        bool all = true, world = false;
        size_t most = 0;
        for (double v = 12; v < 16; v += 1.0 / 60) { all &= sim.frame(v, p, nullptr, &sc, &pic); most = std::max(most, (size_t)sc.mesh.vertices()); world |= sc.world; }
        CHECK(all && world && most > 0);
        CHECK(draw(sim, 8, p, &sc, &pic));
    }
    {
        // What is heard is what the flight says at its place, the same each time; what was run through on the way is not.
        const auto hear = [&](GameId id, double from_s) {
            ArSim sim(video(kG + 5, 30), f, cfg, nullptr);
            ArSim::Play p;
            p.x.game = id;
            std::vector<std::pair<int, std::string>> all;
            CHECK(draw(sim, from_s, p, &sc, &pic));
            for (int i = (int)std::lround(from_s * 60) + 1; i < 28 * 60; i++)
                CHECK(sim.frame(i / 60.0, p, nullptr, &sc, &pic, [&](Session& s) {
                    base::SoundList l;
                    s.take_sounds(&l);
                    for (const base::SoundCmd& c : l) all.push_back({ i, c.name });
                }));
            return all;
        };
        size_t heard = 0;
        for (int g = 1; g <= (int)GameId::kCanyon; g++) {
            if (!*game_name((GameId)g)) continue;
            const auto a = hear((GameId)g, 1), again = hear((GameId)g, 1), late = hear((GameId)g, 20);
            std::vector<std::pair<int, std::string>> tail;
            for (const auto& e : a) if (e.first > 20 * 60 + 1) tail.push_back(e);
            CHECK(a == again && late.size() <= tail.size() + 1);
            heard += a.size();
        }
        CHECK(heard > 3);
        std::printf("heard over the recording, all games: %zu sounds\n", heard);
    }
    {
        // Another game over the same picture; and what is no other flight costs none.
        ArSim sim(video(kG + 5, 30), f, cfg, nullptr);
        ArSim::Play p;
        p.x.game = GameId::kPopup;
        CHECK(draw(sim, 10, p, &sc, &pic));
        p.x.map = true;
        CHECK(sim.frame(10.02, p, nullptr, &sc, &pic) && sc.map.show);
        p.x.game = GameId::kCanyon;
        CHECK(!sim.frame(10.04, p, nullptr, &sc, &pic));
        CHECK(draw(sim, 10.04, p, &sc, &pic));
        CHECK(!draw(sim, 200, p, &sc, &pic) && sim.outside());
        CHECK(draw(sim, 10.1, p, &sc, &pic) && !sim.outside());
        // Turned away in the middle of a run through: gone at once.
        sim.frame(25, p, nullptr, &sc, &pic);
    }
    {
        ArSim none(dir + "/no.mp4", dir, cfg, nullptr);
        for (int i = 0; i < 1000 && none.state() == ArSim::State::Reading; i++) usleep(1000);
        CHECK(none.state() == ArSim::State::None && !none.why().empty());
    }
    // Nothing was written.
    struct stat st;
    CHECK(stat((dir + "/quads").c_str(), &st) != 0);
    for (const auto& x : { a, b, c }) unlink(x.c_str());
    CHECK(rmdir(dir.c_str()) == 0);   // (nothing else in it)
    if (!fails) std::printf("ar_sim_test: all good\n");
    return fails ? 1 : 0;
}
