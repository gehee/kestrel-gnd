// Mods written for API 1.0, flown as they were when 1.0 was set: each mod here is flown with a
// made-up quad, and everything it did (each event it was given and each call it made, with the
// time) is held against a record kept beside this test, tools/test/records/<id>.txt. A change of
// the engine that makes an old mod play another way shows here as the first line that differs.
//
//   armod_record_test              every mod
//   armod_record_test snake        one
//   ARMOD_RECORD_WRITE=1 armod_record_test     writes the records anew (only when the change is
//                                              meant: say in the commit why an old mod may play differently)
//
// A record is of a made-up flight: no place, no real flight, nobody's name.
// The records were made in the project's own test image (arm64, its gcc). On another CPU or
// compiler a sum may round another way and a time may move by a hundredth: that is not a change
// of the engine. Make sure of it there before writing a record anew.
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "tools/test/armod_same.hpp"

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }

// The same flight for every mod: to what the mod puts up and round the field in turns; a landing,
// and a second take-off.
typedef std::vector<std::pair<const char*, int>> Chosen;   // options of the mod's, by their ids

static std::string fly(std::shared_ptr<Package> pkg, double secs, const Chosen& chosen) {
    ScriptGame g(pkg);
    for (const auto& o : chosen) static_cast<Game&>(g).set_option(0, o.first, o.second);
    g.keep_log(true, 20000);
    Field f = field();
    Pilot q;
    bool landed = false;
    std::unique_ptr<ar_pilot::MadeUpCourse> course(g.on_course() ? new ar_pilot::MadeUpCourse : nullptr);   // (for one that is flown over the pilot's own)
    while (q.t < secs) {
        Vec3 to;
        // (six seconds of each ten to what the mod shows, four round the field: a game that leaves
        // things where the pilot flies gets its flying, one that puts things up gets them taken)
        if (course) q.to(course->next(q.p), 6 + 6 * q.t / secs); else if (std::fmod(q.t, 10) < 6 && g.targets(&to, 1)) q.to(to, 12); else q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
        f.flown.add(q.p);
        if (course) course->step(g, q.t, q.p);
        g.step(q.t, q.pose(), f);
        if (!landed && q.t > secs * 0.6) { landed = true; static_cast<Game&>(g).landed(q.t); }
    }
    static_cast<Game&>(g).landed(q.t);
    GameText x;
    g.text(q.t + 1, true, &x);
    std::string out;
    for (const std::string& l : g.log()) out += l + "\n";
    out += std::string("end: ") + (g.stopped() ? "STOPPED " + g.vm().why_text() : "running") + "; title \"" + x.title + "\"; sub \"" + x.sub + "\"\n";
    return out;
}

static void one(const std::string& folder, const char* id, const Chosen& chosen, bool write) {
    auto p = std::make_shared<Package>();
    std::string why;
    if (!load_folder(folder, PackageLimits(), p.get(), &why)) { std::printf("  %s: %s\n", id, why.c_str()); fails++; return; }
    const std::string now = fly(p, 120, chosen), again = fly(p, 120, chosen), file = std::string(ARMOD_RECORDS_DIR) + "/" + id + ".txt";
    CHECK(now == again);            // (the same flight plays the same way twice, or a record means nothing)
    CHECK(now.size() > 400);        // (a mod that did nothing is no record)
    if (write) { std::ofstream(file, std::ios::binary) << now; std::printf("%-22s written, %d lines\n", id, (int)std::count(now.begin(), now.end(), '\n')); return; }
    const std::string kept = slurp(file);
    if (kept == now) { std::printf("%-22s ok, %d lines\n", id, (int)std::count(now.begin(), now.end(), '\n')); return; }
    fails++;
    if (kept.empty()) { std::printf("%-22s NO RECORD (%s): made with ARMOD_RECORD_WRITE=1\n", id, file.c_str()); return; }
    size_t a = 0, b = 0;
    int line = 1;
    while (a < kept.size() && b < now.size()) {
        const size_t ea = kept.find('\n', a), eb = now.find('\n', b);
        const std::string la = kept.substr(a, ea - a), lb = now.substr(b, eb - b);
        if (la != lb) { std::printf("%-22s PLAYS ANOTHER WAY at line %d\n  recorded: %s\n  now:      %s\n", id, line, la.c_str(), lb.c_str()); return; }
        a = ea == std::string::npos ? kept.size() : ea + 1;
        b = eb == std::string::npos ? now.size() : eb + 1;
        line++;
    }
    std::printf("%-22s PLAYS ANOTHER WAY: %s after line %d\n", id, a < kept.size() ? "it ends early" : "it goes on", line - 1);
}

int main(int argc, char** argv) {
    const bool write = std::getenv("ARMOD_RECORD_WRITE") && *std::getenv("ARMOD_RECORD_WRITE") == '1';
    const struct { const char* id; std::string folder; Chosen chosen; } mods[] = {
        { "popup-gates", std::string(ARMOD_MODS_DIR) + "/popup-gates", {} },
        { "snake", std::string(ARMOD_MODS_DIR) + "/snake", {} },
        { "coin-run", std::string(ARMOD_MODS_DIR) + "/coin-run", {} },
        { "freestyle-playground", std::string(ARMOD_MODS_DIR) + "/freestyle-playground", {} },
        { "air-race", std::string(ARMOD_MODS_DIR) + "/air-race", {} },
        { "lockdown", std::string(ARMOD_MODS_DIR) + "/lockdown", {} },
        { "ar-gates", std::string(ARMOD_MODS_DIR) + "/ar-gates", {} },
        { "bando", std::string(ARMOD_MODS_DIR) + "/bando", {} },
        { "worlds", std::string(ARMOD_MODS_DIR) + "/worlds", {} },
        { "worlds-canyon", std::string(ARMOD_MODS_DIR) + "/worlds", { { "world", 1 }, { "canyon", 417 } } },
    };
    int did = 0;
    for (const auto& m : mods)
        if (argc < 2 || m.id == std::string(argv[1])) { one(m.folder, m.id, m.chosen, write); did++; }
    if (!did) { std::printf("armod_record_test: no mod \"%s\"\n", argv[1]); return 2; }
    if (fails) std::printf("armod_record_test: %d FAILED\n", fails);
    return fails ? 1 : 0;
}
