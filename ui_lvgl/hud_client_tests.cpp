// A HUD renderer that stops answering, and will not end when asked, must not
// hold kestrel-gnd's UI loop: it is killed and reaped from later updates, and
// one renderer runs at a time.
#include "hud_source.hpp"
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static uint64_t now_us() {
    return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

int main() {
    try {
        char dir[] = "/tmp/hud-client-test.XXXXXX";
        if (!mkdtemp(dir)) throw std::runtime_error("mkdtemp");
        const std::string script = std::string(dir) + "/stuck-hud";
        { std::ofstream f(script); f << "#!/bin/sh\ntrap '' TERM\nwhile :; do sleep 1; done\n"; }
        chmod(script.c_str(), 0755);
        kestrel_ui::HudClient hud(1920, 1080, dir, script);
        const pid_t first = hud.pid();
        kestrel_ui::HudData data;
        uint64_t slowest = 0;
        const uint64_t start = now_us();
        while (now_us() - start < 6000000) {
            const uint64_t t = now_us();
            hud.update(data, t);
            slowest = std::max(slowest, now_us() - t);
            usleep(20000);
        }
        std::printf("slowest update %llu us, restarts %llu, renderer %d -> %d\n", (unsigned long long)slowest,
                    (unsigned long long)hud.restarts(), int(first), int(hud.pid()));
        if (slowest > 50000) throw std::runtime_error("an update waited for the stuck renderer");
        if (hud.restarts() < 1) throw std::runtime_error("the stalled renderer was not replaced");
        if (kill(first, 0) == 0) throw std::runtime_error("the stalled renderer is still there");
        unlink(script.c_str());
        // UI Scaling: a renderer draws one scale. A new one starts at the new
        // scale once the setting rests, and stepping through the range does
        // not start one per step.
        {
            const std::string log = std::string(dir) + "/args", quiet = std::string(dir) + "/quiet-hud";
            { std::ofstream f(quiet); f << "#!/bin/sh\necho \"$@\" >> " << log << "\nexec sleep 30\n"; }
            chmod(quiet.c_str(), 0755);
            kestrel_ui::HudClient scaled(1920, 1080, dir, quiet, 12);
            kestrel_ui::HudData d; d.text_scale = 12;
            auto run = [&](int tenths, uint64_t us) {
                d.text_scale = tenths;
                for (const uint64_t t0 = now_us(); now_us() - t0 < us;) { scaled.update(d, now_us()); usleep(10000); }
            };
            run(12, 100000);
            const pid_t at12 = scaled.pid();
            for (int tenths : {13, 14, 15, 16}) run(tenths, 100000);
            run(20, 500000);
            if (scaled.scale() != 20 || scaled.pid() == at12 || scaled.restarts() != 0)
                throw std::runtime_error("a new UI scale did not start a renderer at it");
            std::ifstream in(log); std::string line, lines;
            int started = 0;
            while (std::getline(in, line)) { ++started; lines += line + "\n"; }
            if (started != 2 || lines.find("--scale 12 --panels 0") == std::string::npos || lines.find("--scale 20") == std::string::npos)
                throw std::runtime_error("renderers started at the wrong scales, or one per step:\n" + lines);
            // ARENA: a renderer laid out for it, started as a new scale is;
            // ARENA to ARENA FULL keeps it.
            d.arena_style = 1; run(20, 500000);
            const pid_t arena = scaled.pid();
            d.arena_style = 2; run(20, 500000);
            if (scaled.panels() != kestrel_ui::HudPanels::Arena || scaled.pid() == at12 || scaled.pid() != arena || scaled.restarts() != 0)
                throw std::runtime_error("ARENA did not start one renderer laid out for it");
            std::ifstream again(log); started = 0; lines.clear();
            while (std::getline(again, line)) { ++started; lines += line + "\n"; }
            if (started != 3 || lines.find("--scale 20 --panels 1") == std::string::npos)
                throw std::runtime_error("ARENA's renderer started wrong:\n" + lines);
            // The analog receiver: its CANOPY on the canopy's layout, its WINGS on their own.
            d.arena_style = 0; d.analog.style = kestrel_ui::AnalogHud::Canopy; run(20, 500000);
            const pid_t analog = scaled.pid();
            d.analog.style = kestrel_ui::AnalogHud::Off; run(20, 500000);
            if (scaled.panels() != kestrel_ui::HudPanels::Canopy || scaled.pid() != analog || analog == arena)
                throw std::runtime_error("ANALOG's CANOPY is not drawn by the canopy's renderer");
            d.analog.style = kestrel_ui::AnalogHud::Wings; run(20, 500000);
            if (scaled.panels() != kestrel_ui::HudPanels::Wings || scaled.pid() == analog || scaled.restarts() != 0)
                throw std::runtime_error("WINGS did not start a renderer laid out for them");
            unlink(log.c_str()); unlink(quiet.c_str());
        }
        rmdir(dir);
        std::puts("OK");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
