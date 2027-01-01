#include "ar/lockdown.hpp"
#include "tools/test/armod_same.hpp"

// Lockdown: the flights every game gets, and then its own - in a room with a size given, in a room with none, in
// the open and in a play area: machines faced and downed, in the middle and off it; a back turned to them until
// there is no health left, and the run that starts by itself after it; one flown at and one left behind; Down, the
// button, a landing with its summary and a second flight; and long flights, to the waves with the most machines.
// What happened is read off the built-in game, a picture at a time, and counted.
namespace {

double flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct Tally {
    int pictures = 0, labels = 0, label_off = 0;
    int up[Lockdown::kKinds] = {}, down[Lockdown::kKinds] = {};
    int middle = 0, edge = 0;                      // shots that hit
    int empty = 0, idle = 0;                       // reloads: by an empty magazine, and by itself
    int waves = 0, most_wave = 0, most_up = 0, most_left = 0;
    int struck = 0, overrun = 0, next_run = 0;
    int most_times = 0, chain_lost = 0;
    int near = 0, lost = 0;                        // gone and up elsewhere: come too near, and left behind
    int two_aim = 0, far = 0, no_room = 0, put_off = 0;
    int cues = 0, cue_off = 0, missed = 0;         // sounds, and those only one of the two gave; shots at nothing
    int downs = 0, agains = 0, landings = 0, most_steps = 0;
};

struct Flight {
    Both g;
    const Lockdown& a;
    Pair pair;
    Field f;
    Pilot q;
    Tally& n;
    Vec3 stand;
    // The built-in game as it was after the picture before.
    Lockdown::Machine was[Lockdown::kMostUp];
    int was_n = 0, was_downed = 0, was_hurt = 0, was_times = 1;
    bool was_reloading = false;
    Lockdown::State was_state = Lockdown::kPause;

    Flight(uint32_t seed, const Field& field, const Vec3& stand, Tally& n)
        : g("lockdown", GameId::kLockdown, seed), a(static_cast<const Lockdown&>(*g.a)), pair{ *g.a, *g.b }, f(field), n(n), stand(stand) {
        pair.st.look = seed % 4 == 0 ? Look::kLowPoly : Look::kNeon;
    }

    // The words beside the sight: Pair does not look at them.
    void labels(double t) {
        Mesh2D m;
        const Pen pen(pair.lens, q.pose(), 0.5f, &m);
        Scene sa, sb;
        g.a->labels(t, pen, pair.st, &sa);
        g.b->labels(t, pen, pair.st, &sb);
        bool ok = sa.labels == sb.labels;
        for (int i = 0; ok && i < sa.labels; i++) {
            const Label &x = sa.label[i], &y = sb.label[i];
            ok = x.x == y.x && x.y == y.y && x.colour.r == y.colour.r && x.colour.g == y.colour.g && x.colour.b == y.colour.b && x.alpha == y.alpha && x.size == y.size && !std::strcmp(x.text, y.text);
        }
        n.labels += sa.labels;
        if (!ok && !n.label_off++) std::printf("  lockdown: the labels differ at %.2f: %d against %d\n", t, sa.labels, sb.labels);
    }

    void step() {
        f.flown.add(q.p);
        if (f.room.on) f.room.hold(f.home, q.p);
        if (by_button) {   // (pressed now and then, let go, and held for a while)
            const double at = std::fmod(q.t, 5);
            const bool held = at < 0.3 || (at > 1 && at < 1.05) || (at > 2 && at < 4);
            g.a->trigger(held);
            g.b->trigger(held);
        }
        g.a->take_cues();
        g.b->take_cues();
        const int shots = a.shots();
        pair.step(q, f);
        const CueSet ca = g.a->take_cues(), cb = g.b->take_cues();
        n.cues += ca != 0;
        n.cue_off += ca != cb;
        n.missed += (ca & cue_bit(Cue::kShot)) && !(ca & cue_bit(Cue::kHit));
        CHECK(!(ca & cue_bit(Cue::kShot)) || a.shots() == shots - 1 || a.shots() == Lockdown::kShots - 1);   // (loaded again, and fired at once)
        labels(q.t);
        n.pictures++;
        // What happened in this picture.
        const double k = a.scale();
        bool gone[Lockdown::kMostUp];
        for (int i = 0; i < was_n; i++) {
            gone[i] = true;
            for (int j = 0; j < a.machines(); j++) {
                const Lockdown::Machine& m = a.machine(j);
                if (m.born != was[i].born) continue;
                gone[i] = false;
                if (m.hp == was[i].hp - 2) n.middle++;
                if (m.hp == was[i].hp - 1) n.edge++;
                if (was[i].aims >= 0 && m.aims < 0 && m.hit == q.t) n.put_off++;
            }
        }
        int moved = 0;
        for (int i = 0; i < was_n; i++) {
            if (!gone[i] || was[i].away < 0) continue;
            moved++;                               // (gone, and up elsewhere)
            if (flat(q.p, was[i].c) < Lockdown::kTooNearM * k * 1.1) n.near++; else n.lost++;
        }
        if (a.downed() > was_downed)
            for (int i = 0; i < was_n; i++)
                if (gone[i] && was[i].away < 0) n.down[was[i].kind]++;
        int came = 0, aiming = 0;
        for (int j = 0; j < a.machines(); j++) {
            came += a.machine(j).born == q.t;
            aiming += a.machine(j).aims >= 0;
        }
        for (int j = 0; j < a.machines() && came > moved; j++)
            if (a.machine(j).born == q.t) { n.up[a.machine(j).kind]++; break; }
        n.two_aim += aiming > 1;
        if (a.reloading() && !was_reloading) (a.shots() ? n.idle : n.empty)++;
        if (a.state() == Lockdown::kPause && was_state == Lockdown::kWave) n.waves++;
        if (a.state() == Lockdown::kOver && was_state != Lockdown::kOver) n.overrun++;
        if (a.state() != Lockdown::kOver && was_state == Lockdown::kOver) n.next_run++;
        if (a.hurt() > was_hurt) { n.struck += a.hurt() - was_hurt; n.chain_lost += was_times > 1; }
        n.most_wave = std::max(n.most_wave, a.wave());
        n.most_up = std::max(n.most_up, a.machines());
        n.most_left = std::max(n.most_left, a.left());
        n.most_times = std::max(n.most_times, a.times());
        GameText says;
        g.a->text(q.t, true, &says);
        n.far += std::strstr(says.sub, "FLY BACK") != nullptr;
        n.no_room += std::strstr(says.sub, "TOO SMALL") != nullptr;
        was_n = a.machines();
        for (int j = 0; j < was_n; j++) was[j] = a.machine(j);
        was_downed = a.downed();
        was_hurt = a.hurt();
        was_times = a.times();
        was_reloading = a.reloading();
        was_state = a.state();
    }

    bool by_button = false;
    void fire_with_button() {
        by_button = true;
        g.a->set_option(q.t, "fire", 1);
        g.b->set_option(q.t, "fire", 1);
        CHECK(g.a->takes_trigger() && g.b->takes_trigger());
    }
    void aim_by_itself(bool on = true) {
        g.a->set_option(q.t, "aim", on);
        g.b->set_option(q.t, "aim", on);
    }
    void take_off() {
        const double up = -stand.z;
        while (-q.p.z < up - 0.2) { q.to({ q.p.x, q.p.y, -up }, f.room.on ? 1 : 6); step(); }
    }
    // Turned to them, and off their middle by so many degrees.
    void face(double secs, double off = 0) {
        for (const double until = q.t + secs; q.t < until;) { ar_pilot::fly_lockdown(q, a, stand, 150, off); step(); }
    }
    // Its back to them: nothing is fired, and their shots arrive.
    void back(double secs, bool until_over = false) {
        for (const double until = q.t + secs; q.t < until && !(until_over && a.state() == Lockdown::kOver);) {
            q.to(stand, 1, true);
            if (a.machines()) q.yaw = std::atan2(a.machine(0).c.y - q.p.y, a.machine(0).c.x - q.p.x) / kDeg + 180;
            step();
        }
    }
    // At a machine, not looking at it: it goes, and is up elsewhere.
    void fly_at(double secs) {
        for (const double until = q.t + secs; q.t < until;) {
            const double speed = f.room.on ? 1.5 : 12;
            if (a.machines()) {
                const Vec3 c = a.machine(0).c;
                q.to({ c.x, c.y, stand.z }, speed);
                q.yaw = std::atan2(c.y - q.p.y, c.x - q.p.x) / kDeg + 90;
            } else q.to(stand, speed, true);
            step();
        }
    }
    // Away from where it stood, its back to them: they are left behind.
    void fly_off(double secs, const Vec3& to) {
        for (const double until = q.t + secs; q.t < until;) {
            q.to(to, f.room.on ? 1.5 : 12, true);
            if (norm(q.v) < 1 && a.machines()) q.yaw = std::atan2(a.machine(0).c.y - q.p.y, a.machine(0).c.x - q.p.x) / kDeg + 180;
            step();
        }
    }
    // The flight starts over (Down, the button, another clock, another play area): what was up is gone.
    void anew() {
        was_n = was_downed = was_hurt = 0;
        was_times = 1;
        was_reloading = false;
        was_state = Lockdown::kPause;
    }
    void down() {
        g.a->restart(q.t);
        g.b->restart(q.t);
        anew();
        n.downs++;
    }
    void button() {
        g.a->again(q.t);
        g.b->again(q.t);
        anew();
        n.agains++;
    }
    void land() {
        g.a->landed(q.t);
        g.b->landed(q.t);
        for (double later : { 0.5, 5.0, 14.0, 16.0, 30.0 }) { pair.look(q, "landed", later); labels(q.t + later); }
        anew();
        n.landings++;
    }
    void done(uint32_t seed) {
        g.done(pair, "lockdown", seed);
        n.most_steps = std::max(n.most_steps, g.b->vm().worst());
    }
};

Field room(double size) {
    Field f = field();
    f.room.on = true;
    f.room.size = size;
    return f;
}

}  // namespace

void lockdown_same() {
    played_same("lockdown", GameId::kLockdown, 6, 3);

    struct Place { const char* name; Field f; Vec3 stand, off; };
    Field area = field(), small = field();
    area.play.set(square(60, 20, 0));
    small.play.set(square(6, 30, 0));
    const Place places[] = {
        { "a room of 8 m", room(8), { 4, 0, -1.2 }, { 1, 2.5, -1.2 } },
        { "a room of 20 m", room(20), { 6, 2, -1.3 }, { 17, -6, -1.3 } },
        { "a room, no size", room(0), { 1.5, 0, -1.2 }, { 11, 4, -1.2 } },
        { "the open", field(), { 20, 0, -10 }, { -75, 30, -10 } },
        { "a play area", area, { 25, 0, -10 }, { 70, 45, -10 } },
    };
    Tally all;
    uint32_t seed = 0;
    for (const Place& p : places) {
        Tally n;
        for (int round = 0; round < 2; round++) {
            Flight x(++seed, p.f, p.stand, n);
            x.pair.look(x.q, "before");
            x.take_off();
            x.face(55);                            // in their middle
            x.face(35, 2.5);                       // off it
            x.back(90, true);                      // until there is no health left,
            x.back(Lockdown::kAgainS + 1.5);           // and the next run starts by itself
            x.face(25);
            x.back(20);                            // a chain, and a hit taken
            x.face(15);
            x.fly_at(14);
            x.face(6);
            x.fly_off(16, p.off);
            x.stand = p.off;
            x.face(10);
            x.stand = p.stand;
            x.face(12);
            x.down();
            x.face(14);
            x.button();
            x.face(14);
            x.land();
            x.take_off();                          // a second flight
            x.face(25);
            x.back(12);
            x.land();
            x.done(seed);
        }
        std::printf("  lockdown in %s: %d pictures; up %d/%d/%d, downed %d/%d/%d (scouts/wardens/overseers); hits %d middle %d edge; reloads %d empty %d idle; "
                    "%d waves done, to wave %d; struck %d, put off %d, overrun %d, next run %d; x%d at the most, chain lost %d; too near %d, left behind %d; Down %d, the button %d, landings %d\n",
                    p.name, n.pictures, n.up[0], n.up[1], n.up[2], n.down[0], n.down[1], n.down[2], n.middle, n.edge, n.empty, n.idle, n.waves, n.most_wave, n.struck, n.put_off,
                    n.overrun, n.next_run, n.most_times, n.chain_lost, n.near, n.lost, n.downs, n.agains, n.landings);
        CHECK(n.label_off == 0 && n.labels > 0 && n.cue_off == 0 && n.cues > 100 && n.missed == 0);
        CHECK(n.up[Lockdown::kScout] > 20 && n.up[Lockdown::kWarden] > 2 && n.down[Lockdown::kScout] > 20 && n.down[Lockdown::kWarden] > 2);
        CHECK(n.middle > 50 && n.edge > 20 && n.empty > 0 && n.idle > 2);
        CHECK(n.waves >= 6 && n.struck >= 12 && n.overrun >= 2 && n.next_run >= 2);
        CHECK(n.most_times >= 2 && n.chain_lost >= 1);
        CHECK(n.near >= 1 && n.lost >= 1 && n.put_off >= 10);
        CHECK(n.downs == 2 && n.agains == 2 && n.landings == 4);
        all.pictures += n.pictures;
        all.most_steps = std::max(all.most_steps, n.most_steps);
    }

    // Long flights by one who turns to them: to the waves with the most machines, the most at once, two taking aim, and overseers.
    Tally n;
    for (const Place& p : { places[0], places[3] }) {
        Flight x(++seed, p.f, p.stand, n);
        x.take_off();
        x.face(520);
        x.land();
        x.done(seed);
    }
    std::printf("  lockdown, long flights: %d pictures; to wave %d, %d left at the most, %d up at once, %d overseers up and %d downed, two taking aim in %d pictures, x%d at the most, struck %d\n",
                n.pictures, n.most_wave, n.most_left, n.most_up, n.up[2], n.down[2], n.two_aim, n.most_times, n.struck);
    CHECK(n.label_off == 0 && n.cue_off == 0);
    CHECK(n.most_wave >= 10 && n.most_left == 12 && n.most_up == Lockdown::kMostUp && n.up[Lockdown::kOverseer] >= 2 && n.down[Lockdown::kOverseer] >= 2 && n.two_aim > 0 && n.most_times == 5);
    all.pictures += n.pictures;
    all.most_steps = std::max(all.most_steps, n.most_steps);

    // Out of the field, and out of the play area: nothing comes up there, and what is up is left behind. And with it
    // the clock that is another all at once, and the play area that is another: the flight starts over.
    Tally o;
    int up_out = 0;
    for (const Place& p : { places[3], places[4] }) {
        Flight x(++seed, p.f, p.stand, o);
        x.q.p = { 150, 0, 0 };                     // taking off out there: no wave begins
        x.take_off();
        x.fly_off(7, { 150, 0, -10 });
        up_out += x.a.wave() + x.a.machines();
        x.fly_off(14, p.stand);
        x.face(12);
        x.fly_off(22, { 190, 0, -10 });
        x.fly_off(16, p.stand);
        x.face(12);
        x.g.a->other_clock();
        x.g.b->other_clock();
        x.anew();
        x.pair.look(x.q, "another clock");
        x.labels(x.q.t);
        x.face(14);
        x.f.play.set(square(45, 30, 10));
        x.g.a->moved(x.q.t, x.f);
        x.g.b->moved(x.q.t, x.f);
        x.anew();
        x.face(14);
        x.land();
        x.done(seed);
    }
    std::printf("  lockdown, out of the field: %d pictures, told to fly back in %d, left behind %d; then another clock, and another play area\n", o.pictures, o.far, o.lost);
    CHECK(o.far > 1000 && !up_out && o.lost >= 1 && o.label_off == 0);
    all.pictures += o.pictures;
    all.most_steps = std::max(all.most_steps, o.most_steps);

    // A play area with no room for it: said, and nothing comes up.
    Tally t;
    {
        Flight x(++seed, small, { 30, 0, -10 }, t);
        x.q.p = { 30, 0, 0 };
        x.take_off();
        x.face(20);
        x.land();
        x.done(seed);
    }
    std::printf("  lockdown, a play area too small: %d pictures, said in %d, %d up\n", t.pictures, t.no_room, t.up[0] + t.up[1] + t.up[2]);
    CHECK(t.no_room > 200 && t.up[0] + t.up[1] + t.up[2] == 0 && t.label_off == 0);
    all.pictures += t.pictures;
    all.most_steps = std::max(all.most_steps, t.most_steps);
    std::printf("  lockdown, its own flights: %d pictures, %d steps of the script a picture at the most\n", all.pictures, all.most_steps);
    CHECK(all.most_steps < 600);
}

// Fired with the pilot's button: at machines, and at nothing.
void lockdown_button_same() {
    struct Place { const char* name; Field f; Vec3 stand, off; };
    Field area = field(), small = field();
    area.play.set(square(60, 20, 0));
    small.play.set(square(6, 30, 0));
    const Place places[] = {
        { "a room of 8 m", room(8), { 4, 0, -1.2 }, { 1, 2.5, -1.2 } },
        { "a room of 20 m", room(20), { 6, 2, -1.3 }, { 17, -6, -1.3 } },
        { "a room, no size", room(0), { 1.5, 0, -1.2 }, { 11, 4, -1.2 } },
        { "the open", field(), { 20, 0, -10 }, { -75, 30, -10 } },
        { "a play area", area, { 25, 0, -10 }, { 70, 45, -10 } },
    };
    uint32_t seed = 40;
    int pictures = 0;
    for (const Place& p : places) {
        Tally b;
        Flight x(++seed, p.f, p.stand, b);
        x.fire_with_button();
        x.pair.look(x.q, "before, with the button");
        x.g.a->set_button(0, false);
        x.g.b->set_button(0, false);
        x.pair.look(x.q, "before, without a button");
        x.g.a->set_button(0, true);
        x.g.b->set_button(0, true);
        x.take_off();
        x.face(70);
        x.face(15, 40);                            // off them: at nothing
        x.back(20);
        x.down();
        x.face(20);
        x.land();
        x.done(seed);
        std::printf("  lockdown with the button in %s: %d pictures, hits %d, at nothing %d, downed %d, reloads %d empty %d idle\n", p.name, b.pictures, b.middle + b.edge, b.missed,
                    b.down[0] + b.down[1] + b.down[2], b.empty, b.idle);
        CHECK(b.label_off == 0 && b.cue_off == 0 && b.middle + b.edge > 20 && b.missed > 20 && b.down[0] > 3 && b.empty > 1);
        pictures += b.pictures;
        CHECK(b.most_steps < 600);
    }
    std::printf("  lockdown with the button: %d pictures\n", pictures);
}

// The gun that aims by itself, fired by itself and with the button: at what the nose is not on, turned off and on in the air.
void lockdown_aim_same() {
    struct Place { const char* name; Field f; Vec3 stand, off; };
    const Place places[] = {
        { "a room of 8 m", room(8), { 4, 0, -1.2 }, { 1, 2.5, -1.2 } },
        { "a room, no size", room(0), { 1.5, 0, -1.2 }, { 11, 4, -1.2 } },
        { "the open", field(), { 20, 0, -10 }, { -75, 30, -10 } },
    };
    uint32_t seed = 60;
    for (const Place& p : places)
        for (const bool button : { false, true }) {
            Tally b;
            Flight x(++seed, p.f, p.stand, b);
            if (button) x.fire_with_button();
            x.aim_by_itself();
            x.pair.look(x.q, "before, aimed by itself");
            x.take_off();
            x.face(50, 25);                        // off them: it finds them
            CHECK(b.middle == 0);
            x.aim_by_itself(false);
            x.face(10, 25);
            const int by_nose = b.middle;
            x.aim_by_itself();
            x.fly_off(15, p.off);
            x.face(20);
            x.back(60, true);                      // overrun, and on again by itself
            x.back(Game::kAgainS + 1);
            x.face(30, -20);
            x.down();
            x.face(20, 25);
            x.land();
            x.done(seed);
            std::printf("  lockdown aimed by itself%s in %s: %d pictures, hits %d (%d in the middle), at nothing %d, downed %d, to wave %d\n", button ? ", with the button," : "", p.name, b.pictures,
                        b.middle + b.edge, b.middle, b.missed, b.down[0] + b.down[1] + b.down[2], b.most_wave);
            CHECK(b.label_off == 0 && b.cue_off == 0 && b.edge > 60 && b.middle == by_nose && b.down[0] > 6);
            CHECK(b.most_steps < 600);
        }
}
