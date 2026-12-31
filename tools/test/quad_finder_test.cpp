// ui/quad_finder.hpp: which position is kept, when a quad counts as lost, and
// what is said of it.
#include "ui/quad_finder.hpp"
#include <cstdio>
#include <string>
#include <unistd.h>

using kestrel_ui::QuadFinder;
static int failed = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); failed++; } } while (0)

static constexpr uint64_t S = 1000000;
static BfTelem at(double lat, double lon, int home_m, int home_dir, int arm) {
    BfTelem t;
    t.have_gps = t.have_pos = t.have_home = true;
    t.gps_fix = 1; t.sats = 12; t.lat = lat; t.lon = lon;
    t.home_dist_m = home_m; t.home_dir_deg = home_dir; t.arm = arm;
    return t;
}
static BfTelem no_gps(int arm) { BfTelem t; t.arm = arm; return t; }

int main() {
    {   // Quiet while armed: lost, after a dropout's length; back: not.
        QuadFinder q;
        CHECK(!q.update(1 * S, at(47.3977419, 8.5455938, 0, 0, 0), true, 0));
        CHECK(q.fix().home_m == -1);                  // no home set yet
        q.update(2 * S, at(47.3977419, 8.5455938, 5, 180, 1), true, 0);
        q.update(3 * S, at(47.4001000, 8.5490000, 340, 225, 1), true, 0);
        CHECK(!q.update(4 * S, BfTelem{}, false, 0));
        CHECK(!q.update(7 * S, BfTelem{}, false, 0) && !q.lost());
        CHECK(q.update(9 * S, BfTelem{}, false, 0) && q.lost());
        CHECK(!q.update(20 * S, BfTelem{}, false, 0) && q.lost());
        CHECK(q.fix().lat_e7 == 474001000 && q.fix().lon_e7 == 85490000);
        CHECK(QuadFinder::from_home(q.fix()) == "340 m NE of home");   // home is SW of it
        CHECK(QuadFinder::age(q.fix(), 63 * S, 0) == "1 min ago");
        CHECK(q.update(30 * S, BfTelem{}, true, 0) && !q.lost());
        CHECK(q.fix().valid());                       // kept for the menu
    }
    {   // Landed at home, disarmed, unplugged: not lost.
        QuadFinder q;
        q.update(1 * S, at(1, 2, 30, 90, 1), true, 0);
        q.update(2 * S, at(1, 2, 8, 90, 0), true, 0);
        CHECK(!q.update(20 * S, BfTelem{}, false, 0) && !q.lost());
    }
    {   // Crashed far out and disarmed there: lost.
        QuadFinder q;
        q.update(1 * S, at(1, 2, 300, 90, 1), true, 0);
        q.update(2 * S, at(1, 2, 300, 90, 0), true, 0);
        CHECK(q.update(20 * S, BfTelem{}, false, 0) && q.lost());
    }
    {   // The next quad has no GPS: the last one's place is not its.
        QuadFinder q;
        q.update(1 * S, at(1, 2, 300, 90, 1), true, 0);
        q.update(9 * S, BfTelem{}, false, 0);
        CHECK(q.lost());
        q.update(10 * S, no_gps(0), true, 0);
        q.update(11 * S, no_gps(1), true, 0);
        CHECK(!q.update(30 * S, BfTelem{}, false, 0) && !q.lost());
    }
    {   // No fix, 0/0, out of range: never taken.
        QuadFinder q;
        BfTelem t = at(1, 2, 1, 1, 1); t.gps_fix = 0;
        q.update(1 * S, t, true, 0);
        q.update(2 * S, at(0, 0, 1, 1, 1), true, 0);
        q.update(3 * S, at(91, 2, 1, 1, 1), true, 0);
        CHECK(!q.fix().valid());
        CHECK(!q.update(20 * S, BfTelem{}, false, 0));
        CHECK(!q.update(30 * S, BfTelem{}, false, 0));
    }
    {   // Never heard at all.
        QuadFinder q;
        CHECK(!q.update(100 * S, BfTelem{}, false, 0) && !q.lost());
    }
    {   // The text: south and west, a leading zero in the fraction, the compass's seam.
        QuadFinder::Fix f;
        f.lat_e7 = -338567844; f.lon_e7 = -1000001;
        CHECK(QuadFinder::coordinates(f) == "-33.8567844, -0.1000001");
        CHECK(QuadFinder::map_url(f) == "https://maps.google.com/?q=-33.8567844,-0.1000001");
        CHECK(QuadFinder::from_home(f).empty());
        f.home_m = 1240;
        f.home_deg = 338; CHECK(QuadFinder::from_home(f) == "1.2 km N of home");
        f.home_deg = 337; CHECK(QuadFinder::from_home(f) == "1.2 km NW of home");
        f.home_deg = 22;  CHECK(QuadFinder::from_home(f) == "1.2 km N of home");
        f.home_deg = 23;  CHECK(QuadFinder::from_home(f) == "1.2 km NE of home");
        CHECK(QuadFinder::age(f, 5 * S, 1000).empty());
        f.wall_s = 1000;
        CHECK(QuadFinder::age(f, 5 * S, 1000 + 7200) == "2 h ago");
        CHECK(QuadFinder::age(f, 5 * S, 0).empty());   // the clock not set this time
    }
    {   // The next run finds it; the settings file never holds it.
        char dir[] = "/tmp/quad_finder_XXXXXX";
        CHECK(mkdtemp(dir));
        const std::string set = std::string(dir) + "/kestrel-gnd.yaml", path = QuadFinder::path_beside(set);
        CHECK(path == std::string(dir) + "/last-position.yaml");
        CHECK(QuadFinder::path_beside("").empty());
        {
            QuadFinder q;
            q.load(path);
            CHECK(!q.fix().valid());
            q.update(1 * S, at(-47.3977419, 170.5455938, 340, 225, 1), true, 1800000000);
            q.update(9 * S, BfTelem{}, false, 1800000008);
        }
        QuadFinder q;
        q.load(path);
        CHECK(q.fix().lat_e7 == -473977419 && q.fix().lon_e7 == 1705455938);
        CHECK(q.fix().home_m == 340 && q.fix().home_deg == 45 && q.fix().sats == 12);
        CHECK(!q.lost());
        CHECK(QuadFinder::age(q.fix(), 1 * S, 1800000000 + 3 * 86400) == "3 days ago");
        unlink(path.c_str()); rmdir(dir);
    }
    printf(failed ? "%d failed\n" : "quad_finder: ok\n", failed);
    return failed != 0;
}
