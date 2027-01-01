// What may be in a mod's shader (armod/shader), before any graphics chip sees it.
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>

#include <sched.h>
#include <sys/stat.h>
#include <unistd.h>

#include "armod/shader.hpp"

using namespace armod;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

int main() {
    const std::string head = "vec4 color(vec2 uv, vec3 normal, float time) { ", ok_tail = " return vec4(1.0); }";
    int cost = 0;
    std::string why;
    const auto takes = [&](const std::string& s, bool pixel = true) { const bool ok = check_shader(s, pixel, &cost, &why); if (!ok) std::printf("refused: %s\n  %s\n", s.c_str(), why.c_str()); return ok; };
    CHECK(takes(head + ok_tail));
    CHECK(takes("// lava\nconst float HOT = 0.8;\nfloat glow_at(vec2 p) { return texture2D(image, p).r * HOT; }\nvec4 color(vec2 uv, vec3 normal, float time) {\n"
                "    float heat = 0.0;\n    for (int i = 0; i < 4; i++) { heat += glow_at(uv * float(i + 1) + time * 0.05) / 4.0; }\n    return vec4(heat, heat * 0.3, 0.05, 1.0) * sunlight(normal);\n}\n"));
    CHECK(cost > 4 * 9 && cost < 100);
    CHECK(takes("vec3 shape(vec3 pos, vec3 normal, float time) { return pos + normal * 0.2 * sin(pos.x * 3.0 + time); }", false));
    CHECK(takes(head + "vec3 a = base.rgb; if (a[0] > 0.5) { a.x *= 0.5; } else { discard; }" + ok_tail));
    CHECK(takes(head + "float s = 0.0; for (float x = 1.0; x > 0.0; x -= 0.25) { s += x; if (s > 2.0) break; }" + ok_tail));

    struct { const char* body; const char* says; } const bad[] = {
        { "while (true) { }", "for" }, { "do { } while (true);", "for" }, { "for (;;) { }", "number of turns" }, { "for (int i = 0; i < 8; ) { i++; }", "number of turns" },
        { "for (int i = 0; i < n; i++) { }", "number of turns" }, { "for (int i = 0; i < 9999; i++) { }", "64" }, { "for (int i = 0; i > -1; i++) { }", "number of turns" },
        { "for (int i = 0; i < 8; i++) { i = 0; }", "counts" }, { "for (int i = 0; i < 8; i++) { --i; }", "counts" }, { "for (int i = 0; i < 8; i++) { int i = 0; }", "counts" }, { "for (int i = 0; i < 8; i++) color(uv, normal, time);", "{ }" },
        { "for (int i = 0; i < 60; i++) { for (int k = 0; k < 60; k++) { float x = 1.0 + 2.0; } }", "steps" },
        { "vec4 c = color(uv, normal, time);", "calls itself" }, { "float a = later(1.0);", "" }, { "float a[4]; int k = 9; a[k] = 1.0;", "[ ]" }, { "gl_FragColor = vec4(1.0);", "gl_" },
        { "\n#define X while\n", "\"#\"" }, { "uniform float x;", "values" }, { "int a__b = 1;", "__" }, { "float \xc3\xa9 = 1.0;", "character" }, { "/* no end", "end" }, { "highp sampler2D s;", "image" },
        { "float x = CLEAR;", "goggles'" }, { "// a \\\n while(true){}\n", "remark" }, { "{", "{ }" },
    };
    for (const auto& b : bad) {
        const std::string s = head + b.body + ok_tail;
        const bool ok = check_shader(s, true, &cost, &why);
        if (!b.says[0]) { CHECK(ok); continue; }       // (the driver's to say: there is no such function)
        if (ok || why.find(b.says) == std::string::npos) { std::printf("\"%s\" should say \"%s\", says \"%s\"\n", b.body, b.says, ok ? "taken" : why.c_str()); fails++; }
    }
    CHECK(!check_shader("float color(vec2 uv, vec3 normal, float time) { return 1.0; }", true, &cost, &why) && why.find("vec4") != std::string::npos);
    CHECK(!check_shader("float a(float x) { return b(x); } float b(float x) { return a(x); } " + head + ok_tail, true, &cost, &why) && why.find("before it is there") != std::string::npos);
    CHECK(!check_shader("float b(float x); " + head + ok_tail, true, &cost, &why));
    CHECK(!check_shader("float glow = 1.0; " + head + ok_tail, true, &cost, &why) && why.find("const") != std::string::npos);
    CHECK(!check_shader("float turned(float x) { return x; } " + head + ok_tail, true, &cost, &why) && why.find("goggles'") != std::string::npos);
    CHECK(!check_shader("float a() { return 1.0; }", true, &cost, &why) && why.find("vec4 color") != std::string::npos);
    CHECK(!check_shader("", true, &cost, &why) && !check_shader(std::string(20000, ' ') + head + ok_tail, true, &cost, &why));
    CHECK(!check_shader("float a() { return 1.0; }\n\nfloat c() {\n while }" + head + ok_tail, true, &cost, &why) && why.find("line 4") == 0);

    std::vector<scene3d::Shader::Value> v;
    CHECK(read_shader_values("glow:1,wind:3", &v, &why) && v.size() == 2 && v[1].name == "wind" && v[1].n == 3);
    CHECK(read_shader_values("-", &v, &why) && v.empty());
    for (const char* s : { "", "a", "a:4", "a:1,a:1", "time:1", "float:1", "gl_x:1", "a b:1", "a;:1", "1a:1", "a:3,b:3,c:3", "a:1,", "while:1", "e0:1", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa:1", "return:1" }) CHECK(!read_shader_values(s, &v, &why));

    // There and back, as the trial has them.
    auto s = std::make_shared<scene3d::Shader>();
    s->pixel = "a\nb";
    s->shape = "c";
    s->reach = 2;
    s->clear = true;
    s->value = { { "glow", 1 }, { "wind", 3 } };
    std::vector<std::shared_ptr<scene3d::Shader>> all;
    CHECK(unpack_shaders(pack_shaders({ s, s }), &all) && all.size() == 2 && all[1]->pixel == "a\nb" && all[1]->shape == "c" && all[1]->reach == 2 && all[1]->clear && all[1]->value.size() == 2);
    all.clear();
    CHECK(!unpack_shaders("99 1 0 0 -\nabc", &all));

#ifdef __linux__
    // The trial has no turn at the processor of the thread that starts it (the HUD's is a real-time one; here one that
    // needs no rights stands for it).
    {
        const std::string says = "/tmp/fpvos-shader-trial-" + std::to_string(getpid());
        { std::ofstream(says) << "#!/bin/sh\nset -- $(cat /proc/$$/stat)\nshift 40\necho \"1 bad turn $1\"\n"; }
        chmod(says.c_str(), 0700);
        shader_trial_program = says;
        ShaderTrial trial;
        std::thread([&] {
            const sched_param none = {};
            CHECK(sched_setscheduler(0, SCHED_BATCH, &none) == 0);
            trial.start({ s });
        }).join();
        for (int i = 0; i < 500 && trial.poll() == ShaderTrial::kRunning; i++) usleep(10000);
        if (trial.why() != "turn 0") std::printf("  \"%s\"\n", trial.why().c_str());
        CHECK(trial.poll() == ShaderTrial::kFailed && trial.why() == "turn 0");
        shader_trial_program.clear();
        unlink(says.c_str());
    }
#endif

    // Anything at all: refused or taken, and always at once.
    const char* const bits[] = { "for", "(", ")", "{", "}", "int", "i", "=", "0", ";", "<", "8", "++", "float", "vec4", "color", "return", "texture2D", "image", ",", "[", "]", "const", "1.0", "*", "\n", "if", "uv", "vec2", "normal", "time", "shape", "x", "-", "." };
    uint32_t r = 77;
    const auto dice = [&](uint32_t n) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r % n; };
    int taken = 0;
    for (int i = 0; i < 40000; i++) {
        std::string t = i % 2 ? head : "";
        for (uint32_t k = dice(60); k; k--) t += std::string(bits[dice(sizeof(bits) / sizeof(bits[0]))]) + " ";
        if (i % 2) t += ok_tail;
        why.clear();
        const bool ok = check_shader(t, true, &cost, &why);
        taken += ok;
        if (!ok && why.empty()) { CHECK(!"refused without a word"); break; }
    }
    std::string deep = head;
    for (int i = 0; i < 3000; i++) deep += "for (int a = 0; a < 2; a++) { ";
    CHECK(!check_shader(deep, true, &cost, &why));
    std::printf("40000 made-up texts, %d taken\n%s\n", taken, fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
