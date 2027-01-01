// display/edid_retry.hpp: a VRX Pro's screen that gave no EDID at the start.
#include "display/edid_retry.hpp"

#include <cstdio>
#include <vector>

static int failed = 0;
static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failed += !ok;
}

int main() {
    using L = display::LateEdid;
    using D = L::Do;
    // Polled every 2 s, as the display's event thread does.
    auto asked = [](L& l, const char* as, const char* id, bool held, uint64_t from, uint64_t to) {
        std::vector<uint64_t> at;
        for (uint64_t t = from; t <= to; t += 2000)
            if (l.poll(as, id, held, t) == D::Ask) at.push_back(t);
        return at;
    };
    {
        L l; l.restart(0);
        check(asked(l, "", "", false, 2000, 90000) == std::vector<uint64_t>{2000, 6000, 12000, 22000, 52000, 82000},
              "No EDID: asked for at 2, 5, 10 and 20 s (on the next look), then every 30 s");
        check(asked(l, "", "", false, 92000, 600000).size() == 17, "Ten minutes on: still every 30 s");
        check(l.poll("", "HDZ0001", false, 602000) == D::SetUp, "There at last: set up again");
    }
    {
        L l; l.restart(0);
        bool still = true;
        for (uint64_t t = 2000; t <= 600000; t += 2000)
            still = still && l.poll("AAA0001", "AAA0001", false, t) == D::Nothing &&
                    l.poll("AAA0001", "", false, t) == D::Nothing;
        check(still && l.tries() == 0, "A screen read at the start: never asked again, its EDID gone later or not");
    }
    {
        L l; l.restart(0);
        check(asked(l, "", "", true, 2000, 300000).empty(), "Held (armed, recording): not asked for");
        check(l.poll("", "HDZ0001", true, 302000) == D::Nothing && l.poll("", "HDZ0001", true, 304000) == D::Nothing,
              "Held with the EDID there: not set up again");
        check(l.poll("", "HDZ0001", false, 306000) == D::SetUp, "Let go: set up then");
    }
    {
        L l; l.restart(0);
        asked(l, "", "", true, 2000, 300000);
        check(asked(l, "", "", false, 302000, 310000) == std::vector<uint64_t>{302000, 306000},
              "After a long hold: one read, then the next gap, no burst");
    }
    {
        // Read once and gone again before it could be used: asked for again, no restart.
        L l; l.restart(0);
        check(l.poll("", "HDZ0001", true, 2000) == D::Nothing && l.poll("", "", false, 4000) == D::Ask,
              "Its EDID there while held and gone after: asked for, not set up with none");
    }
    {
        // There for every look, gone at every start: each one a restart.
        int starts = 0;
        for (int again = 0; starts < 50; again++, starts++) {
            L l; l.restart(0, again);
            if (l.poll("", "HDZ0001", false, 2000) != D::SetUp) break;
        }
        check(starts == L::kMostAgain, "An EDID gone again at every start: three restarts, not one after the other for ever");
        L l; l.restart(0, L::kMostAgain);
        check(l.poll("", "", false, 2000) == D::Ask && l.poll("", "HDZ0001", false, 4000) == D::Nothing, "...and the screen stays as it is");
    }
    return failed ? 1 : 0;
}
