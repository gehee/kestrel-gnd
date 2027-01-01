#include "ar/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ar/lowpoly.hpp"

namespace ar {

namespace {
constexpr double kGhostNearM = 3.0;   // the ghost, nearer than this: with you, not drawn
constexpr int kHoopSteps = 48;        // pieces round a gate's hoop
constexpr double kStreakS = 0.4;      // a pass's streaks, how long
constexpr int kStreaks = 48;          // and how many
constexpr int kPaneRings = 6, kPaneSpokes = 32;   // the pane's grid, centre to hoop
constexpr double kHomeRingM = 1.5;    // the home point's ring on the ground, its radius
constexpr double kHomePostM = 12.0;   // the post of light over it
constexpr double kHomeNearM = 4.0, kHomeFullM = 10.0;   // nearer than the first not drawn, all there from the second
constexpr double kLineBelowM = 1.25;  // the racing line, under the gates' centres
constexpr double kLineMaxM = 240.0;   // and no farther along than this: a course selected from another
                                      // field is kilometres away, a point every 0.6 m of them

// The pane: a disc over the hoop's inside, faint in the middle, brighter towards the hoop.
void pane(const Pen& pen, const Hoop& g, const Rgb& c, float a) {
    if (a <= 0.002f) return;
    const int spokes = pen.pieces(g, 1, kPaneSpokes);
    Pen::Loop ring[kPaneRings + 1];
    float lit[kPaneRings + 1];
    bool all = true;
    for (int i = 0; i <= kPaneRings; i++) {
        const double rho = 0.97 * i / kPaneRings, edge = rho < 0.7 ? 0 : (rho - 0.7) / 0.3;
        lit[i] = (float)(0.12 + 0.88 * edge * edge);
        pen.loop(g, rho, spokes, &ring[i]);
        for (int j = 0; j < spokes; j++) all = all && ring[i].ok[j];
    }
    // (as faint as the middle as far out as there: no rings in between, when all of it can be drawn)
    int even = 0;
    while (all && even < kPaneRings && lit[even + 1] == lit[0]) even++;
    for (int i = 0; i < kPaneRings; i = i == 0 && even > 1 ? even : i + 1) {
        const int o = i == 0 && even > 1 ? even : i + 1;
        const Pen::Loop &in = ring[i], &out = ring[o];
        for (int j = 0; j < spokes; j++) {
            const int j1 = j + 1 < spokes ? j + 1 : 0;
            if (!in.ok[j] || !out.ok[j] || !out.ok[j1] || !in.ok[j1]) continue;
            pen.vtx(in.u[j], in.v[j], c, a * lit[i], Pen::kAdd); pen.vtx(out.u[j], out.v[j], c, a * lit[o], Pen::kAdd); pen.vtx(out.u[j1], out.v[j1], c, a * lit[o], Pen::kAdd);
            if (i == 0) continue;   // (the middle is one point)
            pen.vtx(in.u[j], in.v[j], c, a * lit[i], Pen::kAdd); pen.vtx(out.u[j1], out.v[j1], c, a * lit[o], Pen::kAdd); pen.vtx(in.u[j1], in.v[j1], c, a * lit[i], Pen::kAdd);
        }
    }
}

// Through p0..p3 (Catmull-Rom), from p1 to p2.
Vec3 spline(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, double t) {
    const double t2 = t * t, t3 = t2 * t;
    return (p1 * 2 + (p2 - p0) * t + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * t2 + (p1 * 3 - p0 - p2 * 3 + p3) * t3) * 0.5;
}
}  // namespace

std::string format_time(double s) {
    char b[32];
    if (s < 0) s = 0;
    const int m = (int)(s / 60);
    if (m) std::snprintf(b, sizeof(b), "%d:%05.2f", m, s - m * 60);
    else std::snprintf(b, sizeof(b), "%.2f", s);
    return b;
}

Hoop hoop_of(const GateNed& g) { return { g.c, g.right(), { 0, 0, -1 }, g.size / 2 }; }

void draw_hoop(const Pen& pen, const Hoop& g, const Rgb& c, float light, float pane_i, float flash, bool rim, double t,
               const SceneState& st, double thin) {
    if (st.low_poly()) {   // solid, the opening clear; the one to fly shines, the ones after it less, the rest are stone
        if (light > 0.9f) pen.ring(g, 1.12, 32, 0.9 * thin, 5.0f, 44, c, 0.30f * (1 + flash), Pen::kAdd);
        lowpoly::hoop(pen, g, light > 0.5f ? c : mix(c, lowpoly::kCut, 0.55f), light > 0.9f ? 0.75f : light > 0.5f ? 0.45f : 0.0f, flash, thin);
        if (flash > 0) pane(pen, g, c, 0.8f * flash);
        return;
    }
    if (!pen.front() && pen.misses_hoop(g, 40)) return;
    // the pane, its rings sliding inwards, a small ring at its centre (no posts: the
    // gates are where they are in the air, nothing holds them up)
    if (pane_i > 0) {
        // (where the processor draws, it goes before it fills the picture: that alone takes as long as all the rest)
        const double near = st.lean ? std::clamp(norm(g.c - pen.eye()) / (2 * g.r) - 1, 0.0, 1.0) : 1;
        pane(pen, g, c, (float)near * pane_i * (0.35f + flash * 1.6f));
        for (int r = 0; r < 3; r++) {
            double ph = std::fmod(r / 3.0 - t * 0.25 * (1 + flash * 3), 1.0);
            if (ph < 0) ph += 1;
            if (ph < 0.12) continue;
            pen.ring(g, ph * 0.95, 40, 0.05 * thin, 1.0f, 5, c, (float)(std::sin(ph * kPi) * 0.7) * pane_i * (1 + flash), Pen::kAdd);
        }
        pen.ring(g, 0.12, 16, 0.04 * thin, 1.0f, 4, c, 0.9f * pane_i, Pen::kAdd);
    }
    // the hoop of light: by day a dark rim under it, then the glow and the core
    Pen::Loop once;
    if (!pen.front()) pen.loop(g, 1.0, pen.pieces(g, 1.0, kHoopSteps), &once);
    auto hoop = [&](double width_m, float min_px, float max_px, const Rgb& col, float a, Pen::Mode mode) {
        if (pen.front()) pen.ring(g, 1.0, kHoopSteps, width_m, min_px, max_px, col, a, mode);
        else pen.ring(once, width_m, min_px, max_px, col, a, mode);
    };
    const float px = st.lean ? pen.scale() : 1;   // (no wider, near to it, than on a screen that is drawn whole)
    if (st.day) hoop(0.22 * thin, 3.0f, 22 * px, st.pal.ground, rim ? 0.6f : 0.3f, Pen::kOver);
    hoop(0.38 * thin, 3.0f, 36 * px, c, 0.5f * light * (1 + flash * 1.5f), Pen::kAdd);
    hoop(0.09 * thin, 1.2f, 8 * px, mix(c, st.pal.text, 0.35f + 0.5f * flash), 1.0f * light, Pen::kAdd);
}

void draw_streaks(const Pen& pen, double since, const SceneState& st) {
    if (!(since >= 0 && since < kStreakS)) return;
    const double q = since / kStreakS;
    const double e = 1 - (1 - q) * (1 - q) * (1 - q);   // fast out, easing
    const float W = (float)pen.lens().w, H = (float)pen.lens().h, cx0 = W / 2, cy0 = H / 2;
    const float half = std::sqrt(W * W + H * H) / 2;
    const int many = st.lean ? kStreaks / 3 : kStreaks;
    const float thick = st.lean ? pen.scale() : 1;      // (as wide as they are on a screen that is drawn whole)
    for (int k = 0; k < many; k++) {
        // spread round evenly with a little jitter, each at its own speed (fixed per streak)
        const double an = 2 * kPi * (k + 0.37 * std::sin(k * 12.9898)) / many;
        const double sp = 0.7 + 0.6 * (0.5 + 0.5 * std::sin(k * 78.233));
        const float r0 = (float)((0.15 + 0.9 * e * sp) * half);
        const float r1 = r0 + (float)((0.12 + 0.35 * (1 - q)) * half);
        const float ca = (float)std::cos(an), sa = (float)std::sin(an);
        const P2 ln[2] = { { cx0 + r0 * ca, cy0 + r0 * sa, std::max(1.0f, 2.0f * thick), 0.0f }, { cx0 + r1 * ca, cy0 + r1 * sa, 5.0f * thick, 1.0f } };
        pen.strip(ln, 2, false, k % 3 ? st.pal.next : st.pal.text, (float)(1 - q) * 0.9f, Pen::kAdd);
    }
}

void build_scene(const Lens& lens, const Pose& pose, const std::vector<GateNed>& gates,
                 const Race& race, double t, const SceneState& st, Scene* out) {
    const int n = (int)gates.size();
    const int next = n ? race.next_gate() % n : 0;
    const Palette& pal = st.pal;
    if (n) {
        out->race.show = true;
        out->race.in_lap = race.in_lap();
        out->race.lap_s = race.lap_time(t);
        out->race.best_s = race.has_best() ? race.best() : 0;
        out->race.gate = next + 1;
        out->race.gates = n;
        out->race.dist_m = pose.pos ? norm(gates[next].c - pose.p) : -1;
        out->race.lap = race.lap_number();
        out->race.has_delta = race.delta(&out->race.delta_s);
    }
    // No position, or no north yet (no compass, not flown forward yet): gates pointing the
    // wrong way are worse than none.
    if (!pose.att || !pose.pos || !pose.north || !st.course) return;
    const Pen pen(lens, pose, st.add_alpha, &out->mesh);

    // The racing line, under everything: from here to the next gate, then on along the
    // course's own line - the smooth line through the gates in order, round the loop, that
    // their headings follow (smooth_headings) - through the two after it.
    if (st.line && n) {
        const Vec3 below{ 0, 0, kLineBelowM };
        auto gate = [&](int k) { return gates[((next + k) % n + n) % n].c + below; };
        struct Seg { Vec3 p0, p1, p2, p3; };
        std::vector<Seg> segs;
        segs.push_back({ pose.p + below, pose.p + below, gate(0), n > 1 ? gate(1) : gate(0) });
        for (int k = 1; k <= std::min(n - 1, 2); k++)
            segs.push_back({ gate(k - 2), gate(k - 1), gate(k), gate(k + 1) });
        std::vector<Vec3> pts;
        std::vector<double> along;
        double s = 0;
        for (const Seg& g : segs) {
            if (s >= kLineMaxM) break;
            const int steps = (int)std::min(1e8, std::max(2.0, norm(g.p2 - g.p1) / 0.6));
            for (int k = 0; k < steps && s < kLineMaxM; k++) {
                const Vec3 q = spline(g.p0, g.p1, g.p2, g.p3, (double)k / steps);
                if (!pts.empty()) s += norm(q - pts.back());
                pts.push_back(q);
                along.push_back(s);
            }
        }
        std::vector<Vec3> keep;
        std::vector<float> k;
        for (size_t i = 0; i < pts.size(); i++) {
            const double d = along[i];
            if (d < 6) continue;
            const double in = std::min(1.0, (d - 6) / 4), fade = std::min(1.0, (s - d) / (0.3 * s + 1e-9));
            double dash = std::fmod(d / 2.4 - t * 1.6, 1.0);
            if (dash < 0) dash += 1;
            keep.push_back(pts[i]);
            k.push_back((float)(in * fade * (dash > 0.45 ? 1.0 : 0.4)));
        }
        pen.line(keep, false, 0.32, 1.5f, 14, pal.after, 0.85f, Pen::kAdd, &k);
    }

    // Far gates first, so near ones are drawn over them.
    std::vector<int> order(n);
    for (int i = 0; i < n; i++) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return norm(gates[a].c - pose.p) > norm(gates[b].c - pose.p); });
    for (int i : order) {
        const GateNed& g = gates[i];
        const int rank = (i - next + n) % n;
        const Rgb c = rank == 0 ? pal.next : rank == 1 && n > 2 ? pal.after : pal.other;
        const float it = rank == 0 ? 1.0f : rank == 1 ? 0.62f : 0.3f;
        const float pane_i = rank == 0 ? 0.55f : rank == 1 ? 0.28f : 0.1f;
        const double since = i < (int)st.pass_t.size() ? t - st.pass_t[i] : 1e9;
        const float flash = since >= 0 && since < 0.6 ? (float)(1 - since / 0.6) : 0.0f;
        const double h = g.size / 2;

        draw_hoop(pen, hoop_of(g), c, it, pane_i, flash, rank < 2, t, st);

        // its number, over the next two
        if (rank <= 1) {
            const double d = norm(g.c - pose.p);
            double u, v;
            if (d > 5 && pen.point(g.c + Vec3{ 0, 0, -h - 1.25 }, &u, &v) && lens.inside(u, v)) {
                Plate p;
                p.x = (float)u;
                p.y = (float)v;
                p.size = (float)std::min(64.0, std::max(22.0, lens.f * 0.9 / d));
                p.colour = c;
                p.alpha = rank == 0 ? 1.0f : 0.65f;
                p.number = i + 1;
                out->plates.push_back(p);
            }
        }
    }

    // A gate passed: streaks rush out from the middle of the picture for a moment - the gate
    // itself is beside or behind the camera by then, so its own flare is not seen.
    {
        double last = -1e9;
        for (double pt : st.pass_t) last = std::max(last, pt);
        draw_streaks(pen, t - last, st);
    }

    // The next gate, when it is not in the picture.
    if (n) {
        const Vec3 c = pen.to_camera(gates[next].c);
        double u, v;
        if (!lens.project(c, &u, &v) || !lens.inside(u, v, 40)) pen.arrow(c, pal.next, pal.ground, 70, 40);
    }

    // The ghost: a ring the size of a quad, not when it is on top of the camera.
    Vec3 gp;
    if (st.ghost && race.ghost_at(t, &gp) && norm(gp - pose.p) > kGhostNearM) {
        const Vec3 fw = pose.forward();
        Vec3 r{ -fw.y, fw.x, 0 };
        const double rl = norm(r);
        r = rl > 1e-6 ? r * (1 / rl) : Vec3{ 1, 0, 0 };
        std::vector<Vec3> ring;
        for (int i = 0; i < 20; i++) {
            const double a = 2 * kPi * i / 20;
            ring.push_back(gp + r * (0.4 * std::cos(a)) + Vec3{ 0, 0, 0.4 * std::sin(a) });
        }
        pen.line(ring, true, 0.45, 3.0f, 30, pal.text, 0.3f, Pen::kAdd);
        pen.line(ring, true, 0.08, 1.2f, 6, pal.text, 0.9f, Pen::kAdd);
    }
}

void build_mate(const Pen& pen, const Race& race, double t, double faster, const Rgb& c, const SceneState& st, Scene* out) {
    Race::Mate m;
    if (!race.mate_at(t, faster, &m)) return;
    const double d = norm(m.p - pen.eye());
    const float a = (float)std::min(1.0, (d - kMateGoneM) / (kMateFadeM - kMateGoneM));
    if (a <= 0) return;

    // Its trail: the second behind it.
    constexpr int kTrail = 12;
    Vec3 trail[kTrail];
    float k[kTrail];
    int n = 0;
    for (; n < kTrail; n++) {
        Race::Mate was;
        if (n && !race.mate_at(t - n * 0.09, faster, &was)) break;
        trail[n] = n ? was.p : m.p;
        k[n] = 0.7f * (1 - (float)n / kTrail);
    }
    pen.line(trail, n, false, 0.12, 1.5f, 9, c, a, Pen::kAdd, k);

    // A quad in X, as it leaned: its thrust along what moved it, held it up and pushed it through
    // the air (the drag PoseConfig::thrust_drag has). Larger than life, and far off never smaller
    // than can be seen.
    Vec3 up = m.a + m.v * 0.43 - Vec3{ 0, 0, 9.81 };
    const double tilt = std::hypot(up.x, up.y), most = 2.5 * std::max(4.0, -up.z);   // (68 degrees at most)
    up.z = std::min(up.z, -4.0);
    if (tilt > most) { up.x *= most / tilt; up.y *= most / tilt; }
    up = up * (1 / norm(up));
    Vec3 fw{ m.v.x, m.v.y, 0 };
    if (norm(fw) < 0.5) fw = { 1, 0, 0 };
    fw = fw - up * dot(fw, up);
    fw = fw * (1 / norm(fw));
    const Vec3 rt{ fw.y * up.z - fw.z * up.y, fw.z * up.x - fw.x * up.z, fw.x * up.y - fw.y * up.x };
    const double r = std::max(0.35, 15.0 * pen.scale() * d / pen.lens().f);
    const Rgb core = mix(c, st.pal.text, 0.25f);
    for (int pass = st.day ? 0 : 1; pass < 2; pass++) {
        auto line = [&](const Vec3* p, int np, bool closed, double w) {
            if (pass == 0) pen.line(p, np, closed, w * 2.0 * r, 2.6f, 12, st.pal.ground, 0.6f * a, Pen::kOver);
            else pen.line(p, np, closed, w * r, 1.6f, 8, core, a, Pen::kOver);
        };
        const Vec3 body[2] = { m.p + fw * (0.3 * r), m.p - fw * (0.3 * r) };
        line(body, 2, false, 0.2);
        for (int s = -1; s <= 1; s += 2) {
            const Vec3 arm[2] = { m.p + (fw + rt * s) * (r * 0.7), m.p - (fw + rt * s) * (r * 0.7) };
            line(arm, 2, false, 0.1);
            for (const Vec3& hub : arm) {
                Vec3 rotor[10];
                for (int i = 0; i < 10; i++) {
                    const double an = 2 * kPi * i / 10;
                    rotor[i] = hub + up * (0.12 * r) + fw * (0.42 * r * std::cos(an)) + rt * (0.42 * r * std::sin(an));
                }
                line(rotor, 10, true, 0.07);
            }
        }
    }
    double u, v;
    if (!pen.point(m.p, &u, &v) || !pen.lens().inside(u, v)) return;
    pen.glow((float)u, (float)v, (float)(2.2 * r / d * pen.lens().f), c, 0.3f * a);
    if (out->labels >= Scene::kLabels) return;
    Label& l = out->label[out->labels++];
    l.x = (float)u;
    l.y = (float)(v - 1.3 * r / d * pen.lens().f - 24 * pen.scale());
    l.alpha = a;
    l.colour = c;
    double gap = 0;
    const char* name = faster > 0 ? "RABBIT" : "BEST";
    if (race.gap(t, faster, &gap)) {
        std::snprintf(l.text, sizeof(l.text), "%s %+.1f", name, gap);
        l.colour = gap <= 0 ? st.pal.next : kWarn;
    } else {
        std::snprintf(l.text, sizeof(l.text), "%s", name);
    }
}

void build_home(const Lens& lens, const Pose& pose, const Vec3& home, const SceneState& st, Scene* out, bool none_in_fc) {
    if (!pose.att || !pose.pos || !pose.north || !finite(pose.p) || !finite(home)) return;
    const double d = norm(home - pose.p);
    if (d < kHomeNearM || d > 50000) return;
    const float in = (float)std::min(1.0, (d - kHomeNearM) / (kHomeFullM - kHomeNearM));
    const Rgb c = none_in_fc ? kWarn : st.pal.text;   // the text's: the gates' colours and the signal's say other things
    const Pen pen(lens, pose, st.add_alpha, &out->mesh);

    Vec3 ring[32], post[13];
    float up[13];
    for (int i = 0; i < 32; i++) {
        const double a = 2 * kPi * i / 32;
        ring[i] = home + Vec3{ kHomeRingM * std::cos(a), kHomeRingM * std::sin(a), 0 };
    }
    for (int i = 0; i <= 12; i++) {
        post[i] = home + Vec3{ 0, 0, -kHomePostM * i / 12 };
        up[i] = 1.0f - 0.3f * (float)i / 12;
    }
    if (st.day) {
        pen.line(ring, 32, true, 0.25, 3.0f, 18, st.pal.ground, 0.6f * in, Pen::kOver);
        pen.line(post, 13, false, 0.3, 4.5f, 16, st.pal.ground, 0.45f * in, Pen::kOver, up);
    }
    pen.line(ring, 32, true, 0.16, 2.2f, 10, c, 0.95f * in, Pen::kOver);
    pen.line(post, 13, false, 0.18, 3.0f, 10, c, 1.0f * in, Pen::kOver, up);

    out->home.show = true;
    out->home.none_in_fc = none_in_fc;
    out->home.dist_m = std::hypot(home.x - pose.p.x, home.y - pose.p.y);
    // The text over the post; its top out of the picture, over the ring; both out, the arrow.
    const float k = (float)lens.h / 1080.0f;
    for (const Vec3& w : { post[12], home }) {
        double u, v;
        if (!lens.project(pen.to_camera(w), &u, &v) || !lens.inside(u, v, 60 * k)) continue;
        out->home.x = (float)u;
        out->home.y = (float)v - 34 * k;
        return;
    }
    float tip[2], way[2];
    pen.arrow(pen.to_camera(home), c, st.pal.ground, 150 * k, 30 * k, tip, way);
    out->home.x = tip[0] - way[0] * 95 * k;
    out->home.y = tip[1] - way[1] * 65 * k;
}

}  // namespace ar
