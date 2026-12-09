// Picture Size on the AR9311: where the decoder puts a picture so that,
// scaled to the screen, it lands under the UI - or full size when it cannot.
#include "hal/v4l2/vdec_v4l2.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
namespace {
void check(bool v, const char* s) { if (!v) throw std::runtime_error(s); }
bool whole(const VdecV4l2::Place& p, unsigned w, unsigned h) { return !p.x && !p.y && p.w == w && p.h == h; }
// The picture's rectangle on the screen, within 2 pixels of the UI's.
bool under_ui(const VdecV4l2::Place& p, unsigned w, unsigned h, unsigned sw, unsigned sh, int pct) {
    const auto ui = VdecV4l2::place(sw, sh, pct);
    auto near = [](unsigned pic, unsigned from, unsigned to, unsigned want) {
        return std::llabs((long long)pic * to - (long long)want * from) <= 2LL * from;
    };
    return near(p.x, w, sw, ui.x) && near(p.w, w, sw, ui.w) && near(p.y, h, sh, ui.y) && near(p.h, h, sh, ui.h) &&
           p.x % 64 == 0 && p.w % 16 == 0 && p.y % 2 == 0 && p.h % 2 == 0 && p.x + p.w <= w && p.y + p.h <= h;
}
} // namespace
int main() {
    try {
        const auto ui = VdecV4l2::place(1920, 1080, 80);
        check(ui.x == 192 && ui.y == 108 && ui.w == 1536 && ui.h == 864, "80% on 1080p: 1536x864 at 192,108");
        const auto same = VdecV4l2::fit(1920, 1080, 1920, 1080, 80);
        check(same.x == ui.x && same.y == ui.y && same.w == ui.w && same.h == ui.h, "A picture the screen's size goes where the UI is");
        check(whole(VdecV4l2::fit(1920, 1080, 1920, 1080, 100), 1920, 1080), "100%: full size");
        check(whole(VdecV4l2::fit(1280, 720, 0, 0, 100), 1280, 720), "No screen size, 100%: full size");
        for (int pct = 60; pct < 100; pct += 5)
            for (auto [w, h, sw, sh] : {std::array<unsigned, 4>{1920, 1080, 1920, 1080}, {1280, 720, 1920, 1080},
                                        {1536, 864, 1920, 1080}, {1920, 1080, 1280, 720}, {1280, 720, 1280, 720},
                                        {1536, 864, 1280, 720}}) {
                const auto p = VdecV4l2::fit(w, h, sw, sh, pct);
                check(whole(p, w, h) || under_ui(p, w, h, sw, sh, pct), "Scaled only where it lands under the UI");
            }
        check(!whole(VdecV4l2::fit(1280, 720, 1920, 1080, 80), 1280, 720), "720p on a 1080p screen at 80%: scaled");
        check(!whole(VdecV4l2::fit(1920, 1080, 1280, 720, 60), 1920, 1080), "1080p on a 720p screen at 60%: scaled");
        check(whole(VdecV4l2::fit(1280, 720, 1920, 1080, 65), 1280, 720), "720p on a 1080p screen at 65%: no exact place, full size");
        puts("PASS: picture place");
        return 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
