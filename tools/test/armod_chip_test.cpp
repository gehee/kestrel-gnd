// A mod's models drawn by the graphics chip (armod/scene, render/scene3d_gles) and worked out on the processor: the same
// picture, but for the texture and the edges. No display: whatever GLES this machine has.
//
//   armod_chip_test [OUT.png]     the pictures side by side as well
#include <sched.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "armod/package.hpp"
#include "armod/scene.hpp"
#include "armod/script_game.hpp"
#include "tools/test/ar_pilot.hpp"
#include "app/shader_trial.hpp"
#include "render/scene3d_gles.hpp"
#include "tools/test/surfaceless.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb/stb_image_write.h"

using namespace armod;
using namespace ar;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static void quad(ModScene* s, int id, int image, uint32_t flags, const uint8_t c[4]) {   // two metres wide, upright, facing north and back
    wire::Vertex v[4];
    std::memset(v, 0, sizeof(v));
    for (int k = 0; k < 4; k++) {
        const bool r = k == 1 || k == 2, up = k >= 2;
        v[k].p[1] = r ? 1.f : -1.f;
        v[k].p[2] = up ? -1.f : 1.f;
        v[k].n[0] = -127;                         // (its face is towards the south, where the eye is)
        std::memcpy(v[k].c, c, 4);
        v[k].uv[0] = r; v[k].uv[1] = up ? 0.f : 1.f;
    }
    const uint32_t ix[6] = { 0, 1, 2, 0, 2, 3 };
    std::memcpy(s->shared()->window, v, sizeof(v));
    std::memcpy(s->shared()->window + sizeof(v), ix, sizeof(ix));
    char b[80];
    std::string why;
    std::snprintf(b, sizeof(b), "part %d 0 %d %u 4 6", id, image, flags);
    CHECK(s->take_piece(b, &why));
    std::snprintf(b, sizeof(b), "done %d", id);
    CHECK(s->take_piece(b, &why));
    if (!why.empty()) std::printf("%s\n", why.c_str());
}

// A trial is started from the HUD's thread, on its one core and before others: it leaves both. (It waits for its shaders
// here, so it is looked at in peace. The real-time turn itself takes rights a test has not.)
static void trial_steps_back(const char* self) {
    cpu_set_t was, first;
    CHECK(sched_getaffinity(0, sizeof(was), &was) == 0);
    if (CPU_COUNT(&was) < 2) { std::printf("one core here: the trial's place is not tested\n"); return; }
    int c = 0;
    while (!CPU_ISSET(c, &was)) c++;
    CPU_ZERO(&first);
    CPU_SET(c, &first);
    int in[2];
    CHECK(pipe(in) == 0);
    std::fflush(stdout);
    CHECK(sched_setaffinity(0, sizeof(first), &first) == 0);   // (before it is there: it starts with this one's)
    const pid_t pid = fork();
    if (!pid) {
        dup2(in[0], 0);
        close(in[0]);
        close(in[1]);
        execl(self, self, kShaderTrialWord, (char*)nullptr);
        _exit(1);
    }
    sched_setaffinity(0, sizeof(was), &was);
    close(in[0]);
    bool back = false;
    for (int i = 0; i < 5000 && !back; i++) {
        cpu_set_t now;
        back = sched_getaffinity(pid, sizeof(now), &now) == 0 && CPU_COUNT(&now) == CPU_COUNT(&was) && sched_getscheduler(pid) == SCHED_OTHER;
        if (!back) usleep(1000);
    }
    CHECK(back);
    kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);
    close(in[1]);
}

// armod_chip_test MOD_DIR PICTURES_DIR FROM TO [SETTING=N ...]: a mod flown, and each second picture (50 a second) of those seconds as the chip draws it.
static int film(int argc, char** argv) {
    shader_trial_program = argv[0];
    auto pkg = std::make_shared<Package>();
    std::string why;
    if (!load_path(argv[1], PackageLimits(), pkg.get(), &why)) { std::printf("%s\n", why.c_str()); return 1; }
    Surfaceless s(1280, 720);
    if (!s.init()) return 1;
    const Lens lens = Lens::fisheye_hfov(s.w, s.h, 128);
    ProgramRun run;
    run.all_walls = false;
    run.wait_load = true;
    run.box.answer_ms = 2000;
    run.box.late_s = 4;
    VmLimits slow;
    slow.frame_ms = 200;
    ScriptGame g(pkg, slow, run);
    for (int i = 5; i < argc; i++) { const std::string a = argv[i]; const size_t e = a.find('='); if (e != std::string::npos) g.set_setting(a.substr(0, e), std::atoi(a.c_str() + e + 1)); }
    ar_pilot::Pilot q;
    Field f;
    f.known = true;
    f.radius = f.limit = 120;
    SceneState st;
    int n = 0;
    double slowest = 0;
    while (q.t < std::atof(argv[4]) && !g.stopped()) {
        q.to(q.t < 3 ? Vec3{ 3 * std::max(0.0, q.t - 1), 0, -14 } : Vec3{ 6, 0, -14 }, 5, true);
        f.flown.add(q.p);
        static_cast<Game&>(g).step(q.t, q.pose(), f);
        Scene sc;
        sc.stage.on = true;
        Pen pen(lens, q.pose(), 0.5f, &sc.mesh);
        pen.set_stage(&sc.stage);
        static_cast<const Game&>(g).draw(q.t, pen, st);
        s.begin();
        const float back[] = { 0, 0, .34f, .46f, .62f, 1, 1280, 0, .34f, .46f, .62f, 1, 0, 720, .20f, .26f, .16f, 1, 1280, 720, .20f, .26f, .16f, 1 };
        s.canvas.triangles(back, 4, s.mvp, true);
        const double t0 = Process::now_ms();
        s.canvas.models(sc.stage.whole(), s.mvp);
        slowest = std::max(slowest, Process::now_ms() - t0);
        if (q.t < std::atof(argv[3]) || q.k % 2) continue;
        const std::vector<uint8_t> px = s.pixels();
        char name[300];
        std::snprintf(name, sizeof(name), "%s/%04d.png", argv[2], n++);
        stbi_write_png(name, s.w, s.h, 4, px.data(), s.w * 4);
    }
    std::printf("%d pictures, the slowest drawn in %.1f ms%s\n", n, slowest, g.stopped() ? ": the mod was stopped" : "");
    return g.stopped();
}

int main(int argc, char** argv) {
    if (argc == 2 && !std::strcmp(argv[1], kShaderTrialWord)) return render::shader_trial();
    if (argc >= 5) return film(argc, argv);
    trial_steps_back(argv[0]);
    Surfaceless s(1280, 720);
    if (!s.init()) return 1;
    const Lens lens = Lens::fisheye_hfov(s.w, s.h, 128);
    SceneState st;

    // ---- one figure after the other in the middle of the picture: its colour is worked out here
    {
        ModScene m;
        std::string why;
        const uint8_t white[4] = { 255, 255, 255, 255 }, half[4] = { 255, 255, 255, 128 };
        uint8_t* px = m.shared()->window;
        const auto image = [&](int id) {          // green, but for its left half: there it is red with no alpha
            for (int i = 0; i < 16 * 16; i++) { const bool l = i % 16 < 8; px[i * 4] = l ? 255 : 0; px[i * 4 + 1] = l ? 0 : 255; px[i * 4 + 2] = 0; px[i * 4 + 3] = l ? 0 : 255; }
            CHECK(m.take_piece("image " + std::to_string(id) + " 0 16 16", &why));
        };
        quad(&m, 1, -1, wire::kUnlit, white);
        quad(&m, 2, -1, wire::kUnlit | wire::kBlend, half);
        image(3); quad(&m, 3, 0, wire::kUnlit | wire::kMask, white);
        image(4); quad(&m, 4, 0, wire::kUnlit, white);
        quad(&m, 5, -1, 0, white);
        quad(&m, 6, -1, wire::kUnlit | wire::kBothSides, white);
        m.complete();
        ar_pilot::Pilot q;
        q.p = { 0, 0, -10 };
        q.tilt = 0;
        Field f;
        f.known = true;
        uint32_t lists = 0;
        const auto shown = [&](int model, double yaw, float alpha, int x, uint8_t out[4]) {
            wire::Slot& o = m.shared()->slot[lists % wire::kSlots];
            wire::Item& i = o.item[0];
            std::memset(&i, 0, sizeof(i));
            i.id = 1; i.model = (uint32_t)model; i.pos[0] = 8; i.pos[2] = -10;
            i.turn[0] = (float)std::cos(yaw / 2); i.turn[3] = (float)std::sin(yaw / 2);
            i.size = 1; i.alpha = alpha; i.tint[0] = i.tint[1] = i.tint[2] = 1;
            o.n = 1; o.t = 1 + lists;
            m.shared()->newest = ++lists;
            m.take(lists);
            Scene sc;
            sc.stage.on = true;
            for (int k = 0; k < 200 && !sc.stage.list.any; k++) {   // (sent to the chip first)
                sc.clear();
                Pen pen(lens, q.pose(), 0.5f, &sc.mesh);
                pen.set_stage(&sc.stage);
                m.draw(lists, pen, true);
                s.begin();
                s.canvas.models(sc.stage.whole(), s.mvp);
                if (model > 6) break;
            }
            const std::vector<uint8_t> all = s.pixels();
            std::memcpy(out, &all[((size_t)(s.h / 2) * s.w + (size_t)(s.w / 2 + x)) * 4], 4);
        };
        uint8_t c[4];
        const auto is = [&](int r, int g, int b, int a) { const bool ok = std::abs(c[0] - r) < 4 && std::abs(c[1] - g) < 4 && std::abs(c[2] - b) < 4 && std::abs(c[3] - a) < 4;
            if (!ok) std::printf("  %d %d %d %d, not %d %d %d %d\n", c[0], c[1], c[2], c[3], r, g, b, a); return ok; };
        shown(1, 0, 1, 0, c); CHECK(is(255, 255, 255, 255));
        shown(1, 0, 0.5f, 0, c); CHECK(is(128, 128, 128, 128));
        shown(1, M_PI, 1, 0, c); CHECK(is(0, 0, 0, 0));             // its back is not there,
        shown(6, M_PI, 1, 0, c); CHECK(is(255, 255, 255, 255));     // but of one with both sides
        shown(2, 0, 1, 0, c); CHECK(is(128, 128, 128, 128));
        shown(3, 0, 1, 20, c); CHECK(is(0, 255, 0, 255));
        shown(3, 0, 1, -20, c); CHECK(is(0, 0, 0, 0));              // cut out,
        shown(4, 0, 1, -20, c); CHECK(is(255, 0, 0, 255));          // or not looked at
        const int lit = (int)std::lround(255 * ModScene::light({ -1, 0, 0 }));
        shown(5, 0, 1, 0, c); CHECK(is(lit, lit, lit, 255));
        CHECK(glGetError() == GL_NO_ERROR);
    }

    // ---- crowds, what plays, shapes and looks: each colour worked out here
    {
        ModScene m;
        std::string why;
        const uint8_t white[4] = { 255, 255, 255, 255 };
        uint8_t* const w = m.shared()->window;
        for (int i = 0; i < 16 * 16; i++) { const bool l = i % 16 < 8; w[i * 4] = l ? 255 : 0; w[i * 4 + 1] = l ? 0 : 255; w[i * 4 + 2] = 0; w[i * 4 + 3] = 255; }
        CHECK(m.take_piece("image 1 0 16 16", &why));     // its left half red, the other green
        quad(&m, 1, 0, wire::kUnlit, white);
        quad(&m, 2, -1, wire::kUnlit, white);
        // One on two joints: the first stands, the second goes 2 m to its right in a second. All of it on the second.
        {
            wire::Vertex v[4];
            wire::Skin k[4];
            std::memset(v, 0, sizeof(v));
            std::memset(k, 0, sizeof(k));
            for (int i = 0; i < 4; i++) { v[i].p[1] = i == 1 || i == 2 ? 0.5f : -0.5f; v[i].p[2] = i >= 2 ? -0.5f : 0.5f; v[i].n[0] = -127; std::memset(v[i].c, 255, 4); k[i].j[2] = 1; k[i].w[2] = 255; }
            const uint32_t ix[6] = { 0, 1, 2, 0, 2, 3 };
            std::memcpy(w, v, sizeof(v)); std::memcpy(w + sizeof(v), ix, sizeof(ix)); std::memcpy(w + sizeof(v) + sizeof(ix), k, sizeof(k));
            CHECK(m.take_piece("part 3 0 -1 24 4 6", &why));
            float* f = (float*)w;
            for (int i = 0; i < 32 * 2; i++) for (int c = 0; c < 12; c++) f[12 * i + c] = c % 5 == 0 ? 1.f : c == 7 && i % 2 && i > 2 ? 2 * (float)(i / 2 - 1) / 30 : 0.f;
            const wire::Clip c{ 1, 31 };
            std::memcpy(w + 64 * 48, &c, sizeof(c));
            CHECK(m.take_piece("anim 3 2 32 1", &why) && m.take_piece("done 3", &why));
        }
        const auto look = [&](int id, int image, double reach, int clear, const std::string& a, const std::string& b, const char* values) {
            std::memcpy(w, a.data(), a.size());
            std::memcpy(w + a.size(), b.data(), b.size());
            char l[200];
            std::snprintf(l, sizeof(l), "shader %d %d %g %d %zu %zu %s", id, image, reach, clear, a.size(), b.size(), values);
            const bool ok = m.take_piece(l, &why);
            if (!ok) std::printf("%s\n", why.c_str());
            return ok;
        };
        const std::string head = "vec4 color(vec2 uv, vec3 normal, float time) { return ";
        CHECK(look(1, 0, 0, 0, head + "vec4(glow, wind.y, 0.0, 0.1); }", "", "glow:1,wind:3"));         // (how much it covers is not its to say)
        CHECK(look(2, 1, 0, 0, head + "texture2D(image, vec2(1.0 - uv.x, uv.y)); }", "", "-"));          // another's picture, turned round
        CHECK(look(3, 0, 0, 1, head + "vec4(1.0, 1.0, 1.0, 0.25); }", "", "-"));                         // seen through
        CHECK(look(4, 0, 0.5, 0, "", "vec3 shape(vec3 pos, vec3 normal, float time) { return pos + vec3(9.0, 0.0, 0.0); }", "-"));   // half a metre to its right, and no more
        CHECK(look(5, 0, 0, 0, head + "vec4(normal * 0.5 + 0.5, 1.0); }", "", "-"));
        CHECK(look(6, 0, 0, 0, head + "vec4(base.rg, step(0.0, place.x), 1.0); }", "", "-"));
        // They are tried in a process of their own first: this program, as the goggles start theirs.
        shader_trial_program = argv[0];
        m.complete();
        ar_pilot::Pilot q;
        q.p = { 0, 0, -10 };
        q.tilt = 0;
        Field f;
        f.known = true;
        uint32_t lists = 0;
        std::vector<uint8_t> all;
        int draws = 0;
        std::vector<wire::Copy> crowd;
        wire::Front front{};
        double late = 0;
        const auto show = [&](std::vector<wire::Item> it) {
            wire::Slot& o = m.shared()->slot[lists % wire::kSlots];
            for (size_t i = 0; i < it.size(); i++) o.item[i] = it[i];
            for (size_t i = 0; i < crowd.size(); i++) o.copy[i] = crowd[i];
            o.n = (uint32_t)it.size(); o.copies = (uint32_t)crowd.size(); o.t = 1 + lists; o.front = front;
            m.shared()->newest = ++lists;
            m.take(lists);
            Scene sc;
            sc.stage.on = true;
            for (int k = 0; k < 4000 && !sc.stage.list.any && m.failed().empty(); k++) {
                sc.clear();
                Pen pen(lens, q.pose(), 0.5f, &sc.mesh);
                pen.set_stage(&sc.stage);
                m.draw(lists + late, pen, true);
                s.begin();
                s.canvas.models(sc.stage.whole(), s.mvp);
                if (!sc.stage.list.any) usleep(2000);
            }
            draws = (int)sc.stage.list.draw.size();
            all = s.pixels();
        };
        const auto one = [&](int model, int look_, double y = 0) {
            wire::Item i;
            std::memset(&i, 0, sizeof(i));
            i.id = 1; i.model = (uint32_t)model; i.pos[0] = 8; i.pos[1] = (float)y; i.pos[2] = -10;
            i.turn[0] = 1; i.size = 1; i.alpha = i.tint[0] = i.tint[1] = i.tint[2] = 1; i.shader = (uint32_t)look_;
            return i;
        };
        const auto px = [&](double y, double up = 0) {   // where that place is, 8 m ahead
            Mesh2D none;
            const Pen pen(lens, q.pose(), 0.5f, &none);
            double u = 0, v = 0;
            pen.point({ 8, y, -10 - up }, &u, &v);
            return &all[((size_t)std::lround(v) * s.w + (size_t)std::lround(u)) * 4];
        };
        const auto is = [&](const uint8_t* c, int r, int g, int b, int a) { const bool ok = std::abs(c[0] - r) < 5 && std::abs(c[1] - g) < 5 && std::abs(c[2] - b) < 5 && std::abs(c[3] - a) < 5;
            if (!ok) std::printf("  %d %d %d %d, not %d %d %d %d\n", c[0], c[1], c[2], c[3], r, g, b, a); return ok; };
        // Looks.
        wire::Item i = one(2, 1);
        i.value[0] = 0.5f; i.value[2] = 0.25f;
        show({ i });
        if (!m.failed().empty()) std::printf("%s\n", m.failed().c_str());
        CHECK(m.failed().empty());
        CHECK(is(px(0), 128, 64, 0, 255));
        i.alpha = 0.5f; show({ i }); CHECK(is(px(0), 64, 32, 0, 128));
        show({ one(2, 2) }); CHECK(is(px(-0.5), 0, 255, 0, 255) && is(px(0.5), 255, 0, 0, 255));
        show({ one(1, 0) }); CHECK(is(px(-0.5), 255, 0, 0, 255) && is(px(0.5), 0, 255, 0, 255));
        show({ one(2, 3) }); CHECK(is(px(0), 64, 64, 64, 64));
        show({ one(2, 4) }); CHECK(is(px(-0.7), 0, 0, 0, 0) && is(px(1.3), 255, 255, 255, 255) && is(px(1.7), 0, 0, 0, 0));
        show({ one(2, 5) }); CHECK(is(px(0), 128, 0, 128, 255));      // (it faces south: 0, -1, 0)
        i = one(2, 6); i.tint[1] = 0.5f;
        show({ i }); CHECK(is(px(-0.5), 255, 128, 0, 255) && is(px(0.5), 255, 128, 255, 255));
        // What plays: half way, 1 m to its right; it stands where it stands.
        i = one(3, 0); show({ i }); CHECK(is(px(0), 255, 255, 255, 255) && is(px(1), 0, 0, 0, 0));
        i.clip = 1; i.clip_at = 0.5f; show({ i }); CHECK(is(px(0), 0, 0, 0, 0) && is(px(1), 255, 255, 255, 255) && is(px(1.4), 255, 255, 255, 255) && is(px(1.6), 0, 0, 0, 0));
        i.shader = 1; i.value[0] = 1; show({ i }); CHECK(is(px(1), 255, 0, 0, 255));
        // A crowd in one draw, each with its own place, size, colour and time.
        i = one(3, 0);
        i.clip = 1; i.many = 3;
        for (int k = 0; k < 3; k++) {
            wire::Copy c;
            std::memset(&c, 0, sizeof(c));
            c.pos[0] = 8; c.pos[1] = -4.f + 3 * (float)k; c.pos[2] = -10; c.turn[0] = 32767; c.size = 1; c.clip_at = k == 2 ? 1.f : 0;
            for (int z = 0; z < 4; z++) c.tint[z] = z == 3 ? 255 : z == k ? 64 : 0;
            crowd.push_back(c);
        }
        show({ i });
        CHECK(draws == 1 && is(px(-4), 255, 0, 0, 255) && is(px(-1), 0, 255, 0, 255) && is(px(2), 0, 0, 0, 0) && is(px(4), 0, 0, 255, 255));
        // Things of one model are one draw too; a shape comes and changes in flight, with another's picture.
        crowd.clear();
        std::vector<wire::Item> three = { one(2, 0, -3), one(2, 0, 0), one(2, 0, 3) };
        for (wire::Item& k : three) k.size = 0.4f;        // (small: what covers much of the view is seen through)
        show(three);
        show(three);
        CHECK(draws == 1 && is(px(-3), 255, 255, 255, 255) && is(px(3), 255, 255, 255, 255) && is(px(1.5), 0, 0, 0, 0));
        const auto shape = [&](double wide) {
            wire::Vertex v[4];
            std::memset(v, 0, sizeof(v));
            for (int k = 0; k < 4; k++) { const bool r = k == 1 || k == 2; v[k].p[1] = r ? (float)wide : 0; v[k].p[2] = k >= 2 ? -1.f : 1.f; std::memset(v[k].c, 255, 4); v[k].uv[0] = r; }
            const uint32_t ix[6] = { 0, 1, 2, 0, 2, 3 };
            std::memcpy(w, v, sizeof(v));
            std::memcpy(w + sizeof(v), ix, sizeof(ix));
            return m.take_piece("mesh 9 1 12 4 6", &why);
        };
        CHECK(shape(1)); show({ one(1, 0, -3), one(9, 0) }); CHECK(is(px(0.25), 255, 0, 0, 255) && is(px(0.75), 0, 255, 0, 255) && is(px(2), 0, 0, 0, 0) && is(px(-3.5), 255, 0, 0, 255));
        CHECK(shape(3)); show({ one(1, 0, -3), one(9, 0) }); CHECK(is(px(1), 255, 0, 0, 255) && is(px(2), 0, 255, 0, 255) && is(px(-3.5), 255, 0, 0, 255));
        // What comes up behind a front that goes to the right: nothing before it, all of it far behind, and in between more and more.
        front.on = 1;
        front.n[1] = 1; front.o[2] = -10; front.soft = 2; front.by = 8; front.free = 25; front.light[1] = 1;
        i = one(2, 0);
        i.flags = wire::kRises;
        front.at = -1.5f; show({ i, one(2, 0, 4) }); CHECK(is(px(0), 0, 0, 0, 0) && is(px(4), 255, 255, 255, 255));   // (the other is not to rise)
        front.at = 9; show({ i }); CHECK(is(px(-0.5), 255, 255, 255, 255) && is(px(0.5), 255, 255, 255, 255));
        // Its right side is where the front is, its left one 2 m behind it: there it is whole, and 0.75 * 0.443 of the light on it.
        front.at = 1;
        const auto rising = [&](int look_, uint32_t flags) { wire::Item o = one(2, look_); o.flags = flags; return o; };
        show({ rising(0, wire::kRises) }); CHECK(is(px(0), 85, 128, 85, 128) && px(-0.9)[3] > 235 && px(0.9)[3] < 20);
        CHECK(draws == 1);
        show({ rising(0, wire::kRises | wire::kEdges) });
        show({ rising(0, wire::kRises | wire::kEdges) }); CHECK(draws == 2 && is(px(0.1, 0.4), 77, 115, 77, 115));   // (its edges are lines of their own)
        show({ rising(2, wire::kRises) }); CHECK(px(-0.5)[1] > 100 && px(-0.5)[3] > 150 && px(0.9)[3] < 20);         // with a look of a mod's
        front.speed = 100; front.at = -4; late = 0.05;    // (it goes on by itself between two lists)
        show({ rising(0, wire::kRises) }); CHECK(is(px(0), 85, 128, 85, 128));
        late = 0;
        // A front of figures that are none is no front.
        front.soft = NAN; show({ rising(0, wire::kRises) }); CHECK(is(px(0), 255, 255, 255, 255) && !m.rising());
        front = {};
        CHECK(glGetError() == GL_NO_ERROR);

        // One the driver does not take: it is found out in the other process, with the line in the mod's own text.
        ModScene n;
        const auto fails_with = [&](const std::string& text) {
            ModScene x;
            quad(&x, 1, -1, 0, white);
            std::memcpy(x.shared()->window, text.data(), text.size());
            CHECK(x.take_piece("shader 1 0 0 0 " + std::to_string(text.size()) + " 0 -", &why));
            x.complete();
            Scene sc;
            sc.stage.on = true;
            for (int k = 0; k < 4000 && x.failed().empty(); k++) { sc.clear(); Pen pen(lens, q.pose(), 0.5f, &sc.mesh); pen.set_stage(&sc.stage); x.draw(1, pen, true); if (sc.stage.list.mods) break; usleep(2000); }
            std::printf("  the trial says: %s\n", x.failed().c_str());
            return x.failed();
        };
        CHECK(fails_with("vec4 color(vec2 uv, vec3 normal, float time) {\n float a = later(1.0);\n return vec4(a); }").find(":2(") != std::string::npos);
        shader_trial_program = "/no/such/program";
        CHECK(!fails_with(head + "base; }").empty());
        shader_trial_program = "";
    }

    // ---- the kit's example, flown: both ways
    auto pkg = std::make_shared<Package>();
    std::string why;
    CHECK(load_path(std::string(ARMOD_KIT_DIR) + "/examples/balloons", PackageLimits(), pkg.get(), &why));
    ProgramRun run;
    run.all_walls = false;
    run.wait_load = true;
    run.box.answer_ms = 2000;
    run.box.late_s = 4;
    ScriptGame g(pkg, VmLimits(), run);
    ar_pilot::Pilot q;
    Field f;
    f.known = true;
    f.radius = f.limit = 120;
    Scene sc;
    sc.stage.on = true;
    std::vector<uint8_t> both, one;
    int shots = 0, chip = 0;
    double worst = 0;
    while (q.t < 24 && !g.stopped()) {
        Vec3 to;
        const bool has = g.targets(&to, 1) > 0;
        q.to(q.t < 2 || !has ? Vec3{ 0, 0, -10 } : to, 12);
        f.flown.add(q.p);
        static_cast<Game&>(g).step(q.t, q.pose(), f);
        sc.clear();
        Pen pen(lens, q.pose(), 0.5f, &sc.mesh);
        pen.set_stage(&sc.stage);
        static_cast<const Game&>(g).draw(q.t, pen, st);
        chip += !sc.stage.list.draw.empty();
        const bool shot = q.k % 200 == 0 && q.t > 3;
        if (!shot && sc.stage.list.soon.empty()) continue;
        std::vector<uint8_t> px[2];
        for (int way = 0; way < 2; way++) {
            Mesh2D flat;
            s.begin();
            const float back[] = { 0, 0, .30f, .40f, .52f, 1, 1280, 0, .30f, .40f, .52f, 1, 0, 720, .20f, .24f, .16f, 1, 1280, 720, .20f, .24f, .16f, 1 };
            s.canvas.triangles(back, 4, s.mvp, true);
            if (way) s.canvas.models(sc.stage.whole(), s.mvp);
            else {
                const Pen p(lens, q.pose(), 0.5f, &flat);
                g.scene()->draw_flat(g.scene()->place(q.t, p), p);
                if (flat.vertices()) s.canvas.triangles(flat.v.data(), flat.vertices(), s.mvp, false);
            }
            px[way] = s.pixels();
        }
        if (!shot) continue;
        long off = 0, there = 0;
        for (size_t i = 0; i < px[0].size(); i += 4) {
            int d = 0;
            for (int c = 0; c < 3; c++) d = std::max(d, std::abs(px[0][i + c] - px[1][i + c]));
            off += d > 60;
        }
        for (const auto& p : g.scene()->place(q.t, pen)) there += (long)(3.0 * std::pow(p.model->radius * p.size * lens.f / std::max(1.0, p.dist), 2));
        const double part = (double)off / std::max(1L, std::min(there, (long)s.w * s.h));
        worst = std::max(worst, part);
        shots++;
        if (argc > 1) {
            one.assign((size_t)s.w * s.h * 6, 0);
            for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) for (int w = 0; w < 2; w++) std::memcpy(&one[((size_t)y * s.w * 2 + (size_t)(w * s.w + x)) * 3], &px[w][((size_t)y * s.w + x) * 4], 3);
            both.insert(both.end(), one.begin(), one.end());
        }
    }
    CHECK(!g.stopped() && shots >= 8 && chip > 1000);
    std::printf("%d pictures compared: at the most %.0f%% of what the models cover is of another colour\n", shots, 100 * worst);
    CHECK(worst < 0.25);                          // (stripes have soft edges in one, and whole triangles in the other)
    CHECK(glGetError() == GL_NO_ERROR);
    if (argc > 1) stbi_write_png(argv[1], s.w * 2, s.h * shots, 3, both.data(), s.w * 6);
    // ---- the other one, with a look of its own: a picture of it from the chip
    {
        auto d = std::make_shared<Package>();
        CHECK(load_path(std::string(ARMOD_KIT_DIR) + "/examples/dragon", PackageLimits(), d.get(), &why));
        shader_trial_program = argv[0];
        VmLimits slow;                                     // (what is looked at here is colours: a computer that is busy drawing them is not the mod's doing)
        slow.frame_ms = 200;
        ScriptGame h(d, slow, run);
        ar_pilot::Pilot o;
        Field l = f;
        int seen = 0, hot = 0;
        std::vector<uint8_t> best;
        while (o.t < 16 && !h.stopped()) {
            Vec3 to;
            const bool has = h.targets(&to, 1) > 0;
            o.to(o.t < 2 || !has ? Vec3{ 0, 0, -10 } : to, 6);
            l.flown.add(o.p);
            static_cast<Game&>(h).step(o.t, o.pose(), l);
            sc.clear();
            Pen pen(lens, o.pose(), 0.5f, &sc.mesh);
            pen.set_stage(&sc.stage);
            static_cast<const Game&>(h).draw(o.t, pen, st);
            if (!sc.stage.list.any) usleep(5000);          // (its trial takes its own time)
            if (sc.stage.list.soon.empty() && sc.stage.list.soon_as.empty() && o.k % 40) continue;
            s.begin();
            s.canvas.models(sc.stage.whole(), s.mvp);
            if (o.k % 40) { if (!sc.stage.list.any) usleep(1000); continue; }
            const std::vector<uint8_t> px = s.pixels();
            int n = 0;
            for (size_t i = 0; i < px.size(); i += 4) n += px[i] > 150 && px[i + 2] < 90;
            seen += n > 200;
            if (n > hot) { hot = n; best = px; }
        }
        CHECK(!h.stopped() && seen > 5);
        if (h.stopped()) std::printf("%s\n", h.vm().why_text().c_str());
        std::printf("the dragon: seen glowing in %d pictures, at the most %d places of one\n", seen, hot);
        CHECK(glGetError() == GL_NO_ERROR);
        if (argc > 1 && !best.empty()) {
            for (size_t i = 0; i < best.size(); i += 4) { for (size_t k = 0; k < 3; k++) best[i + k] = (uint8_t)std::min(255, best[i + k] + (k == 2 ? 140 : 110) * (255 - best[i + 3]) / 255); best[i + 3] = 255; }
            stbi_write_png((std::string(argv[1]) + ".dragon.png").c_str(), s.w, s.h, 4, best.data(), s.w * 4);
        }
    }
    std::printf(fails ? "%d FAILED\n" : "ok\n", fails);
    return fails ? 1 : 0;
}
