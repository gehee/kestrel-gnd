#include <cstring>

#include "ar/air_race.hpp"
#include "tools/test/armod_same.hpp"

// Air Race: the flights every game gets (not in a room: it is not played in one), and then its
// own, on each of the three levels - gates flown as they ask, short of it, too far, to the wrong
// side and level; one flown by, one not flown to in time, the second flown through before the
// first; whole races with their time, the next one starting by itself, a new best and a race under
// the best; the level changed in the air and on the ground, the distance changed; a low ceiling,
// Angle mode, rising ground; a play area with room and one too small; Down, the button, a
// landing with its summary, and a second flight. The words beside the gates are compared too.

namespace {

struct Tally {
    int pictures = 0, labels = 0, plates = 0, won = 0, label_off = 0;
    int full = 0, partial = 0, none = 0, missed = 0;
    int said_full = 0, said_short = 0, said_far = 0, said_wrong = 0, said_level = 0, said_off = 0;
    int by = 0, late = 0, second = 0;
    int races = 0, timed = 0, by_itself = 0, new_best = 0, under_best = 0;
    int level_air = 0, level_ground = 0, level_sum = 0, gap = 0;
    int low = 0, angle = 0, lifted = 0, small = 0, roomy = 0;
    int down = 0, button = 0, landings = 0, summaries = 0, flights = 0;
    int down_landed = 0, button_landed = 0, clock = 0;
    int upside_down = 0, backward = 0;   // flown through for all their points
    int worst = 0;
    int by_level[AirRace::kLevels] = {};
};

struct Flight {
    Both g;
    AirRace& r;                  // the built-in one: what happened is read from it
    Pair pair;
    Field f;
    Pilot q;
    Tally& n;
    uint32_t seed;
    int seen_done = 0;
    AirRace::State was = AirRace::kReady;
    bool asked = false;          // the race was started over by the test, not by itself
    bool hill = false;
    Vec3 base{ 25, 0, -12 };     // where it waits with nothing to fly to
    Vec3 first{ 1e9, 0, 0 };
    AirRace::Move first_move = AirRace::kLevel;

    Flight(uint32_t s, Tally& tally) : g("air-race", GameId::kAirRace, s), r(static_cast<AirRace&>(*g.a)), pair{ *g.a, *g.b }, n(tally), seed(s) {}

    void level(int l) {
        r.set_level(q.t, (AirRace::Level)l);
        g.b->set_option(q.t, "race_level", l);
        asked = true;
    }
    void gap(double k) {
        r.set_spread(k);
        g.b->set_option(q.t, "race_gap", k * 100);
        n.gap++;
    }

    // The words beside the gates, their number plates and what the last one gave: the same from both.
    void words(double t) {
        Scene sa, sb;
        Mesh2D ma, mb;
        g.a->labels(t, Pen(pair.lens, q.pose(), 0.5f, &ma), pair.st, &sa);
        g.b->labels(t, Pen(pair.lens, q.pose(), 0.5f, &mb), pair.st, &sb);
        bool ok = sa.labels == sb.labels && sa.plates.size() == sb.plates.size();
        for (int i = 0; ok && i < sa.labels; i++) {
            const Label& a = sa.label[i];
            const Label& b = sb.label[i];
            ok = a.x == b.x && a.y == b.y && a.size == b.size && a.alpha == b.alpha && a.colour.r == b.colour.r && a.colour.g == b.colour.g && a.colour.b == b.colour.b && !std::strcmp(a.text, b.text);
            n.won += a.text[0] == '+';
        }
        for (size_t i = 0; ok && i < sa.plates.size(); i++) {
            const Plate& a = sa.plates[i];
            const Plate& b = sb.plates[i];
            ok = a.x == b.x && a.y == b.y && a.size == b.size && a.alpha == b.alpha && a.number == b.number && a.colour.r == b.colour.r && a.colour.g == b.colour.g && a.colour.b == b.colour.b;
        }
        n.labels += sa.labels;
        n.plates += (int)sa.plates.size();
        if (ok) return;
        if (!n.label_off++) std::printf("  air-race seed %u at %.2f: %d labels and %zu plates, against %d and %zu\n", seed, t, sa.labels, sa.plates.size(), sb.labels, sb.plates.size());
    }

    // By the built-in game's account: which rules happened.
    void watch() {
        n.pictures++;
        if (pair.steps % 2 == 0) words(q.t);
        GameText x;
        g.a->text(q.t, true, &x);
        const int d = r.done();
        if (d < seen_done) seen_done = 0;   // another race
        if (d > seen_done) {
            n.second += d - seen_done == 2 && !r.result(d - 1).missed;
            for (int k = seen_done; k < d; k++) {
                const AirRace::Done& res = r.result(k);
                if (res.missed) n.missed++;
                else if (res.got == res.most) n.full++;
                else if (res.got) n.partial++;
                else n.none++;
            }
            if (!r.result(d - 1).missed) {
                const char* s = r.said();
                n.said_full += !std::strcmp(s, "FULL POINTS");
                if (d - seen_done == 1 && !std::strcmp(s, "FULL POINTS")) {
                    n.upside_down += first_move == AirRace::kUpsideDown;
                    n.backward += first_move == AirRace::kBackward;
                }
                n.said_short += std::strstr(s, " SHORT") != nullptr;
                n.said_far += std::strstr(s, " TOO FAR") != nullptr;
                n.said_wrong += !std::strcmp(s, "WRONG SIDE");
                n.said_level += std::strstr(s, " OFF LEVEL") != nullptr;
                n.said_off += std::strlen(s) > 4 && !std::strcmp(s + std::strlen(s) - 4, " OFF");
            } else {
                n.by += !std::strcmp(x.flash, "MISSED");
                n.late += !std::strcmp(x.flash, "TOO LATE");
            }
            seen_done = d;
        }
        const AirRace::State now = r.state();
        if (now == AirRace::kOver && was != AirRace::kOver) {
            n.races++;
            n.by_level[r.level()]++;
            CHECK(d == AirRace::kGates && std::strstr(x.title, " OF ") && std::strstr(x.sub, "   TIME ") && std::strstr(x.sub, "NEXT IN"));
            n.timed += std::strstr(x.sub, "   TIME ") != nullptr;
            if (std::strstr(x.sub, "NEW BEST")) n.new_best++;
            else if (r.score() < r.best()) n.under_best++;
        }
        if (was == AirRace::kOver && now != AirRace::kOver && !asked) n.by_itself++;
        asked = false;
        was = now;
        // What it puts up under a low ceiling and in Angle mode can be flown there; over rising ground it goes up.
        for (int i = 0; i < r.count(); i++) {
            const AirRace::Gate& gt = r.gate(i);
            if (f.limit < 20 || f.angle_mode) {
                CHECK(gt.move != AirRace::kBank90 && gt.move != AirRace::kUpsideDown);
                (f.angle_mode ? n.angle : n.low)++;
            }
            CHECK(-gt.c.z - AirRace::kRadiusM >= f.low - 1e-6 && -gt.c.z + AirRace::kRadiusM <= std::max(f.top(), f.rise(gt.c) + f.low + 2 * AirRace::kRadiusM) + 1e-6);
        }
        if (r.count()) {
            const Vec3 c = r.gate(0).c;
            n.lifted += std::hypot(c.x - first.x, c.y - first.y) < 1e-9 && c.z < first.z - 0.4;
            first = c;
            first_move = r.gate(0).move;
        }
        n.small += std::strstr(x.sub, "TOO SMALL") != nullptr;
        n.worst = std::max(n.worst, g.b->vm().worst());
    }

    void step() {
        f.flown.add(q.p);
        if (hill) f.ground = { true, -0.2 * q.p.x, -0.2, 0, q.p.x, q.p.y };   // up to the north, 1 in 5: known 60 m about the quad
        pair.step(q, f);
        watch();
    }

    enum How { kAsAsked, kLevel, kBy, kStay };
    // One step: round to the next gate's front and through it, held as it asks but for so many degrees.
    void fly(How how, double off = 0) {
        q.bank = q.spin = 0;
        if (how == kStay || !r.count()) {
            q.to(how == kStay ? q.p : base, how == kStay ? 1 : 7, true);
            step();
            return;
        }
        if (how == kAsAsked) ar_pilot::bank_for(q, r, off);
        const AirRace::Gate& gt = r.gate(0);
        Vec3 to = gt.c + (how == kBy ? gt.right() * 7.5 : Vec3());
        const Vec3 nv = gt.normal();
        const double ahead = dot(gt.c - q.p, nv);
        if (ahead > 6) to = to - nv * (0.6 * std::min(ahead, 40.0));
        else to = to + nv * 6.0;
        q.to(to, 12);
        step();
    }
    // Put before the second gate, flying into it: the first is left out.
    void to_second() {
        if (r.count() < 2) return;
        const AirRace::Gate& gt = r.gate(1);
        q.p = gt.c - gt.normal() * 8.0;
        q.v = gt.normal() * 12.0;
        q.yaw = gt.heading / kDeg;
        for (int i = 0; i < 120; i++) { q.to(gt.c + gt.normal() * 8.0, 12); step(); }
    }
    void up(double h) {
        while (-q.p.z < h) { q.to({ q.p.x, q.p.y, -h - 1 }, 6); step(); }
        n.flights++;
    }
    void land() {
        const bool any = r.done() > 0;
        g.a->landed(q.t);
        g.b->landed(q.t);
        n.landings++;
        for (double later : { 0.0, 0.5, 1.0, 1.7, 5.0, 14.0, 16.0, 30.0 }) {
            pair.look(q, "landed", later);
            words(q.t + later);
        }
        GameText x;
        g.a->text(q.t + 5, true, &x);
        if (any) {
            CHECK(std::strstr(x.title, "SCORE ") && std::strstr(x.sub, " GATES") && !std::strstr(x.sub, "NEXT IN"));
            n.summaries++;
        }
        was = r.state();
    }
    // Flown for so long, or until a race is over; false: it was not.
    bool race(double secs, How how, const double* offs = nullptr, int noffs = 0, bool events = false) {
        bool by = false, stay = false, second = false;
        for (const double until = q.t + secs; q.t < until;) {
            if (r.state() == AirRace::kOver) return true;
            const int k = r.done();
            if (events && r.count()) {
                // Once each a race: by the side of a gate, one not flown to, and the second before the first.
                if (k == 3 && !by) { while (r.done() == k && r.count() && q.t < until) fly(kBy); by = true; continue; }
                if (k == 5 && !stay) { while (r.done() == k && r.count() && q.t < until) fly(kStay); stay = true; continue; }
                if (k == 7 && !second) { to_second(); second = true; continue; }
            }
            fly(how, noffs ? offs[k % noffs] : 0);
        }
        return r.state() == AirRace::kOver;
    }
    // Over: until the next one is there by itself.
    void wait() {
        for (const double until = q.t + Game::kAgainS + 2; q.t < until && r.state() == AirRace::kOver;) fly(kStay);
    }
};

}  // namespace

void race_same() {
    played_same("air-race", GameId::kAirRace, 12, 6, false);
    Tally n;
    // How far from what a gate asks, gate by gate: right, a little off, short, too far, the other side, nowhere near.
    static const double kOffs[] = { 0, 6, -17, 0, 24, -33, 0, 50, -90, 0, 12, -180 };
    for (uint32_t seed = 1; seed <= 9; seed++) {
        Flight w(seed, n);
        Field& f = w.f;
        const int level = seed % AirRace::kLevels, where = seed % 4;
        f = field(seed % 2 ? 120 : 95, seed % 5 == 0 ? 17 : seed % 5 == 1 ? 30 : 120);
        if (where == 1) f.play.set(square(60, 20, 0));
        if (where == 3) f.play.set(square(6, 20, 0));
        f.angle_mode = seed == 2;
        w.hill = seed == 4 || seed == 8;
        if (seed % 3 == 0) { w.q.tilt = 10.6; f.body_from_cam = camera_mount(10.6); }
        if (seed % 2 == 0) w.pair.lens = Lens::fisheye_hfov(1280, 720, 127);
        w.pair.st.look = seed % 4 == 0 ? Look::kLowPoly : Look::kNeon;
        w.pair.st.day = seed % 3 != 1;
        w.pair.st.line = seed != 5;
        // The level, chosen before the flight: read on the ground.
        w.level(level);
        n.level_ground++;
        w.pair.look(w.q, "before");
        GameText x;
        w.g.a->text(0, true, &x);
        CHECK(std::strstr(x.title, AirRace::level_name((AirRace::Level)level)) && std::strstr(x.sub, "TAKE OFF"));
        w.up(11);
        if (where == 3) {
            // No room in it: said, and nothing put up. Then a larger one.
            for (const double until = w.q.t + 6; w.q.t < until;) w.fly(Flight::kStay);
            CHECK(!w.r.count());
            f.play.set(square(45, 25, 0));
            w.g.a->moved(w.q.t, f);
            w.g.b->moved(w.q.t, f);
            w.asked = true;
            w.pair.look(w.q, "moved");
        }
        // A race with everything in it; the next by itself, flown as asked; and one flown level.
        w.race(400, Flight::kAsAsked, kOffs, 12, true);
        if (f.bounded()) n.roomy += w.r.done() > 0;
        w.wait();
        w.race(250, Flight::kAsAsked);
        w.wait();
        w.race(250, Flight::kLevel);
        w.wait();
        w.race(25, Flight::kAsAsked, kOffs, 12);
        // Another level in the air: another race, at once.
        w.level((level + 1) % AirRace::kLevels);
        n.level_air++;
        w.pair.look(w.q, "level");
        w.words(w.q.t);
        CHECK(w.r.done() == 0 && !w.r.count());
        w.race(40, Flight::kAsAsked, kOffs + 1, 11);
        // Nearer together, or farther apart: for those put up from now on.
        const int done = w.r.done();
        w.gap(seed % 2 ? 0.7 : 1.6);
        w.pair.look(w.q, "gap");
        CHECK(w.r.done() == done);
        w.race(40, Flight::kAsAsked, kOffs + 2, 10);
        if (seed % 3 == 2) {
            // The times are on another clock from here (the pose was set anew): the flight starts over.
            // (Not within the 1.6 s after a gate: see the report - the built-in game's drawing of how
            // the gate was flown goes at once then, the kind's stays its time.)
            for (const double until = w.q.t + 2.5; w.q.t < until;) w.fly(Flight::kStay);
            w.g.a->other_clock();
            w.g.b->other_clock();
            w.asked = true;
            n.clock++;
            w.pair.look(w.q, "another clock");
            w.words(w.q.t);
            w.race(20, Flight::kAsAsked);
        }
        // Down, the button, and it lands.
        w.g.a->restart(w.q.t);
        w.g.b->restart(w.q.t);
        w.asked = true;
        n.down++;
        w.pair.look(w.q, "down");
        w.race(25, Flight::kAsAsked);
        w.g.a->again(w.q.t);
        w.g.b->again(w.q.t);
        w.asked = true;
        n.button++;
        w.pair.look(w.q, "button");
        w.race(25, Flight::kAsAsked, kOffs, 12);
        w.land();
        if (seed % 2) {
            // Another level while the summary is read: it gives way to that level's name.
            w.level((level + 2) % AirRace::kLevels);
            n.level_sum++;
            for (double later : { 0.0, 3.0, 20.0 }) { w.pair.look(w.q, "level, landed", later); w.words(w.q.t + later); }
            w.g.a->text(w.q.t + 3, true, &x);
            CHECK(std::strstr(x.title, "AIR RACE: "));
        }
        if (seed % 3 != 2) {
            // Down or the button on the ground: nothing left of the summary, and the next flight as any.
            if (seed % 3) { w.g.a->restart(w.q.t + 2); w.g.b->restart(w.q.t + 2); n.down_landed++; }
            else { w.g.a->again(w.q.t + 2); w.g.b->again(w.q.t + 2); n.button_landed++; }
            w.asked = true;
            for (double later : { 2.0, 3.0, 6.0, 20.0 }) { w.pair.look(w.q, "asked again, landed", later); w.words(w.q.t + later); }
            w.g.a->text(w.q.t + 6, true, &x);
            CHECK(std::strstr(x.title, "AIR RACE: "));
        }
        // A second flight: a race flown level, and landed in the next.
        w.gap(1);
        w.up(11);
        w.race(250, Flight::kLevel);
        w.wait();
        w.race(20, Flight::kAsAsked);
        w.land();
        w.g.done(w.pair, "air-race", seed);
    }
    CHECK(n.label_off == 0);
    CHECK(n.full > 100 && n.partial > 20 && n.none > 20 && n.missed > 20);
    CHECK(n.said_full > 100 && n.said_short > 5 && n.said_far > 5 && n.said_wrong > 3 && n.said_level > 3 && n.said_off > 0);
    CHECK(n.by >= 5 && n.late >= 5 && n.second >= 3);
    CHECK(n.races >= 27 && n.timed == n.races && n.by_itself >= 20 && n.new_best >= 5 && n.under_best >= 5);
    for (int l : n.by_level) CHECK(l >= 5);
    CHECK(n.level_air == 9 && n.level_ground == 9 && n.level_sum >= 4 && n.gap == 18);
    CHECK(n.low > 1000 && n.angle > 1000 && n.lifted > 0 && n.small > 300 && n.roomy >= 3);
    CHECK(n.down == 9 && n.button == 9 && n.landings == 18 && n.summaries >= 16 && n.flights == 18);
    CHECK(n.down_landed == 3 && n.button_landed == 3 && n.clock == 3);
    CHECK(n.labels > 10000 && n.plates > 10000 && n.won > 1000);
    CHECK(n.upside_down > 0 && n.backward > 0);
    CHECK(n.worst > 0 && n.worst < 1500);
    std::printf("  air-race, its own flights: %d pictures, %d labels and %d plates compared (%d of them not the same)\n", n.pictures, n.labels, n.plates, n.label_off);
    std::printf("    gates: %d for full points, %d for fewer, %d for none, %d missed (%d flown by, %d too late, %d the second before the first)\n", n.full, n.partial, n.none, n.missed, n.by,
                n.late, n.second);
    std::printf("    said: FULL POINTS %d (%d upside down, %d backward), SHORT %d, TOO FAR %d, WRONG SIDE %d, OFF LEVEL %d, OFF %d\n", n.said_full, n.upside_down, n.backward, n.said_short,
                n.said_far, n.said_wrong, n.said_level, n.said_off);
    std::printf("    races of twelve: %d (EASY %d, MEDIUM %d, HARD %d), each with its time; %d times the next by itself; %d new bests, %d under the best\n", n.races, n.by_level[0],
                n.by_level[1], n.by_level[2], n.by_itself, n.new_best, n.under_best);
    std::printf("    level changed %d times in the air, %d on the ground, %d in the summary; the gap %d times; Down %d (%d on the ground), the button %d (%d), another clock %d, %d landings (%d with a summary), %d flights\n",
                n.level_air, n.level_ground, n.level_sum, n.gap, n.down, n.down_landed, n.button, n.button_landed, n.clock, n.landings, n.summaries, n.flights);
    std::printf("    pictures with gates under a low ceiling %d, in Angle mode %d; %d gates lifted over rising ground; %d pictures in an area too small, %d areas with room\n", n.low, n.angle,
                n.lifted, n.small, n.roomy);
    std::printf("    the script's steps a picture at the most: %d\n", n.worst);
}
