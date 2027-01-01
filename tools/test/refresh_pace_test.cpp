// Host test of hud/refresh_pace.hpp: the idle screen's frames against a model
// of a screen (a frame goes up at the first refresh after it is handed over),
// and the area drawn again as the logo moves over a ring of buffers.
//   g++ -std=c++17 -I. -o refresh_pace_test tools/test/refresh_pace_test.cpp
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <vector>
#include "hud/refresh_pace.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using hud::Box;
using hud::FloatArea;
using hud::RefreshPace;

struct Shown { std::map<int, int> gaps; double fps = 0; int wrong = 0; };

// Ten seconds of frames on a screen of period T, each taking draw_ms (up to
// jitter_ms more) from its start to being ready. most 0: the timer there was,
// a frame every 33.3 ms from the last one's start.
static Shown run(double hz, double most, double draw_ms, double jitter_ms, uint64_t room = RefreshPace::kRoomUs) {
    const double T = 1e6 / hz;
    std::mt19937 rnd(5);
    std::uniform_real_distribution<double> r(0, 1);
    Shown s;
    const uint64_t t0 = 1000000;
    uint64_t landed = t0, start = t0, now = t0 + 50;
    long last = 0;
    int n = 0;
    while (now < t0 + 10000000) {
        RefreshPace p;
        if (most > 0) {
            p = RefreshPace::next(landed, T, most, now, room);
            now = std::max(now, p.start_us);
            p = RefreshPace::next(landed, T, most, now, room);
        } else now = std::max<uint64_t>(now, start + 33333);
        start = now;
        now += (uint64_t)((draw_ms + jitter_ms * r(rnd)) * 1000);
        now = std::max(now, p.commit_us);
        const long v = (long)std::floor((now - t0) / T) + 1;   // the next refresh
        landed = t0 + (uint64_t)std::llround(v * T);
        if (most > 0 && std::llabs((long long)landed - (long long)p.shown_us) > 100) s.wrong++;
        if (last) s.gaps[(int)(v - last)]++;
        last = v;
        n++;
        now = landed + 60;   // the commit returns
    }
    s.fps = n / 10.0;
    return s;
}

int main() {
    // A frame for each refresh of a 60 Hz screen, every second one at 120.
    CHECK(RefreshPace::refreshes(16667, 60) == 1);
    CHECK(RefreshPace::refreshes(16683, 60) == 1);
    CHECK(RefreshPace::refreshes(16640, 60) == 1);
    CHECK(RefreshPace::refreshes(8320, 60) == 2);
    CHECK(RefreshPace::refreshes(10000, 60) == 2);
    CHECK(RefreshPace::refreshes(4167, 60) == 4);
    CHECK(RefreshPace::refreshes(8320, 120) == 1);
    CHECK(RefreshPace::refreshes(8320, 35) == 4);
    // No refresh to go by: a timer's.
    CHECK(RefreshPace::next(0, 8320, 60, 1000).every == 0);
    CHECK(RefreshPace::next(5000, 0, 60, 6000).every == 0);

    // The timer it replaces: uneven on a 120 Hz screen.
    const Shown was = run(120.19, 0, 8, 8);
    CHECK(was.gaps.size() > 1);
    // Every frame up equally long, and shown when it was drawn for.
    for (double hz : {59.94, 60.0, 100.0, 120.19, 144.0, 240.0})
        for (double draw : {2.0, 6.0, 9.0}) {
            const Shown s = run(hz, 60, draw, 1.0);
            const int k = RefreshPace::refreshes(1e6 / hz, 60);
            CHECK(s.gaps.size() == 1 && s.gaps.count(k));
            CHECK(std::fabs(s.fps - hz / k) < 0.3);
            CHECK(s.wrong == 0);
        }
    CHECK(run(120.19, 120, 5, 2).gaps.size() == 1);   // each refresh, drawn in time
    // Some frames too slow: they cost whole refreshes, and none follows early.
    const Shown slow = run(120.19, 60, 9, 6);
    CHECK(slow.gaps.begin()->first == 2);
    // AR's panel moving, 9 to 11.5 ms a frame on a 240 Hz screen: even at 80, not at 120.
    { const Shown s = run(240.0, 80, 9, 2.5, RefreshPace::kAllRoomUs); CHECK(s.gaps.size() == 1 && s.gaps.count(3)); }
    CHECK(run(240.0, 120, 9, 2.5, RefreshPace::kAllRoomUs).gaps.count(2) == 0 || run(240.0, 120, 9, 2.5, RefreshPace::kAllRoomUs).gaps.size() > 1);
    CHECK(RefreshPace::refreshes(1e6 / 120.19, 80) == 2);
    // A menu moving, 13 to 16 ms a frame: in time only with all the room there is.
    CHECK(run(120.19, 60, 13, 3).gaps.count(3));   // (40 a second)
    { const Shown s = run(120.19, 60, 13, 3, RefreshPace::kAllRoomUs); CHECK(s.gaps.size() == 1 && s.gaps.count(2)); }
    // After a second with nothing drawn: a refresh to come, not one gone by.
    const RefreshPace late = RefreshPace::next(1000000, 8320, 60, 2000000);
    CHECK(late.start_us == 2000000 && late.shown_us > 2000000 + 8320 && late.shown_us < 2000000 + 2 * 8320 + 1);
    CHECK(late.commit_us < late.shown_us && late.commit_us > late.shown_us - 8320);

    // The area: over any mix of buffers and changed frames, what a buffer
    // holds after it is what the whole frame would be. A picture here is the
    // logo's place and the count of other changes, pixel by pixel.
    {
        const int W = 400, H = 240;
        struct Buffer { std::vector<int> px; int drawn = -1; };
        std::vector<Buffer> ring(3);
        for (auto& b : ring) b.px.assign(W * H, -1);
        FloatArea area;
        std::mt19937 rnd(9);
        int other = 0, part = 0, whole = 0, bad = 0;
        for (int f = 0; f < 400; f++) {
            Buffer& b = ring[rnd() % ring.size()];
            const bool changed = f == 0 || rnd() % 23 == 0;
            if (changed) other += 1000;
            const int x = 120 + (int)(40 * std::sin(f * 0.3)), y = 80 + (int)(30 * std::cos(f * 0.2));
            const Box logo{x, y, x + 90, y + 60};
            const Box a = area.frame(!changed, b.drawn < 0 ? 0 : f - b.drawn, logo).inside({0, 0, W, H});
            (a.empty() ? whole : part)++;
            const Box d = a.empty() ? Box{0, 0, W, H} : a;
            auto at = [&](int px, int py) { return other + (px >= logo.x0 && px < logo.x1 && py >= logo.y0 && py < logo.y1 ? px - x + 1 : 0); };
            for (int py = d.y0; py < d.y1; py++) for (int px = d.x0; px < d.x1; px++) b.px[py * W + px] = at(px, py);
            for (int py = 0; py < H; py++) for (int px = 0; px < W; px++) bad += b.px[py * W + px] != at(px, py);
            b.drawn = f;
        }
        CHECK(bad == 0);
        CHECK(part > 200 && whole > 10);
    }
    // Its place put right after the frame (a blade had moved it): drawn over next time.
    {
        FloatArea a;
        a.frame(false, 0, {0, 0, 10, 10});
        a.at({100, 100, 110, 110});
        const Box b = a.frame(true, 1, {20, 20, 30, 30});
        CHECK(b.x0 <= 20 && b.x1 >= 110 && b.y1 >= 110);
        CHECK(a.frame(true, 0, {20, 20, 30, 30}).empty());   // a buffer of no known age: all of it
    }
    std::printf(fails ? "%d FAILED\n" : "ok\n", fails);
    std::printf("120 Hz, before: %.1f fps, refreshes a frame:", was.fps);
    for (auto& g : was.gaps) std::printf(" %d:%d", g.first, g.second);
    std::printf("\n");
    return fails ? 1 : 0;
}
