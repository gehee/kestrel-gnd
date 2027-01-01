// The box a mod's program runs in (armod/program), tried on the receiver itself: every program in
// a folder is made into a mod and flown with a made-up quad as the goggles would run it (every
// wall, the goggles' own deadlines), and what happened is written down: whether it started, the
// walls it got, what it printed, why it was stopped, and how long its answers took.
//
//   armod_box_trial <folder of programs built for this chip> [seconds, 30]
//
// It starts no receiver and touches no setting. Run it as the goggles' program runs (root), or the
// walls that need it (its own names, user nobody) are not the ones the goggles put up.
#include <dirent.h>
#include <unistd.h>

#include <fstream>
#include <iterator>
#include <vector>

#define ARMOD_MODS_DIR ""
#include "tools/test/armod_same.hpp"

static std::string slurp(const std::string& f) { std::ifstream in(f, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); }

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: armod_box_trial <folder of programs> [seconds]\n"); return 2; }
    const double secs = argc > 2 ? std::atof(argv[2]) : 30;
    const Device& dev = this_device();
    std::printf("receiver  %s (%s), user %d; a program can be boxed here: %s\n", dev.id, dev.soc, (int)getuid(), Process::possible() ? "yes" : "NO");
    std::vector<std::string> names;
    if (DIR* d = opendir(argv[1])) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    for (const std::string& name : names) {
        const std::string elf = slurp(std::string(argv[1]) + "/" + name);
        auto pkg = std::make_shared<Package>();
        std::string why;
        const std::string manifest = "{\"format\":1,\"kind\":\"ar-game\",\"id\":\"box-trial\",\"name\":\"BOX TRIAL\",\"version\":\"1.0.0\",\"author\":\"Nobody\",\"engine\":\"program\",\"api\":\"1.0\","
                                     "\"devices\":[\"soc:" + std::string(dev.soc) + "\"],\"plays\":[\"gps\"],\"best\":{\"unit\":\"POINTS\",\"one\":\"POINT\"}}";
        std::printf("\n== %s (%d bytes)\n", name.c_str(), (int)elf.size());
        if (!make_package({ { "mod.json", manifest }, { std::string("bin/") + dev.soc + "/main", elf } }, PackageLimits(), pkg.get(), &why)) { std::printf("not a mod: %s\n", why.c_str()); continue; }
        ScriptGame g(pkg);          // (as the goggles make it: every wall on a receiver, their deadlines)
        g.keep_log(true, 4000);
        Field f = field();
        Pilot q;
        const double t0 = Process::now_ms();
        int pictures = 0;
        while (q.t < secs && !g.stopped()) {
            Vec3 to;
            if (g.targets(&to, 1)) q.to(to, 12); else q.to({ 40 * std::cos(q.t / 5), 40 * std::sin(q.t / 5), -12 }, 10);
            f.flown.add(q.p);
            g.step(q.t, q.pose(), f);
            pictures++;
        }
        const double took = Process::now_ms() - t0;
        static_cast<Game&>(g).landed(q.t);
        GameText x;
        g.text(q.t + 1, true, &x);
        int passes = 0;
        for (const std::string& l : g.log()) {
            if (l.find("print ") != std::string::npos) std::printf("  it said %s\n", l.c_str() + l.find("print ") + 6);
            passes += l.find("  pass ") != std::string::npos;
        }
        std::printf("walls     %s\n", g.walls().empty() ? "(it never started)" : g.walls().c_str());
        std::printf("flight    %.1f s of the game in %d pictures, %.0f ms of this receiver's time; %d things taken; title \"%s\"\n", q.t, pictures, took, passes, x.title);
        std::printf("answers   %.3f ms each as a rule, %.2f the slowest, %d late (the goggles wait %.0f ms a picture)\n", g.usual_ms(), g.slowest_ms(), g.late(), BoxLimits().answer_ms);
        std::printf("ended     %s\n", g.stopped() ? ("STOPPED: " + g.vm().why_text()).c_str() : "still running: not stopped");
    }
    return 0;
}
