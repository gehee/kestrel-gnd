// Quad Check (ar/quad_check): what each thing the quad has or lacks makes its line say, and how often the
// flight controller answers, from the stamps on its answers. All made up.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "ar/quad_check.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

using ar::QuadFacts;
using ar::QuadItem;

static QuadFacts good() {
    QuadFacts q;
    q.f.unit_known = q.f.unit_takes_ar = q.f.fc_alive = q.f.have_sensors = q.f.have_gps = q.f.fix = true;
    std::memcpy(q.f.variant, "BTFL", 5);
    q.f.sensors = 1 | 2 | 8; q.f.sats = 17; q.f.gps_period_s = 0.1; q.gps_measured = true;
    q.answers_hz = 46; q.have_modes = q.user1 = true; q.user1_switch = 1;
    return q;
}
static QuadItem line(const QuadFacts& q, const char* name) {
    for (const auto& i : ar::quad_check(q)) if (i.name == name) return i;
    return { QuadItem::kOk, "", "", "", "" };
}
static int fix(const QuadFacts& q) { return ar::quad_to_fix(ar::quad_check(q)); }

int main() {
    {
        const auto all = ar::quad_check(good());
        CHECK(all.size() == 10);
        for (const auto& i : all) CHECK(i.state == QuadItem::kOk && i.command.empty() && !i.value.empty() && !i.help.empty());
    }
    // One thing wrong: that line alone says so.
    QuadFacts q = good(); q.user1 = false;
    CHECK(fix(q) == 1 && line(q, "USER1 BUTTON").command == "set pinio_box = 255,255,255,40" && line(q, "USER1 SWITCH").name.empty());
    q = good(); q.have_modes = q.user1 = false;
    CHECK(fix(q) == 0 && line(q, "USER1 BUTTON").state == QuadItem::kWait);   // (not heard yet is not missing)
    q = good(); q.user1_switch = 0;
    CHECK(fix(q) == 1 && line(q, "USER1 SWITCH").value == "NO SWITCH");
    q.user1_switch = -1;  CHECK(fix(q) == 0 && line(q, "USER1 SWITCH").state == QuadItem::kWait);
    q.user1_on = true;    CHECK(fix(q) == 0 && line(q, "USER1 SWITCH").value == "ON NOW");
    q = good(); q.answers_hz = 17.5;
    CHECK(fix(q) == 1 && line(q, "ANSWER SPEED").command == "set serial_update_rate_hz = 1000");
    q.answers_hz = -1;    CHECK(fix(q) == 0 && line(q, "ANSWER SPEED").value == "MEASURING");
    q = good(); q.f.gps_period_s = 1;
    CHECK(fix(q) == 1 && line(q, "GPS SPEED").value == "SLOW: 1 HZ" && line(q, "GPS SPEED").command == "set gps_update_rate_hz = 10");
    q.f.gps_period_s = 0; CHECK(line(q, "GPS SPEED").state == QuadItem::kOk);   // (as often as it is asked)
    q.gps_measured = false; CHECK(line(q, "GPS SPEED").value == "NOT MEASURED YET" && fix(q) == 0);
    q = good(); q.f.sats = 3;
    CHECK(fix(q) == 0 && line(q, "SATELLITES").value == "WAITING: 3");
    q = good(); q.f.sensors = 1 | 2;   // no GPS: nothing of its speed and satellites
    CHECK(fix(q) == 0 && line(q, "GPS").value == "NONE" && line(q, "GPS SPEED").name.empty() && line(q, "SATELLITES").name.empty());
    q.f.sensors = 1; CHECK(fix(q) == 0 && line(q, "BAROMETER").value == "NONE" && line(q, "BAROMETER").command.empty());
    q = good(); q.f.sensors = 2 | 8; CHECK(fix(q) == 1 && !line(q, "ACCELEROMETER").command.empty());
    q = good(); q.f.sensors = 1 | 8; CHECK(fix(q) == 1 && !line(q, "BAROMETER").command.empty());
    q = good(); q.f.have_sensors = false; q.f.sensors = 0; CHECK(fix(q) == 0);
    // What cannot be asked is not listed.
    q = good(); std::memcpy(q.f.variant, "INAV", 5); CHECK(ar::quad_check(q).size() == 2 && fix(q) == 1);
    q = good(); q.f.fc_alive = false;  CHECK(ar::quad_check(q).size() == 2 && fix(q) == 1);
    q.asking = true;                   CHECK(fix(q) == 0);
    q = good(); q.f.unit_takes_ar = false; CHECK(fix(q) == 1 && line(q, "AIR UNIT").value == "UPDATE IT");
    q = good(); q.linked = false;      CHECK(ar::quad_check(q).size() == 1 && fix(q) == 0);

    // How often: 46 and 17.5 a second, unevenly, one answer in six lost with its picture.
    for (const double hz : { 46.0, 17.5 }) {
        ar::AnswerRate r;
        CHECK(r.hz() < 0);
        double t = 100;
        for (int i = 0; i < 400; i++) {
            t += (i % 2 ? 1.3 : 0.7) / hz;
            if (i % 6 != 3) { r.add(t); r.add(t); }   // (the same answer twice is one)
        }
        CHECK(std::fabs(r.hz() - hz) < hz * 0.25 && (r.hz() < ar::kSlowestAnswersHz) == (hz < 30));
        r.add(t + 5); CHECK(r.hz() < 0);              // another quad: anew
        r.add(3);     CHECK(r.hz() < 0);
    }
    if (!fails) std::puts("quad check: all good");
    return fails != 0;
}
