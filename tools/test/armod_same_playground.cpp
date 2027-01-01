#include <cstring>

#include "ar/playground.hpp"
#include "motion/trick_moves.hpp"
#include "tools/test/armod_same.hpp"

// Freestyle Playground: the built-in game and the mod's script (mods/freestyle-playground, with the
// kinds dive_tower, trick_box and loop_gate of armod/kind_playground.cpp) flown the same way, a
// picture at a time. The flights every game gets do not suit it as they are (flying at the tower's
// top ring scores nothing, and they want a best), so they are flown here with dives in them; then
// flights of its own that make each rule happen, and count it.
namespace {

struct Seen {
    int pictures = 0, labels = 0, steps = 0;   // steps: the script's, in one picture, at the most
    size_t peak = 0;
    int dives = 0, best_dives = 0, plain_dives = 0, low = 0, missed = 0, given_up = 0, pull_out = 0, level_out = 0, ring_of = 0;
    int in_box = 0, asked = 0, other = 0, outside = 0, orbit = 0, late = 0, too_late = 0, in_box_words = 0, levelled = 0;
    int loops = 0, over = 0, back = 0, timed_out = 0, wide = 0, beside = 0;
    int x2 = 0, x3 = 0, same_station = 0, chain_over = 0, another = 0;
    int far = 0, low_ceiling = 0, small_box = 0, no_gate = 0, no_room = 0, narrow = 0, looking = 0, moved = 0, moved_down = 0;
    int down = 0, button = 0, down_landed = 0, button_landed = 0, landings = 0, second = 0, other_clock = 0, best = 0, risen = 0;
};

motion::Trick landed(const motion::TrickMove& m, int turns = 1) {
    motion::Trick tr;
    tr.kind = m.kind;
    tr.dir = m.dir;
    tr.turns = turns;
    tr.secs = 0.5;
    tr.points = motion::trick_points(m.kind, turns);
    return tr;
}

// One flight of both: what the built-in game did is counted from what it says and holds.
struct Flight {
    Both g;
    const Playground& pg;
    Pair pair;
    Pilot q;
    Field f;
    Seen& n;
    char flash[48] = "";
    int score = 0, dives = 0, loops = 0;

    Flight(uint32_t seed, const Field& field, Seen& seen)
        : g("freestyle-playground", GameId::kTower, seed), pg(static_cast<const Playground&>(*g.a)), pair{ *g.a, *g.b }, f(field), n(seen) {
        pair.st.look = seed % 4 == 0 ? Look::kLowPoly : Look::kNeon;
        pair.st.day = seed % 3 != 0;
    }

    // The words beside the stations must be the same too; and what happened is counted.
    void after(const char* when, double later = 0) {
        const double t = q.t + later;
        Scene sa, sb;
        Mesh2D none;
        const Pen pen(pair.lens, q.pose(), 0.5f, &none);
        g.a->labels(t, pen, pair.st, &sa);
        g.b->labels(t, pen, pair.st, &sb);
        bool ok = sa.labels == sb.labels;
        for (int i = 0; ok && i < sa.labels; i++) {
            const Label &l = sa.label[i], &r = sb.label[i];
            ok = l.x == r.x && l.y == r.y && l.alpha == r.alpha && l.size == r.size && l.colour.r == r.colour.r && l.colour.g == r.colour.g && l.colour.b == r.colour.b &&
                 !std::strcmp(l.text, r.text);
        }
        if (!ok && !pair.off++) {
            char s[200];
            std::snprintf(s, sizeof(s), "%s at %.2f: %d labels (\"%s\") against %d (\"%s\")", when, t, sa.labels, sa.labels ? sa.label[0].text : "", sb.labels, sb.labels ? sb.label[0].text : "");
            pair.first = s;
        } else if (!ok) pair.off++;
        n.labels += sa.labels;
        GameText say;
        g.a->text(t, true, &say);
        if (std::strcmp(say.flash, flash)) {
            std::snprintf(flash, sizeof(flash), "%s", say.flash);
            n.best_dives += std::strstr(flash, "BEST DIVE") != nullptr;
            n.plain_dives += !std::strncmp(flash, "DIVE ", 5) && !std::strstr(flash, " x");
            n.low += std::strstr(flash, "BELOW THE FLOOR") != nullptr;
            n.missed += std::strstr(flash, "MISSED THE RING") != nullptr;
        }
        if (pg.score() > score) { n.x2 += pg.mult() == 2; n.x3 += pg.mult() == 3; }
        score = pg.score();
        n.dives += std::max(0, pg.dives() - dives);
        dives = pg.dives();
        n.loops += std::max(0, pg.loops() - loops);
        loops = pg.loops();
        n.pull_out += !std::strcmp(say.title, "PULL OUT");
        n.level_out += !std::strcmp(say.title, "LEVEL OUT");
        n.ring_of += !std::strncmp(say.title, "RING ", 5);
        n.over += !std::strcmp(say.title, "OVER THE TOP");
        n.back += !std::strcmp(say.title, "BACK THROUGH IT");
        n.in_box_words += !std::strncmp(say.sub, "IN THE BOX", 10);
        n.another += std::strstr(say.sub, "ANOTHER STATION NOW") != nullptr;
        n.far += std::strstr(say.sub, "FLY BACK") != nullptr;
        n.low_ceiling += std::strstr(say.sub, "UNDER THE CEILING") != nullptr;
        n.narrow += std::strstr(say.sub, "TOO NARROW") != nullptr;
        n.no_room += std::strstr(say.sub, "NO ROOM IN THE PLAY AREA") != nullptr;
        n.looking += std::strstr(say.sub, "LOOKING FOR ROOM") != nullptr;
    }
    void step() {
        f.flown.add(q.p);
        pair.step(q, f);
        after("step");
    }
    void look(const char* when, double later = 0) {
        pair.look(q, when, later);
        after(when, later);
    }
    void take_off(double up) {
        while (-q.p.z < up) { q.to({ q.p.x, q.p.y, -up - 1 }, 6); step(); }
    }
    void fly(const Vec3& to, double speed, double secs, bool stay = true) {
        for (const double until = q.t + secs; q.t < until;) { q.to(to, speed, stay); step(); }
    }
    // Put there, and left there a moment.
    void stand(const Vec3& at, int steps) {
        q.p = at;
        q.v = {};
        q.t += 1;
        q.k = (int)std::lround(q.t * 100);
        for (int i = 0; i < steps; i++) { q.steer({}); step(); }
    }
    void trick(const motion::Trick& tr) {
        g.a->trick(q.t, tr);
        g.b->trick(q.t, tr);
        look("trick");
    }
    // From over the tower down it. how: 0 through all three and out of it in time; 1 on down, under
    // the floor; 2 off to a side after the first ring; 3 stopped after the first ring until it is forgotten;
    // 4 slowly down all three: nothing to warn of.
    void dive(int how) {
        if (!pg.up()) return;
        stand(pg.ring(0).c - Vec3{ 0, 0, 8 }, 10);
        const int before = pg.dives(), missed = n.missed, low = n.low;
        bool begun = false;
        for (const double until = q.t + 30; q.t < until;) {
            const double h = -q.p.z;
            const Vec3 c = pg.ring(2).c;
            Vec3 want{ (c.x - q.p.x) * 2, (c.y - q.p.y) * 2, h > -c.z + 5 ? 14.0 : h > -c.z ? 9.0 : 0.0 };
            if (how == 1) want.z = 12;
            if (how == 2 && pg.next() >= 1) want = { 14, 0, 5 };
            if (how == 3 && pg.next() >= 1) want = { 0, 0, 0 };
            if (how == 4 && want.z > 0) want.z = 3.5;
            q.steer(want);
            step();
            if (pg.next() >= 1) begun = true;
            if ((how == 0 || how == 4) && pg.dives() > before) break;
            if (how == 1 && (n.low > low || h < 2.2)) break;
            if (how == 2 && n.missed > missed) break;
            if (how == 3 && begun && !pg.next()) { n.given_up++; break; }
        }
        if (how == 1) stand(pg.ring(0).c + Vec3{ 12, 0, 0 }, 5);   // (and up again)
    }
    // Round the loop drawn over the gate, from before it to after it, so many times, in secs each.
    void loop(int way, double turns, double secs, double side = 0, double r = 5) {
        if (!pg.gate_up()) return;
        const Vec3 c = pg.gate().c, nrm = pg.gate_normal() * (double)way, up{ 0, 0, -1 }, mid = c + up * r + pg.gate().x * side;
        q.t += 1;
        const int steps = (int)(secs * 100 * (turns + 0.2));
        for (int i = 0; i <= steps; i++) {
            const double a = -0.1 * 2 * kPi + 2 * kPi * i / (secs * 100);
            q.p = mid + (up * -std::cos(a) + nrm * std::sin(a)) * r;
            q.v = (up * std::sin(a) + nrm * std::cos(a)) * (2 * kPi * r / secs);
            q.t += 0.01;
            step();
        }
        q.k = (int)std::lround(q.t * 100);
    }
    void restart() {
        g.a->restart(q.t);
        g.b->restart(q.t);
        look("down");
    }
    void again() {
        g.a->again(q.t);
        g.b->again(q.t);
        look("button");
    }
    void moved() {
        g.a->moved(q.t, f);
        g.b->moved(q.t, f);
        look("moved");
    }
    void land() {
        g.a->landed(q.t);
        g.b->landed(q.t);
        for (double later : { 0.0, 0.5, 5.0, 14.0, 16.0, 30.0 }) look("landed", later);
        n.landings++;
    }
    void done(uint32_t seed) {
        g.done(pair, "freestyle-playground", seed);
        n.pictures += pair.steps;
        n.steps = std::max(n.steps, g.b->vm().worst());
        n.peak = std::max(n.peak, g.b->vm().peak());
    }
};

// As the flights every game gets (played_same): to the first target, standing still, out of the
// field, by the side of the target; Down, the button, a landing and a second flight - in the open
// and in a play area, under a high ceiling and a low one - with a dive wherever there is a tower.
void general(uint32_t seed, Seen& n) {
    Field f0 = field(seed % 2 ? 120 : 70, seed % 4 ? 120 : 30);
    if (seed % 3 == 1) f0.play.set(square(seed % 2 ? 60 : 45, 20, 0));
    Flight x(seed, f0, n);
    Field& f = x.f;
    Pilot& q = x.q;
    x.look("before");
    x.take_off(10);
    auto leg = [&](double secs, int how) {
        for (const double until = q.t + secs; q.t < until;) {
            Vec3 to;
            const bool has = x.g.a->targets(&to, 1) > 0;
            if (how == 0 && has) q.to(to, 12);
            else if (how == 1) q.to(q.p, 1, true);
            else if (how == 2) q.to({ f.radius + 60, 0, -10 }, 15);
            else if (how == 3 && has) {
                const Vec3 d = to - q.p;
                const double l = std::max(1e-6, std::hypot(d.x, d.y));
                q.to({ to.x + d.x / l * 8 - d.y / l * 6, to.y + d.y / l * 8 + d.x / l * 6, to.z }, 12);
            } else q.to({ 0, 0, -10 }, 12);
            x.step();
        }
    };
    leg(25, 0);
    x.dive(0);
    leg(10, 1);
    leg(25, 2);
    leg(20, 0);
    leg(20, 3);
    x.dive(0);
    x.restart();
    n.down++;
    leg(10, 0);
    x.dive(seed % 2);
    x.again();
    n.button++;
    leg(10, 0);
    x.dive(0);
    x.land();
    if (x.pg.up() || x.pg.box_up() || x.pg.gate_up()) n.best += !x.g.a->best_text().empty();
    x.take_off(11);
    n.second++;
    leg(15, 0);
    x.dive(0);
    leg(10, 1);
    x.done(seed);
}

// Every rule of it, one after the other.
void rules(uint32_t seed, Seen& n) {
    const std::vector<motion::TrickMove>& moves = motion::trick_moves();
    Field f0 = field(120, 120);
    if (seed % 3 == 0) {   // in a play area
        Area a;
        const Vec3 c[4] = { { -40, -50, -8 }, { 110, -50, -8 }, { 110, 70, -8 }, { -40, 70, -8 } };
        for (const Vec3& p : c) a.c[a.n++] = p;
        f0.play.set(a);
    }
    if (seed % 5 >= 2) {   // ground that climbs away from the take-off, one way or another: what stands there is as much higher
        f0.ground.ok = true;
        f0.ground.a = seed % 5 == 2 ? -0.06 : seed % 5 == 3 ? 0.0 : 0.05;
        f0.ground.b = seed % 5 == 2 ? 0.0 : seed % 5 == 3 ? 0.07 : -0.05;
    }
    Flight x(seed, f0, n);
    const Playground& pg = x.pg;
    Pilot& q = x.q;
    q.yaw = seed * 40;
    x.look("before");
    x.take_off(10);
    x.fly({ 0, 0, -10 }, 3, 0.5);
    CHECK(pg.up() && pg.box_up() && pg.gate_up());
    if (!(pg.up() && pg.box_up() && pg.gate_up())) { x.done(seed); return; }
    n.risen += -pg.ring(0).c.z > 20.5 || -pg.gate().c.z > 9.5;

    // The tower: a whole dive, the first of them the best; one that goes on under the floor; one
    // off to a side after the first ring; one stopped after the first ring; and a second whole one.
    x.dive(0);
    x.stand(pg.ring(0).c + Vec3{ 15, 0, 0 }, 1300);   // (long after: the next station is not multiplied)
    x.dive(1);
    x.dive(2);
    x.dive(3);
    x.stand(pg.ring(0).c + Vec3{ 15, 0, 0 }, 1300);
    x.dive(4);
    x.stand(pg.ring(0).c + Vec3{ 15, 0, 0 }, 1300);
    n.chain_over++;

    // The box. A trick out of it is the Trick Score's alone.
    const int first = pg.asked();
    CHECK(first >= 0);
    const int other = (first + 1) % 4;   // (the library's first are flips and rolls)
    int was = pg.tricks();
    x.trick(landed(moves[first]));
    n.outside += pg.tricks() == was;
    // In it: any trick its points, the one asked for twice - and then another is asked for.
    x.stand(pg.box(), 30);
    x.trick(landed(moves[other]));
    n.other += pg.tricks() == was + 1 && pg.asked() == first;
    x.trick(landed(moves[first], 2));
    n.asked += pg.tricks() == was + 2 && pg.asked() != first;
    n.same_station += pg.mult() == 1;
    motion::Trick orbit;
    orbit.kind = motion::TrickKind::kOrbit;
    orbit.points = 50;
    was = pg.tricks();
    x.trick(orbit);
    n.orbit += pg.tricks() == was;
    // Just out of it, the trick read a moment later still counts; long after, not.
    int hard = 0;
    while (motion::trick_move_level(moves[hard]) < 2) hard++;
    x.stand(pg.box() + Vec3{ 30, 0, 0 }, 5);
    x.trick(landed(moves[hard]));
    n.late += pg.tricks() == was + 1;
    x.stand(pg.box() + Vec3{ 30, 0, 0 }, 100);
    x.trick(landed(moves[hard]));
    n.too_late += pg.tricks() == was + 1;
    // The moves asked for, one after the other: harder ones come.
    x.stand(pg.box(), 5);
    for (int i = 0; i < 7; i++) {
        const int now = pg.asked();
        x.trick(landed(moves[now]));
        n.asked += pg.asked() != now;
        for (int j = 0; j < 3; j++) { q.steer({}); x.step(); }
    }
    // Levelled by Betaflight it does not turn over: a yaw spin is all there is to ask for.
    x.f.angle_mode = true;
    x.stand(pg.box(), 5);
    n.levelled += moves[pg.asked()].kind == motion::TrickKind::kYawSpin;
    x.trick(landed(moves[pg.asked()]));
    x.f.angle_mode = false;
    x.stand(pg.box(), 5);
    x.stand(pg.box() + Vec3{ 0, 30, 0 }, 1300);

    // The gate: through, over the top and through again is a loop; slower is less; twice round is two.
    const int way = seed % 2 ? 1 : -1;
    x.loop(way, 1, 3);
    x.stand(pg.gate().c + Vec3{ 0, 0, -30 }, 1300);
    n.timed_out += !pg.looping();   // (through it a second time starts the next one: not closed in time)
    x.loop(way, 1, 5);
    x.loop(-way, 2, 3);
    x.loop(way, 1, 3, 2.5);
    // Round too wide a way, beside it, or too slowly: none.
    int had = pg.loops();
    x.loop(way, 1, 3, 6);
    x.loop(way, 1, 7);
    n.wide += pg.loops() == had;
    {   // Through it and round its side at its own height, not over it: none.
        const Vec3 c = pg.gate().c, nrm = pg.gate_normal(), gx = pg.gate().x;
        q.t += 10;
        for (int i = 0; i <= 400; i++) {
            const double a = -0.3 + 2 * kPi * i / 300;
            q.p = c + gx * (5 - 5 * std::cos(a)) + nrm * (5 * std::sin(a));
            q.v = {};
            q.t += 0.01;
            x.step();
        }
        q.k = (int)std::lround(q.t * 100);
        n.beside += pg.loops() == had;
    }
    x.stand(pg.gate().c + Vec3{ 0, 0, -30 }, 1300);

    // One station soon after another: twice its points, and the third three times. The same one again is not another.
    x.stand(pg.box(), 5);
    x.trick(landed(moves[hard]));
    x.loop(way, 1, 3);
    x.stand(pg.box(), 5);
    x.trick(landed(moves[pg.asked()]));
    x.trick(landed(moves[hard]));
    x.dive(0);

    // Out of the field, and back.
    x.fly({ x.f.radius + 80, 0, -12 }, 30, 8, false);
    x.stand({ 0, 0, -10 }, 20);

    // Down: from the start; the button: everything somewhere else. Then it lands, and how it went is read.
    if (seed % 2) {
        x.restart();
        n.down++;
        x.fly({ 0, 0, -10 }, 3, 0.5);
        x.stand(pg.box_up() ? pg.box() : Vec3{ 0, 0, -10 }, 5);
        if (pg.asked() >= 0) x.trick(landed(moves[pg.asked()]));
    }
    x.again();
    n.button++;
    x.fly({ 0, 0, -10 }, 3, 0.5);
    x.loop(way, 1, 3);
    x.dive(0);
    if (seed % 4 == 1) {   // (the clock is another: no landing, and it is up again at once)
        x.g.a->other_clock();
        x.g.b->other_clock();
        x.look("other clock");
        x.q.t += 5;
        x.q.k = (int)std::lround(x.q.t * 100);
        x.fly({ 0, 0, -10 }, 3, 0.5);
        x.dive(0);
        n.other_clock++;
    }
    x.land();
    n.best += !x.g.a->best_text().empty();
    // Down and the button on the ground, while that is read.
    if (seed % 3 == 1) { x.restart(); n.down_landed++; for (double later : { 1.0, 20.0 }) x.look("down, landed", later); }
    if (seed % 3 == 2) { x.again(); n.button_landed++; for (double later : { 1.0, 20.0 }) x.look("button, landed", later); }
    // A second flight.
    x.take_off(11);
    n.second++;
    x.fly({ 0, 0, -11 }, 3, 0.5);
    x.dive(0);
    x.stand(pg.box_up() ? pg.box() : Vec3{ 0, 0, -10 }, 5);
    if (pg.asked() >= 0) x.trick(landed(moves[pg.asked()]));
    x.loop(-way, 1, 3);
    x.land();
    x.done(seed);
}

// Ceilings: under a low one there is no tower and no room to loop, and a smaller box that asks for
// nothing that ends lower; under a lower one nothing at all; under a middling one all three, lower.
void ceilings(uint32_t seed, Seen& n) {
    const std::vector<motion::TrickMove>& moves = motion::trick_moves();
    const double limit = seed % 3 == 0 ? 12 : seed % 3 == 1 ? 18 : 22;
    Flight x(seed, field(120, limit), n);
    const Playground& pg = x.pg;
    x.take_off(limit > 12 ? 6 : 4);
    x.fly({ 0, 0, limit > 12 ? -6.0 : -4.0 }, 3, 3);
    if (limit == 18) {
        CHECK(!pg.up() && !pg.gate_up() && pg.box_up() && pg.box_side() == 10);
        n.small_box += pg.box_up() && pg.box_side() < 12;
        n.no_gate += !pg.gate_up();
        x.stand(pg.box(), 5);
        for (int i = 0; i < 8; i++) {
            const int now = pg.asked();
            x.trick(landed(moves[now]));
            n.asked += pg.asked() != now;
        }
        x.f.angle_mode = true;
        x.stand(pg.box(), 5);
        n.levelled += moves[pg.asked()].kind == motion::TrickKind::kYawSpin;
        x.trick(landed(moves[pg.asked()]));
        x.f.angle_mode = false;
        x.stand(pg.box(), 5);
        // Out of the field: with no tower, the ceiling is why.
        x.fly({ 200, 0, -6 }, 30, 8, false);
        x.stand({ 0, 0, -6 }, 20);
    } else if (limit == 12) {
        CHECK(!pg.up() && !pg.gate_up() && !pg.box_up());
    } else {
        CHECK(pg.up() && pg.gate_up() && pg.box_up());
        x.dive(0);
        x.stand(pg.box(), 5);
        for (int i = 0; i < 8; i++) {
            const int now = pg.asked();
            if (now < 0) break;
            x.trick(landed(moves[now]));
            n.asked += pg.asked() != now;
        }
        x.loop(1, 1, 3, 0, 4);
    }
    // The ceiling is taken away in the air: what there was no room for comes up.
    x.f.limit = 120;
    x.fly({ 0, 0, -8 }, 3, 5);
    x.dive(0);
    x.restart();
    x.fly({ 0, 0, -8 }, 3, 3);
    x.land();
    x.take_off(9);
    x.fly({ 0, 0, -9 }, 3, 3);
    x.dive(0);
    x.done(seed);
}

// Play areas with no room: too narrow anywhere, or wide enough but nowhere 30 m from the take-off.
// Then another area (in the air, or on the ground), and the button.
void areas(uint32_t seed, Seen& n) {
    Field f0 = field(120, 120);
    const bool narrow = seed % 2;
    f0.play.set(narrow ? square(6, 0, 0) : square(20, 0, 0));
    Flight x(seed, f0, n);
    const Playground& pg = x.pg;
    x.take_off(8);
    x.fly({ 0, 0, -8 }, 3, 5);
    CHECK(!pg.up() && !pg.box_up() && !pg.gate_up());
    if (seed % 4 < 2) {
        // Down and the button: looked for again, and still none.
        x.restart();
        x.fly({ 0, 0, -8 }, 3, 1);
        x.again();
        x.fly({ 0, 0, -8 }, 3, 3);
        // Another area, in the air.
        x.f.play.set(square(70, 20, 0));
        x.moved();
        n.moved++;
        x.fly({ 0, 0, -8 }, 3, 3);
        CHECK(pg.up());
        x.dive(0);
        x.land();
    } else {
        // Landed where there is no room; another area on the ground, and up again within the moment.
        x.fly({ 0, 0, -8 }, 3, 0.7);
        x.land();
        x.f.play.set(square(70, 20, 0));
        x.moved();
        n.moved_down++;
        x.take_off(9);
        x.fly({ 0, 0, -9 }, 3, 3);
        CHECK(pg.up());
        x.dive(0);
        // And back into the small one, in the air: what was up is gone, and there is no room.
        x.f.play.set(narrow ? square(6, 0, 0) : square(20, 0, 0));
        x.moved();
        n.moved++;
        x.stand({ 0, 0, -8 }, 300);
        x.again();
        x.stand({ 0, 0, -8 }, 300);
        x.land();
    }
    x.done(seed);
}

}  // namespace

void playground_same() {
    Seen n;
    for (uint32_t seed = 1; seed <= 12; seed++) general(seed, n);
    const int general_pictures = n.pictures;
    for (uint32_t seed = 1; seed <= 12; seed++) rules(seed, n);
    for (uint32_t seed = 1; seed <= 9; seed++) ceilings(seed, n);
    for (uint32_t seed = 1; seed <= 8; seed++) areas(seed, n);
    std::printf("  freestyle-playground: %d steps a picture at the most, %zu KB at the most\n", n.steps, n.peak >> 10);
    CHECK(n.steps > 0 && n.steps < 500);
    CHECK(n.labels > 1000);
    // Each rule happened, in both.
    CHECK(n.dives >= 60);
    CHECK(n.best_dives >= 24);
    CHECK(n.plain_dives >= 12);
    CHECK(n.low >= 12);
    CHECK(n.missed >= 12);
    CHECK(n.given_up >= 12);
    CHECK(n.pull_out > 0 && n.level_out > 0 && n.ring_of > 0);
    CHECK(n.outside >= 12 && n.other >= 12 && n.asked >= 12 * 8);
    CHECK(n.orbit >= 12 && n.late >= 12 && n.too_late >= 12);
    CHECK(n.in_box_words > 0 && n.levelled >= 12);
    CHECK(n.loops >= 12 * 6);
    CHECK(n.over > 0 && n.back > 0);
    CHECK(n.timed_out >= 12 && n.wide >= 12 && n.beside >= 12);
    CHECK(n.x2 >= 12 && n.x3 >= 12 && n.same_station >= 12 && n.another > 0);
    CHECK(n.far > 0 && n.low_ceiling > 0 && n.small_box >= 3 && n.no_gate >= 3);
    CHECK(n.no_room > 0 && n.narrow > 0 && n.looking > 0 && n.moved >= 4 && n.moved_down >= 2);
    CHECK(n.down >= 12 && n.button >= 12 && n.down_landed >= 3 && n.button_landed >= 3);
    CHECK(n.landings >= 40 && n.second >= 24 && n.other_clock >= 2 && n.best >= 20 && n.risen >= 2);
    std::printf("  freestyle-playground as a script against the built-in: %d pictures (%d of them the flights every game gets), %d labels, %s\n", n.pictures, general_pictures,
                n.labels, fails ? "see above" : "the same");
    std::printf("  dives %d (a best %d, not one %d, under the floor %d, a ring missed %d, given up %d; PULL OUT read %d times)\n", n.dives, n.best_dives, n.plain_dives, n.low,
                n.missed, n.given_up, n.pull_out);
    std::printf("  tricks: out of the box %d, in it another move %d, the move asked for %d, an orbit %d, a moment late %d, too late %d, levelled %d\n", n.outside, n.other, n.asked,
                n.orbit, n.late, n.too_late, n.levelled);
    std::printf("  loops %d (not closed in time %d, too wide or too slow %d, beside it %d), stations x2 %d, x3 %d, the same one again %d\n", n.loops, n.timed_out, n.wide, n.beside,
                n.x2, n.x3, n.same_station);
    std::printf("  too far out %d pictures, no room under the ceiling %d, a small box %d, no gate %d, no room in the area %d, too narrow %d, another area %d + %d on the ground\n",
                n.far, n.low_ceiling, n.small_box, n.no_gate, n.no_room, n.narrow, n.moved, n.moved_down);
    std::printf("  Down %d + %d landed, the button %d + %d landed, landings %d, second flights %d, another clock %d, a best %d, on rising ground %d\n", n.down, n.down_landed,
                n.button, n.button_landed, n.landings, n.second, n.other_clock, n.best, n.risen);
    std::printf("  words read: RING n OF 3 %d pictures, LEVEL OUT %d, OVER THE TOP %d, BACK THROUGH IT %d, IN THE BOX %d, ANOTHER STATION NOW %d, LOOKING FOR ROOM %d\n", n.ring_of,
                n.level_out, n.over, n.back, n.in_box_words, n.another, n.looking);
}
