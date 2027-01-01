// The Companion's AR page (hud/ar_settings): what it lists, what it takes and refuses, and what a
// quad's files are left as.
//   ar_settings_test --text    the page's text with two made-up quads: the Companion's tests are fed it
//                              (its test/fixtures/ar-page.txt)
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "ar/calib.hpp"
#include "hud/ar_settings.hpp"
#include "hud/settings.hpp"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
using Check = kestrel_ui::remote_config::Page::Check;

static std::map<std::string, std::string> lines(const std::string& text) {
    std::map<std::string, std::string> m;
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) {
        const size_t c = l.find(": ");
        CHECK(c != std::string::npos && l.size() < 600);
        for (unsigned char x : l) CHECK(x >= 0x20 && x <= 0x7e);
        if (c != std::string::npos) CHECK(m.emplace(l.substr(0, c), l.substr(c + 2)).second);   // each once
    }
    return m;
}

int main(int argc, char** argv) {
    char tmp[] = "/tmp/ar_settings_XXXXXX";
    const std::string root = mkdtemp(tmp), quads = root + "/quads", conf = root + "/conf";
    { std::ofstream(conf) << "ar_quads_dir: " << quads << "\nar_course_id: secret-course\nekf_x: 1\n"; }
    Settings s;
    s.load(conf);
    ArSettings page(s);
    // The games that came with the goggles, for their own options (tools/test/ar_options_test.cpp has the rest of those).
    auto mods = std::make_shared<armod::Library>();
    mods->load_builtin();
    page.mods = [&] { return std::shared_ptr<const armod::Library>(mods); };
    page.game_on = [] { return std::string("air-race"); };
    std::string why;
    auto refused = [&](const char* k, const char* v) { why.clear(); return page.check(k, v, why) == Check::Bad && !why.empty() && why.size() < 64; };
    auto taken = [&](const std::string& k, const std::string& v) { return page.check(k, v, why) == Check::Ok && page.take(k, v); };

    // Nothing flown yet, nothing set: every setting at its default, described, and its default taken back.
    auto m = lines(page.text());
    int items = 0;
    for (const auto& [key, v] : m) {
        if (key.rfind("item.", 0) != 0) continue;
        items++;
        const std::string k = key.substr(5);
        const std::string group = v.substr(0, v.find(' ')), kind = v.substr(v.find(' ') + 1);
        CHECK(m.count("group." + group) && m.count(k) && !m["label." + k].empty() && m["help." + k].size() > 20);
        CHECK(m[k] == m["default." + k]);
        CHECK(page.check(k, m[k], why) == Check::Ok && page.check(k, "default", why) == Check::Ok);
        CHECK((k == "ar_room_m" || refused(k.c_str(), "-1")) && refused(k.c_str(), "x") && refused(k.c_str(), "") && refused(k.c_str(), "9999"));
        if (kind == "number") {
            int lo = 0, hi = 0, step = 0;
            CHECK(std::sscanf(m["range." + k].c_str(), "%d,%d,%d", &lo, &hi, &step) == 3);
            CHECK(page.check(k, std::to_string(lo), why) == Check::Ok && page.check(k, std::to_string(hi), why) == Check::Ok);
            CHECK(refused(k.c_str(), std::to_string(hi + step).c_str()));
            if (step > 1) CHECK(refused(k.c_str(), std::to_string(lo + 1).c_str()));
        }
    }
    CHECK(items == 27);   // (13 of AR's own, 14 of the games')
    CHECK(m["about.quads"].find("No quad has been flown") == 0);
    CHECK(m["game.air-race.race_level"] == "0" && m["game.air-race.race_gap"] == "100" && m["ar_walls_pct"] == "100" && !m.count("ar_style") && m["game.worlds.art_style"] == "1" && !m.count("game.popup-gates.art_style") && !m.count("group.game.popup-gates") && !m.count("game.lockdown.art_style"));
    CHECK(m["ar_sounds"] == "2" && !m.count("ar_sounds_out") && m["part.sound"] == "AR engine" && m["game.lockdown.fire"] == "0" && m["game.lockdown.aim"] == "0" && taken("game.lockdown.aim", "1") && taken("game.lockdown.aim", "default") && taken("game.lockdown.fire", "1") && taken("game.lockdown.fire", "default") && refused("game.lockdown.fire", "2") && refused("ar_sounds", "4"));
    CHECK(m["ar_area_m"] == "120" && m["ar_glow_alpha"] == "50" && m["ar_ground_hz"] == "30" && m["ar_record"] == "on" && m["when.ar_record"] == "restart");
    // Not the page's: the sensors' weights, where things are, anything else.
    for (const char* k : { "ekf_q_accel", "stand_x", "ar_course_id", "ar_areas_dir", "ar_quads_dir", "ar_on", "ar_indoor", "hud_height", "quad.", "quad.AB", "quad.AB.model" })
        CHECK(page.check(k, "1", why) == Check::NotMine);

    // Set, and set back: the file keeps only what is not the default.
    CHECK(taken("ar_area_m", "200") && taken("ar_room_m", "-1") && refused("ar_room_m", "-2") && taken("ar_room_m", "0") && taken("ar_ceiling_m", "85") && taken("ar_together", "off") && taken("ar_gyro", "2"));
    CHECK(s.get(hud::setting::ar_area_m) == 200 && s.get(hud::setting::ar_ceiling_m) == 85 && !s.get(hud::setting::ar_together) && s.get(hud::setting::ar_gyro) == 2);
    for (const char* k : { "ar_room_m", "ar_ceiling_m", "ar_gyro" }) CHECK(taken(k, "default"));
    CHECK(taken("ar_area_m", "default") && taken("ar_together", "default") && s.all_text().find("ar_area_m") == std::string::npos && s.get(hud::setting::ar_together));
    std::set<std::string> q;
    CHECK(page.changed(&q) && q.empty() && !page.changed(&q));

    // Two quads flown by older goggles: files with one line, read as ever.
    mkdir(quads.c_str(), 0755);
    const std::string a = "00AABBCCDD01", b = "00AABBCCDD02";
    const std::string line = "quad 1 acc 2048 mount 1 24.60 0.50 -0.20 lens 1 141.00 gps 1 0.1000";
    { std::ofstream(quads + "/" + a + ".txt") << line << "\n"; std::ofstream(quads + "/" + b + ".txt") << line << "\n"; std::ofstream(quads + "/notes.txt") << "x\n"; }
    ArSettings::Quad now{ b, "Ascent Lite+", "os02k10" };
    int settled = 0;
    page.linked = [&] { return now; };
    page.settle = [&] { settled++; };
    std::string text = page.text();
    m = lines(text);
    CHECK(settled == 1 && text.find("group.quad." + b) < text.find("group.quad." + a) && text.find("notes") == std::string::npos);
    CHECK(m["group.quad." + b] == "Ascent Lite+ DD02" && m["badge.quad." + b] == "Linked now" && m["group.quad." + a] == "Air unit DD01" && !m.count("badge.quad." + a));
    CHECK(m["facts.quad." + a] == "Camera tilt=25 degrees|Lens width=141 degrees|GPS rate=10 fixes a second|Accelerometer=2048 counts at 1 g");
    CHECK(m["facts.quad." + b].find("Lens width=134 degrees, known for this camera") != std::string::npos);
    now.sensor = "ps5280";   // (another camera fitted: as learned)
    CHECK(lines(page.text())["facts.quad." + b].find("Lens width=141 degrees|") != std::string::npos);
    now.sensor = "os02k10";
    CHECK(m["quad." + a + ".lens"] == "auto" && m["quad." + a + ".gps"] == "m10" && m["item.quad." + a + ".learn"] == "quad." + a + " action");
    CHECK(m["quad." + a + ".tilt"] == "auto" && m["quad." + b + ".fc"] == "10" && m["special.quad." + a + ".tilt"] == "auto=As learned (25 degrees)");
    CHECK(m["special.quad." + a + ".roll"] == "auto=As learned (0 degrees)" && m["choices.quad." + a + ".rate"].find("auto=As learned (10 a second)|5=") == 0);
    // What is the same for each quad is said of the first alone, and the others point there.
    CHECK(m["fold.quad." + b + ".yaw"] == "Fine tuning" && !m.count("fold.quad." + b + ".tilt") && !m.count("help.quad." + a + ".yaw"));
    for (const auto& [k, v] : m) if (k.rfind("as.", 0) == 0) CHECK(m.count("label." + v) && m.count("help." + v) && m.count("default." + v));
    for (const char* secret : { "secret", "course_id", "areas_dir", "ekf", "stand_" }) CHECK(text.find(secret) == std::string::npos);

    if (argc > 1 && std::string(argv[1]) == "--text") {
        std::fputs(text.c_str(), stdout);
        s.flush();
        return std::system(("rm -rf " + root).c_str()) != 0;
    }

    // One quad's own: the other is not touched, nor what was learned.
    CHECK(taken("quad." + a + ".lens", "150") && taken("quad." + a + ".gps", "95"));
    ar::QuadOwn o = ar::load_own(quads + "/" + a + ".own");
    CHECK(o.lens_deg == 150 && o.gps == ar::QuadOwn::kCustom && o.gps_ms == 95 && !ar::load_own(quads + "/" + b + ".own").set());
    ar::Learned l;
    CHECK(ar::load_quad(quads + "/" + a + ".txt", &l) && l.text() == line);
    CHECK(page.changed(&q) && q.size() == 1 && q.count(a));
    m = lines(page.text());
    CHECK(m["quad." + a + ".lens"] == "150" && m["quad." + a + ".gps"] == "95" && m["quad." + b + ".lens"] == "auto");
    CHECK(taken("quad." + a + ".gps", "m8") && ar::load_own(quads + "/" + a + ".own").gps == ar::QuadOwn::kM8);
    CHECK(refused(("quad." + a + ".gps").c_str(), "205") && refused(("quad." + a + ".gps").c_str(), "15") && refused(("quad." + a + ".lens").c_str(), "60"));
    CHECK(page.check("quad.00AABBCCDD03.lens", "150", why) == Check::Bad && page.check("quad.../x.lens", "150", why) != Check::Ok);
    const std::string of = "quad." + a + ".";
    CHECK(taken(of + "tilt", "35") && taken(of + "yaw", "-10") && taken(of + "roll", "0") && taken(of + "rate", "0") && taken(of + "acc", "512") && taken(of + "fc", "25"));
    o = ar::load_own(quads + "/" + a + ".own");
    CHECK(o.tilt == 35 && o.yaw == -10 && o.roll == 0 && o.rate == 0 && o.acc == 512 && o.fc_ms == 25 && o.lens_deg == 150);
    m = lines(page.text());
    CHECK(m[of + "tilt"] == "35" && m[of + "yaw"] == "-10" && m[of + "rate"] == "0" && m[of + "acc"] == "512" && m[of + "fc"] == "25");
    CHECK(m["facts.quad." + a].find("Camera tilt=25 degrees") == 0 && ar::load_quad(quads + "/" + a + ".txt", &l) && l.text() == line);
    for (const auto& [k, v] : std::vector<std::pair<const char*, const char*>>{ { "tilt", "71" }, { "tilt", "-1" }, { "yaw", "11" }, { "yaw", "-11" }, { "yaw", "-" },
             { "roll", "--1" }, { "rate", "1" }, { "rate", "7" }, { "acc", "2000" }, { "acc", "" }, { "fc", "65" }, { "fc", "12" }, { "fc", "auto" }, { "tilt", "3x" } })
        CHECK(refused((of + k).c_str(), v));
    for (const char* k : { "tilt", "yaw", "roll", "rate", "acc" }) CHECK(taken(of + k, "auto"));
    CHECK(taken(of + "fc", "10") && !ar::load_own(quads + "/" + a + ".own").given().any() && ar::load_own(quads + "/" + a + ".own").fc_delay_s() < 0);
    // Learned again: only that, and only that quad.
    CHECK(refused(("quad." + a + ".learn").c_str(), "default") && taken("quad." + a + ".learn", "go"));
    CHECK(!ar::load_quad(quads + "/" + a + ".txt", &l) && ar::load_quad(quads + "/" + b + ".txt", &l) && ar::load_own(quads + "/" + a + ".own").lens_deg == 150);
    m = lines(page.text());
    CHECK(m["facts.quad." + a].find("Camera tilt=not learned yet") == 0 && !m.count("item.quad." + a + ".learn"));
    CHECK(taken("quad." + a + ".lens", "default") && taken("quad." + a + ".gps", "default") && !ar::load_own(quads + "/" + a + ".own").set());
    // Many: the ones flown last, and the one linked.
    for (int i = 10; i < 30; i++) std::ofstream(quads + "/00AABBCCEE" + std::to_string(i) + ".txt") << line << "\n";
    m = lines(page.text());
    size_t n = 0;
    for (const auto& kv : m) n += kv.first.rfind("group.quad.", 0) == 0;
    CHECK(n == ArSettings::kMostQuads && m.count("group.quad." + b));
    CHECK(kestrel_ui::remote_config::split(page.text()).size() < 10);

    s.flush();
    CHECK(!std::system(("rm -rf " + root).c_str()));
    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails != 0;
}
