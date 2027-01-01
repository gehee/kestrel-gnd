// See app/goggles_ar.hpp. What is done each picture follows hud/osd_ar.cpp's draw_ar, the VRX Pro's.
#include "app/goggles_ar.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <pthread.h>
#include <sys/stat.h>

#include "ar/calib.hpp"
#include "ar/fc_gyro.hpp"
#include "ar/user_button.hpp"
#include "armod/saves.hpp"
#include "armod/script_game.hpp"
#include "armod/scene.hpp"
#include "base/fc_answers.hpp"
#include "hud/ar_choice.hpp"
#include "hud/ar_follow.hpp"
#include "hud/ar_panel.hpp"
#include "hud/ar_words.hpp"
#include "hud/settings.hpp"
#include "motion/imu_stream.hpp"
#include "motion/tricks.hpp"
#include "region/zones.hpp"
#include "render/soft_mesh.hpp"
#include "ui/clock.hpp"
#include "ui_lvgl/font_atlas.hpp"

using kestrel_ui::monotonic_us;

namespace {
constexpr int kModSlot = armod::Library::kModSlot, kPlay = 10;
const Setting<bool>* const kGames[kPlay] = { &hud::setting::ar_gates, &hud::setting::ar_popup, nullptr, &hud::setting::ar_coins, &hud::setting::ar_tower,
    &hud::setting::ar_air_race, &hud::setting::ar_bando, &hud::setting::ar_snake, &hud::setting::ar_sky_rock, &hud::setting::ar_lockdown };
constexpr uint64_t kFlipUs = 5000;      // a layer's new picture is given this long before the refresh it is for
constexpr uint64_t kSpareUs = 6000;     // and begun so much before its work's usual time
constexpr double kLens = 134;           // the field of view of a camera whose lens the air unit does not name
constexpr int kThreads = 2;

int bit(unsigned g) { int i = 0; while (g > 1) { g >>= 1; i++; } return i; }
std::string hex(uint32_t v) { char b[12]; std::snprintf(b, sizeof b, "%08X", v); return b; }
}  // namespace

// ---- the words ---------------------------------------------------------------------------------------------------------
// Painted into the HUD's picture, under the HUD, before the triangles are drawn under both. Only what changed is.
struct GogglesAr::Words {
    struct Word {
        enum Kind : uint8_t { kFill, kFrame, kText } kind = kFill;
        bool outlined = false;
        float x = 0, y = 0, w = 0, h = 0, size = 0;
        float rgb[3] = { 0, 0, 0 }, alpha = 1;
        std::string text;
        kg_rect at{};
        bool operator==(const Word& o) const {
            return kind == o.kind && outlined == o.outlined && x == o.x && y == o.y && w == o.w && h == o.h && size == o.size && alpha == o.alpha &&
                   !std::memcmp(rgb, o.rgb, sizeof rgb) && text == o.text;
        }
    };
    struct Glyphs { canopy::AlphaSurface ink, edge; int dx = 0, dy = 0; unsigned used = 0; };

    Words(const std::string& assets, int w, int h) : dir(assets), W(w), H(h), hud(size_t(w) * size_t(h)), big(assets + "/canopy-font.kuf") {}

    const std::string dir;
    const int W, H;
    std::vector<uint32_t> hud;
    std::vector<Word> was, is;
    kestrel_ui::FontAtlas big;                          // 40 pixels: what is over 48 is it, enlarged
    std::map<int, std::unique_ptr<kestrel_ui::FontAtlas>> font;
    std::map<std::pair<int, std::string>, Glyphs> made;
    unsigned turn = 0;
    bool in_world = false;

    const kestrel_ui::FontAtlas* atlas(float px) {
        const int n = std::max(8, int(std::lround(px)));
        if (n > 48) return nullptr;
        auto& f = font[n];
        if (!f) try { f = std::make_unique<kestrel_ui::FontAtlas>(dir + "/font-" + std::to_string(n) + ".kuf"); } catch (...) { font.erase(n); return nullptr; }
        return f.get();
    }
    float width(const std::string& s, float px) {
        const auto* f = atlas(px);
        return f ? f->advance(s, px / float(f->pixels())) : big.advance(s) * px / float(big.pixels());
    }
    Glyphs& glyphs(const std::string& s, float px, bool edge) {
        Glyphs& g = made[{ int(std::lround(px * 4)), s }];
        g.used = turn;
        if (g.ink.pixels.empty()) {
            if (const auto* f = atlas(px)) {
                g.ink = f->rasterize(s, px / float(f->pixels()));
                g.dx = int(std::lround(2 * px / 40 - 2)) + g.ink.x, g.dy = g.ink.y - f->baseline();
            } else {
                const auto from = big.rasterize(s);
                const float k = px / float(big.pixels());
                auto& o = g.ink;
                o.width = std::max(1, int(std::ceil(float(from.width) * k))), o.height = std::max(1, int(std::ceil(float(from.height) * k)));
                o.pixels.resize(size_t(o.width) * size_t(o.height));
                for (int y = 0; y < o.height; y++) {
                    const float v = std::clamp((float(y) + 0.5f) / k - 0.5f, 0.0f, float(from.height - 1));
                    const int y0 = int(v), y1 = std::min(y0 + 1, from.height - 1);
                    for (int x = 0; x < o.width; x++) {
                        const float u = std::clamp((float(x) + 0.5f) / k - 0.5f, 0.0f, float(from.width - 1));
                        const int x0 = int(u), x1 = std::min(x0 + 1, from.width - 1);
                        const auto p = [&](int a, int b) { return float(from.pixels[size_t(b) * size_t(from.width) + size_t(a)]); };
                        const float fx = u - float(x0), fy = v - float(y0);
                        o.pixels[size_t(y) * size_t(o.width) + size_t(x)] = uint8_t((p(x0, y0) * (1 - fx) + p(x1, y0) * fx) * (1 - fy) + (p(x0, y1) * (1 - fx) + p(x1, y1) * fx) * fy + 0.5f);
                    }
                }
                g.dx = 0, g.dy = -int(std::lround(float(big.baseline()) * k));
            }
        }
        if (edge && g.edge.pixels.empty() && !g.ink.pixels.empty()) {   // the word as wide again all round, to stand dark behind it
            const int r = std::max(1, int(std::lround(std::max(1.5f, px * 0.06f)))), w = g.ink.width, h = g.ink.height;
            auto& o = g.edge;
            o.width = w + 2 * r, o.height = h + 2 * r, o.x = o.y = -r;
            std::vector<uint8_t> across(size_t(o.width) * size_t(h));
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    if (const uint8_t a = g.ink.pixels[size_t(y) * size_t(w) + size_t(x)])
                        for (int k = 0; k <= 2 * r; k++) { auto& d = across[size_t(y) * size_t(o.width) + size_t(x + k)]; d = std::max(d, a); }
            o.pixels.assign(size_t(o.width) * size_t(o.height), 0);
            for (int y = 0; y < h; y++)
                for (int k = 0; k <= 2 * r; k++)
                    for (int x = 0; x < o.width; x++) { auto& d = o.pixels[size_t(y + k) * size_t(o.width) + size_t(x)]; d = std::max(d, across[size_t(y) * size_t(o.width) + size_t(x)]); }
        }
        return g;
    }

    // The painter of hud/ar_words.hpp.
    void world(bool on) { in_world = on; }
    void add(Word w, int x, int y, int ww, int hh) {
        const int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(W, x + ww), y1 = std::min(H, y + hh);
        if (x0 >= x1 || y0 >= y1 || w.alpha <= 0.003f) return;
        w.at = { x0, y0, x1 - x0, y1 - y0 };
        is.push_back(std::move(w));
    }
    void fill(float x, float y, float w, float h, const float* c, float a) {
        Word o;
        o.x = std::round(x), o.y = std::round(y), o.w = std::round(x + w) - o.x, o.h = std::round(y + h) - o.y, o.alpha = a;
        std::copy(c, c + 3, o.rgb);
        add(o, int(o.x), int(o.y), int(o.w), int(o.h));
    }
    void frame(float x, float y, float w, float h, float t, const float* c, float a) {
        t = std::max(1.0f, std::round(t));
        fill(x, y, w, t, c, a), fill(x, y + h - t, w, t, c, a), fill(x, y + t, t, h - 2 * t, c, a), fill(x + w - t, y + t, t, h - 2 * t, c, a);
    }
    void put(const char* s, float x, float y, float size, int align, const float* c, float a, bool edge) {
        if (!*s) return;
        if (in_world) size = std::max(12.0f, std::round(size / 4) * 4);   // (it comes nearer: not another size for every picture)
        const float w = width(s, size);
        Word o;
        o.kind = Word::kText, o.outlined = edge, o.text = s, o.size = size, o.alpha = a;
        o.x = std::round(x - (align == 1 ? w / 2 : align == 2 ? w : 0)), o.y = std::round(y);
        std::copy(c, c + 3, o.rgb);
        const Glyphs& g = glyphs(o.text, size, edge);
        const int r = edge ? -g.edge.x : 0;
        add(o, int(o.x) + g.dx - r, int(o.y) + g.dy - r, g.ink.width + 2 * r, g.ink.height + 2 * r);
    }
    void text(const char* s, float x, float y, float size, int align, const float* c, float a) { put(s, x, y, size, align, c, a, false); }
    void text_fx(const char* s, float x, float y, float size, int align, const float* c, float a, const float* = nullptr, float = 0) { put(s, x, y, size, align, c, a, true); }
    float text_w(const char* s, float size) { return width(s, in_world ? std::max(12.0f, std::round(size / 4) * 4) : size); }

    // top over what is there, both straight alpha.
    static uint32_t over(uint32_t top, uint32_t under) {
        const uint32_t a = top >> 24, b = under >> 24;
        if (a == 255 || !b) return top;
        if (!a) return under;
        const uint32_t k = b * (255 - a) / 255, all = a + k;
        uint32_t out = all << 24;
        for (int s = 0; s < 24; s += 8) out |= (((top >> s & 255) * a + (under >> s & 255) * k + all / 2) / all) << s;
        return out;
    }
    void cover(const kg_rect& r, int x0, int y0, const canopy::AlphaSurface& s, uint32_t colour, float alpha) {
        const int k = int(alpha * 256);
        const int ya = std::max(r.y, y0), yb = std::min(r.y + r.height, y0 + s.height), xa = std::max(r.x, x0), xb = std::min(r.x + r.width, x0 + s.width);
        for (int y = ya; y < yb; y++) {
            const uint8_t* in = &s.pixels[size_t(y - y0) * size_t(s.width)] - x0;
            uint32_t* out = &hud[size_t(y) * size_t(W)];
            for (int x = xa; x < xb; x++) if (in[x]) out[x] = over(uint32_t(in[x] * k >> 8) << 24 | colour, out[x]);
        }
    }
    // One part of it anew: the words that reach into it, the HUD over them.
    void part(const kg_rect& r, const uint32_t* px) {
        for (int y = r.y; y < r.y + r.height; y++) std::fill_n(&hud[size_t(y) * size_t(W) + size_t(r.x)], r.width, 0u);
        for (const Word& o : is) {
            if (o.at.x >= r.x + r.width || o.at.x + o.at.width <= r.x || o.at.y >= r.y + r.height || o.at.y + o.at.height <= r.y) continue;
            const auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
            const uint32_t colour = byte(o.rgb[0]) << 16 | byte(o.rgb[1]) << 8 | byte(o.rgb[2]);
            if (o.kind == Word::kText) {
                const Glyphs& g = glyphs(o.text, o.size, o.outlined);
                if (o.outlined) cover(r, int(o.x) + g.dx + g.edge.x, int(o.y) + g.dy + g.edge.y, g.edge, 0x00000d, o.alpha * 0.8f);
                cover(r, int(o.x) + g.dx, int(o.y) + g.dy, g.ink, colour, o.alpha);
                continue;
            }
            const uint32_t v = byte(o.alpha) << 24 | colour;
            const int ya = std::max(r.y, o.at.y), yb = std::min(r.y + r.height, o.at.y + o.at.height), xa = std::max(r.x, o.at.x), xb = std::min(r.x + r.width, o.at.x + o.at.width);
            for (int y = ya; y < yb; y++) for (int x = xa; x < xb; x++) { uint32_t& p = hud[size_t(y) * size_t(W) + size_t(x)]; p = over(v, p); }
        }
        for (int y = r.y; y < r.y + r.height; y++) {
            const uint32_t* in = px + size_t(y) * size_t(W);
            uint32_t* out = &hud[size_t(y) * size_t(W)];
            for (int x = r.x; x < r.x + r.width; x++) if (in[x] >> 24) out[x] = over(in[x], out[x]);
        }
    }
    void begin() { turn++; is.clear(); in_world = false; }
    // What changed, the HUD's own changes among it.
    void changes(std::vector<kg_rect>* all) const {
        const size_t n = std::max(was.size(), is.size());
        for (size_t i = 0; i < n; i++) {
            if (i < was.size() && i < is.size() && was[i] == is[i]) continue;
            if (i < was.size()) all->push_back(was[i].at);
            if (i < is.size()) all->push_back(is[i].at);
        }
    }
    void end() {
        was = is;
        if (made.size() > 96) for (auto g = made.begin(); g != made.end();) turn - g->second.used > 30 ? g = made.erase(g) : ++g;
        if (font.size() > 14) font.clear();
    }
};

// ---- the session -------------------------------------------------------------------------------------------------------
struct GogglesAr::State : ArFollow {
    State(int w, int h) : mesh(w, h, kThreads) { scene.by_processor = true; }
    ar::Scene scene;
    render::SoftMesh mesh;
    ar::Extras extras;
    uint64_t fed[MspOsd::kTelemGroups] = {};
    uint64_t imu_resets = 0, imu_losses = 0, stand_losses = 0, sei_imu_us = 0, no_ar_us = 0;
    uint32_t trick_seq = motion::Tricks::kFromNow, zone_gen = 0;
    ar::CameraFromFc stand;
    ar::Learned stand_mount;
    ar::GyroChoice gyro;
    ar::UserButton user1;
    bool stand_in = false, user1_held = false, noticed = false, baro = true;
    int turns_by = 0, ceiling_m = -1, area_m = 120, no_gps = 1, place_word = 0;
    double last_t = 0, share = 0;
    float glow = 0.5f, cover = 1;
    std::vector<base::FcAnswer> answers;
    // How it goes, for the log.
    double work_us = 12000;            // what a picture takes, the last ones more than those before
    uint64_t told_us = 0;
    int drawn = 0, late = 0;
    double sum_ms = 0, most_ms = 0;
};

GogglesAr::GogglesAr(const kg_goggles_config& c, Settings& settings, MspOsd& fc, const std::string& assets, const std::string& dir)
    : c_(c), settings_(settings), fc_(fc), assets_(assets), dir_(dir), mods_(std::make_shared<armod::Library>()), options_(settings) {
    thread_ = std::thread([this] { run(); });
}

GogglesAr::~GogglesAr() {
    quit_ = true;
    wake_.notify_all();
    thread_.join();
    options_.flush();
    motion::Tricks::get().set_wanted(false);
}

std::shared_ptr<const armod::Library> GogglesAr::mods() const { std::lock_guard<std::mutex> l(mu_); return mods_; }

bool GogglesAr::wanted() const {
    std::lock_guard<std::mutex> l(mu_);
    return power_ && (choice().any() || now_.arm != 1);
}

ArChoice GogglesAr::choice() const {   // mu_ held
    ArChoice c;
    c.gates = gates_, c.signal = signal_, c.home = home_, c.map = map_, c.ceiling = ceiling_, c.game = game_;
    c.mod = mod_, c.mods = mods_, c.options = values_, c.maps = maps_.all();
    c.ceiling_m = ceiling_m_, c.room_m = room_.now(), c.gps = room_.gps();
    return c;
}

// mu_ held, as in all of these.
void GogglesAr::options_take() {
    values_ = options_.all(*mods_);
    style_ = choice().style();
    const armod::Mod* m = game_ == kModSlot ? mods_->find(mod_) : game_ > 0 ? mods_->slot(game_) : nullptr;
    motion::Tricks::get().set_wanted(power_ && (game_ == (int)ar::GameId::kTower || (m && m->source && m->pkg->m.wants("tricks"))));
}

void GogglesAr::load() {
    using namespace hud::setting;
    power_ = settings_.get(ar_on);
    gates_ = settings_.get(hud::setting::ar_gates);
    game_ = 0;
    mod_.clear();
    for (int i = 1; i < kPlay && !gates_ && !game_; i++) if (kGames[i] && settings_.get(*kGames[i])) game_ = i;
    if (!gates_ && !game_) {
        const std::string id = settings_.get(hud::setting::ar_mod);
        if (!id.empty() && mods_->source(kModSlot, id)) game_ = kModSlot, mod_ = id;
    }
    signal_ = settings_.get(ar_signal), home_ = settings_.get(ar_home), map_ = settings_.get(ar_map), ceiling_ = settings_.get(ar_ceiling);
    ceiling_m_ = std::clamp(settings_.get(hud::setting::ar_ceiling_m), 0, 500);
    gyro_ = std::clamp(settings_.get(hud::setting::ar_gyro), 0, 2);
    room_.load(-1);
    if (!power_) gates_ = signal_ = home_ = map_ = ceiling_ = false, game_ = 0, mod_.clear();
    options_take();
}

void GogglesAr::play(int which) {
    gates_ = which == 0;
    game_ = which;
    mod_.clear();
    for (int i = 0; i < kPlay; i++) if (kGames[i] && settings_.get(*kGames[i]) != (i == which)) settings_.set(*kGames[i], i == which);
    if (!settings_.get(hud::setting::ar_mod).empty()) settings_.set(hud::setting::ar_mod, std::string());
    options_take();
}

void GogglesAr::play_mod(const std::string& id) {
    if (!mods_->source(kModSlot, id)) return;
    gates_ = false;
    game_ = kModSlot;
    mod_ = id;
    for (const Setting<bool>* g : kGames) if (g && settings_.get(*g)) settings_.set(*g, false);
    settings_.set(hud::setting::ar_mod, id);
    options_take();
}

void GogglesAr::stop(int which) {
    if (which == 0) gates_ = false;
    else if (game_ == which) game_ = 0;
    if (which == kModSlot) { mod_.clear(); settings_.set(hud::setting::ar_mod, std::string()); }
    else settings_.set(*kGames[which], false);
    options_take();
}

bool GogglesAr::option(const std::string& id, int value) {
    if (now_.arm == 1) return true;   // (the game would start over under the pilot)
    const ArChoice c = choice();
    const armod::Mod* m = c.mod_on();
    if (!m || !m->pkg) return true;
    if (id == "opt.defaults") options_.defaults(m->pkg->m);
    else if (id.compare(0, 4, "opt.") == 0) { if (const auto* s = m->pkg->m.setting(id.substr(4))) options_.set(m->id, *s, value); }
    options_take();
    return true;
}

bool GogglesAr::command(const std::string& cmd) {
    std::lock_guard<std::mutex> l(mu_);
    if (!s_) { reply_ = "FLY FIRST"; return false; }
    std::string reply, id;
    const bool ok = s_->s.command(s_->last_t, cmd, &reply);
    reply_ = ar_words::upper(reply);
    area_ = area_state(*s_);
    keep_area(*s_);
    if (s_->s.take_course_change(&id)) settings_.set(hud::setting::ar_course_id, id);
    return ok;
}

// AR Courses, which has no page here: from one course to the next, the last one to none.
void GogglesAr::next_course() {
    std::string now, then;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!s_ || s_->s.recording()) return;
        now = s_->s.course_id();
        bool take = now.empty();
        for (const ar::CourseInfo& c : s_->s.library().list()) {
            if (take) { then = c.id; break; }
            take = c.id == now;
        }
    }
    if (!then.empty()) command("select " + then);
    else if (!now.empty()) command("none");
}

bool GogglesAr::apply(const std::string& id, int value) {
    if (!ar_asks(id)) return false;
    const uint64_t now = monotonic_us();
    const bool on = value != 0;
    if (id == "ar_courses") { next_course(); return true; }
    if (id == "ar_area") {
        leave_ = command(area_ != 2 ? "area new" : "area done");
        std::lock_guard<std::mutex> l(mu_);
        said_ = reply_;
        said_us_ = leave_ ? 0 : now;
        return true;
    }
    if (id == "ar_area_delete") {
        if (area_ == 2) leave_ = command("area cancel");
        else if (area_ask_us_ && now - area_ask_us_ < 4000000) { area_ask_us_ = 0; command("area delete"); }
        else area_ask_us_ = now;
        return true;
    }
    std::lock_guard<std::mutex> l(mu_);
    if (id.compare(0, 4, "opt.") == 0 || id.compare(0, 4, "map.") == 0) return option(id, value);
    if (id.compare(0, 4, "mod:") == 0) {
        if (on) play_mod(id.substr(4)); else if (game_ == kModSlot && mod_ == id.substr(4)) stop(kModSlot);
        return true;
    }
    if (id == "ar_on") {
        strip_.asked(now);
        if (on == power_) return true;
        settings_.set(hud::setting::ar_on, on);
        load();
        open_us_ = now;
        printf("ar: %s\n", on ? "on" : "off");
        return true;
    }
    if (id == "ar_none") { if (gates_) stop(0); if (game_) stop(game_); return true; }
    static const std::pair<const char*, int> games[] = { { "ar_gates", 0 }, { "ar_popup", 1 }, { "ar_coins", 3 }, { "ar_tower", 4 }, { "ar_air_race", 5 },
        { "ar_bando", 6 }, { "ar_snake", 7 }, { "ar_worlds", kWorlds }, { "ar_lockdown", 9 } };
    for (const auto& g : games) if (id == g.first) { if (on) play(g.second); else stop(g.second); return true; }
    const std::pair<const Setting<bool>*, bool*> flags[] = { { &hud::setting::ar_signal, &signal_ }, { &hud::setting::ar_home, &home_ }, { &hud::setting::ar_map, &map_ }, { &hud::setting::ar_ceiling, &ceiling_ } };
    for (const auto& f : flags) if (id == f.first->key) { *f.second = on; settings_.set(*f.first, on); return true; }
    if (id == "ar_gyro") gyro_ = value, settings_.set(hud::setting::ar_gyro, value);
    else if (id == "ar_baro") settings_.set(hud::setting::ar_baro, on);   // (taken up when not armed)
    else if (id == "ar_ceiling_m") ceiling_m_ = value, settings_.set(hud::setting::ar_ceiling_m, value);
    return true;
}

void GogglesAr::fill(kestrel_ui::ArLauncher* out, uint64_t now) {
    using kestrel_ui::ArLauncher;
    ArPanelFacts f;
    uint64_t us[MspOsd::kTelemGroups];
    f.msp = fc_.polled(us);
    f.msp_us = us;
    std::lock_guard<std::mutex> l(mu_);
    f.mods = mods_;
    f.chosen = choice();
    f.eye = false;
    f.by_picture = [](int) { return false; };
    f.now = now;
    f.power = power_;
    f.armed = now_.arm == 1;
    f.linked = now_.linked;
    link_us_ = !f.linked ? 0 : link_us_ ? link_us_ : now;
    f.link_us = link_us_, f.open_us = open_us_;
    f.area = area_;
    f.unit = &unit_;
    f.sei_us = sei_us_;
    f.answers_hz = answers_hz_;
    f.baro = settings_.get(hud::setting::ar_baro);
    f.no_gps = 0;
    f.fov = settings_.get(hud::setting::ar_fov_deg);
    if (f.fov <= 0) f.fov = int(kLens);         // (never learned here)
    f.gyro = gyro_;
    f.area_ask_us = area_ask_us_, f.said = said_, f.said_us = said_us_;
    f.strip = &strip_;
    if (s_) {
        const ar::Session& s = s_->s;
        f.session.recording = s.recording();
        f.session.lap = s.race().has_best();
        f.session.flown = s.ghost_lines().flights() > 0;
        f.session.turns_by = s_->turns_by;
        f.session.area_known = s.area_known();
        f.session.quad = s.quad();
        if (!s.course_id().empty()) f.session.course = s.course_name();
        const ar::Game* g = s.games().game();
        if (f.chosen.courses()) {
            if (g && g->own_course()) f.session.best = g->best_text(), f.session.lap = !f.session.best.empty();
            else if (s.course_best() > 0) f.session.best = ar::format_time(s.course_best());
        } else if (game_ && (int)s.games().id() == game_ && g) f.session.best = g->best_text(), f.session.offers = g->offers();
    }
    ArLauncher a = ar_panel_fill(f);
    a.off_key = "BACK";
    for (auto& t : a.tiles) {
        const bool room = t.id == "ar_room_m", sounds = t.id == "ar_sounds";
        if (!room && !sounds) continue;
        t.off = true, t.on = false, t.picks.clear(), t.note.clear();
        t.value = "NOT HERE";
        t.help = room ? "Indoor games are followed by the camera: these goggles do not do that yet. Everything here flies by GPS."
                      : "The games are silent on these goggles for now.";
    }
    *out = std::move(a);
}

// ---- the screen ---------------------------------------------------------------------------------------------------------
void GogglesAr::present(const uint32_t* px, const kg_rect* changed, int n) {
    std::lock_guard<std::mutex> l(layer_);
    px_ = px;
    if (owns_) { dirty_.insert(dirty_.end(), changed, changed + n); return; }
    if (std::exchange(whole_, false)) {
        const kg_rect all{ 0, 0, c_.width, c_.height };
        c_.present(c_.ctx, px, &all, 1);
    } else if (n) c_.present(c_.ctx, px, changed, n);
}

void GogglesAr::release() {
    std::lock_guard<std::mutex> l(layer_);
    if (owns_) owns_ = false, whole_ = true, dirty_.clear();   // (the UI's thread gives all of its own at its next turn)
}

// layer_ held, px_ there.
void GogglesAr::compose(const ArView* v, float scale, bool stats, bool tricks) {
    if (!words_) words_ = std::make_unique<Words>(assets_, c_.width, c_.height);
    Words& w = *words_;
    w.begin();
    if (v) {
        ar_words::Summary card;
        card.stats = stats, card.tricks = tricks;
        ar_words::paint(w, *v, hud_theme_current(), 0, 0, scale, card);
    }
    std::vector<kg_rect> all = std::move(dirty_);
    dirty_.clear();
    w.changes(&all);
    for (const kg_rect& r : all) {
        const int x0 = std::max(0, r.x), y0 = std::max(0, r.y), x1 = std::min(c_.width, r.x + r.width), y1 = std::min(c_.height, r.y + r.height);
        if (x0 >= x1 || y0 >= y1) continue;
        w.part({ x0, y0, x1 - x0, y1 - y0 }, px_);
        s_->mesh.hud_changed(x0, y0, x1 - x0, y1 - y0);
    }
    w.end();
}

void GogglesAr::tick(const Now& n, uint64_t) {
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!n.linked && now_.linked) shots_.clear();
        now_ = n;
        if (n.unit) unit_ = *n.unit;
        now_.unit = nullptr;
    }
    bool whole;
    const uint32_t* px;
    { std::lock_guard<std::mutex> l(layer_); whole = whole_ && !owns_; px = px_; }
    if (whole && px) present(px, nullptr, 0);
}

void GogglesAr::shown(const kg_goggles_shown& s) {
    if (!s.capture_us || !s.shown_us) return;
    {
        std::lock_guard<std::mutex> l(mu_);
        double use;
        if (!pclock_.take(double(s.capture_us) * 1e-6, double(s.shown_us) * 1e-6, &use)) return;
        if (!shots_.empty() && s.capture_us <= shots_.back().capture) { if (shots_.back().capture - s.capture_us < 500000) return; shots_.clear(); }
        shots_.push_back({ s.shown_us, s.capture_us });
        if (shots_.size() > 16) shots_.erase(shots_.begin());
        const float way = s.air_ms + s.radio_ms + s.decode_ms + s.screen_ms;
        air_minus_ground_ = int64_t(s.capture_us) - int64_t(s.shown_us) + int64_t(way * 1000);
    }
    wake_.notify_all();
}

// ---- its thread ---------------------------------------------------------------------------------------------------------
void GogglesAr::run() {
    pthread_setname_np(pthread_self(), "fpvos-ar");
    {
        const uint64_t began = monotonic_us();
        auto all = std::make_shared<armod::Library>();
        all->load_builtin();
        armod::ModScene::flat_triangles = 8000;
        std::error_code e;
        std::filesystem::create_directories(dir_, e);
        armod::Saves::instance().keep_in(dir_ + "/mod-saves");
        for (const armod::Mod& m : all->mods()) {
            if (m.ok() && m.game()) armod::Saves::instance().load(m.id);
            if (!m.ok()) printf("mods: %s: %s (%s)\n", m.id.c_str(), m.problem.c_str(), m.detail.c_str());
        }
        std::lock_guard<std::mutex> l(mu_);
        mods_ = all;
        options_.keep_in(dir_ + "/mod-settings", *all);
        maps_.keep_in("", all);
        load();
        printf("ar: %d mods, read in %u ms\n", (int)all->mods().size(), unsigned((monotonic_us() - began) / 1000));
    }
    uint64_t last_target = 0;
    while (!quit_) {
        uint64_t target = 0, up = 0, start = 0, period = 0;
        bool any, draw, fresh;
        {
            std::lock_guard<std::mutex> l(mu_);
            const uint64_t now = monotonic_us();
            any = power_ && choice().any();
            fresh = now_.linked && shots_.size() >= 8 && now - shots_.back().shown < 600000;
            draw = any && fresh && now_.may_draw;
            if (any && fresh) {
                std::vector<uint64_t> gap, wait;
                for (size_t i = 0; i < shots_.size(); i++) {
                    wait.push_back(shots_[i].shown - shots_[i].capture);   // (two clocks: only its steadiness matters)
                    if (i) gap.push_back(shots_[i].capture - shots_[i - 1].capture);
                }
                std::nth_element(gap.begin(), gap.begin() + long(gap.size() / 2), gap.end());
                std::sort(wait.begin(), wait.end(), [](uint64_t a, uint64_t b) { return int64_t(a - b) < 0; });
                period = gap[gap.size() / 2];
                const uint64_t way = wait[wait.size() / 2];
                const uint64_t lead = uint64_t(s_ ? s_->work_us : 12000) + kSpareUs + kFlipUs;
                const uint64_t step = period < 15000 ? 2 * period : period;
                if (period < 4000 || period > 60000) any = draw = false;
                else {
                    target = shots_.back().capture;
                    const uint64_t not_before = last_target && last_target + 500000 > target ? last_target + step - period / 2 : 0;
                    while (target + way < now + lead || target < not_before) target += period;
                    up = target + way;
                    start = up - lead;
                }
            }
        }
        if (!any || !fresh) {
            release();
            std::vector<base::FcAnswer> q;
            base::fc_answers_take(&q);   // nobody else takes them: the strip says what the quad lacks by whether they come
            for (const base::FcAnswer& o : q) answer(o, monotonic_us());
            {
                std::lock_guard<std::mutex> l(mu_);
                if (s_) {
                    keep_saves(*s_);
                    if (!power_ || !choice().any()) {   // put away: a game's program ends, and its models go
                        s_->files.wait();
                        s_.reset();
                        words_.reset();
                        area_ = 0;
                    }
                }
            }
            std::unique_lock<std::mutex> l(wake_mu_);
            wake_.wait_for(l, std::chrono::milliseconds(50));
            continue;
        }
        if (!draw) release();
        for (uint64_t now; !quit_ && (now = monotonic_us()) < start;) std::this_thread::sleep_for(std::chrono::microseconds(std::min<uint64_t>(start - now, 20000)));
        if (quit_) break;
        last_target = target;
        picture(target, up, draw);
    }
    release();
    std::lock_guard<std::mutex> l(mu_);
    if (s_) { keep_saves(*s_); s_->files.wait(); s_.reset(); }
}

void GogglesAr::answer(const base::FcAnswer& q, uint64_t now) {
    sei_us_ = now;
    if (q.cmd != 102) return;
    answers_.add(double(q.t_us) * 1e-6);
    answers_hz_ = answers_.hz();
}

// What is known of the quad by t, the air unit's clock: mu_ held.
void GogglesAr::feed(uint64_t now, double t, const air::UnitState& u) {
    State& a = *s_;
    motion::ImuStream& imu = motion::ImuStream::get();
    const auto st = imu.status();
    const int64_t cap = int64_t(std::llround(t * 1e6));
    base::fc_answers_take(&a.answers);
    for (const base::FcAnswer& q : a.answers) {
        answer(q, now);
        if (q.cmd != 102 || q.n < 12) continue;
        a.sei_imu_us = now;
        const int16_t g[3] = { int16_t(q.p[6] | q.p[7] << 8), int16_t(q.p[8] | q.p[9] << 8), int16_t(q.p[10] | q.p[11] << 8) };
        a.stand.add(double(q.t_us) * 1e-6, g);
    }
    const bool stand_in = a.gyro.fc((ar::GyroFrom)gyro_, double(now) * 1e-6, st.live, a.sei_imu_us ? double(a.sei_imu_us) * 1e-6 : -1, true);
    a.last_t = t;
    a.s.clock(t, double(now) * 1e-6);
    a.s.set_tilt(fc_.cam_tilt_deg());
    follow_quad(a, hex(now_.peer).c_str(), u.info.get("model"), u.info.get("sensor"), t);
    if (stand_in != a.stand_in) {
        a.stand_in = stand_in;
        a.s.gyro_reset(t);
        a.s.set_stand_in(t, stand_in);
        a.imu_losses = imu.losses_at(cap);
        a.stand_losses = a.stand.losses();
        printf("ar: turning by the %s gyro\n", stand_in ? "flight controller's" : "camera's");
    }
    const ar::Learned& k = a.s.quad();
    if (k.tilt_deg != a.stand_mount.tilt_deg || k.yaw_deg != a.stand_mount.yaw_deg || k.roll_deg != a.stand_mount.roll_deg) a.stand.set_mount(k.body_from_cam()), a.stand_mount = k;
    if (stand_in) {
        if (a.stand.losses() != a.stand_losses) a.s.gyro_gap(t), a.stand_losses = a.stand.losses();
    } else if (st.resets != a.imu_resets) {
        a.imu_resets = st.resets;
        a.imu_losses = imu.losses_at(cap);
        a.s.gyro_reset(t);
    }
    if (const uint64_t losses = imu.losses_at(cap); !stand_in && losses > a.imu_losses) a.s.gyro_gap(t), a.imu_losses = losses;
    motion::Quat q;
    const bool turned = stand_in ? a.stand.at(t, &q) : imu.orientation_at(cap, &q);
    a.turns_by = !turned ? 0 : stand_in ? 2 : 1;
    if (turned) {
        a.s.gyro(t, q);
        double v[3], n = 0, g2 = 0;
        if (!stand_in && imu.velocity_at(cap, v, &n, &g2)) a.s.accel(t, ar::Vec3{ v[0], v[1], v[2] }, n, g2);
    }

    uint64_t us[MspOsd::kTelemGroups];
    const MspTelemState m = fc_.polled(us);
    const auto came = [&](unsigned g) { const int i = bit(g); return us[i] && us[i] != a.fed[i] ? (a.fed[i] = us[i], true) : false; };
    const auto at = [&](unsigned g) { return double(int64_t(us[bit(g)]) + air_minus_ground_) * 1e-6; };
    const bool exact = sei_us_ && now - sei_us_ < 2000000;
    a.s.set_exact_times(t, exact);
    if (came(MspTelem::G_ATT) && m.have_att && !exact) a.s.fc_attitude(at(MspTelem::G_ATT), m.roll_deg, m.pitch_deg, m.heading_deg);
    if (came(MspTelem::G_GPS) && m.have_gps && !exact) {
        a.s.gps(at(MspTelem::G_GPS), m.lat, m.lon, m.fix ? 2 : 0, m.sats, m.gps_speed_kmh / 3.6, m.course_deg);
        if (m.fix && m.sats >= 6) a.s.gps_alt(at(MspTelem::G_GPS), m.gps_alt_m);
    }
    for (const base::FcAnswer& x : a.answers) a.s.fc_answer(double(x.t_us) * 1e-6, x.cmd, x.p, x.n);
    if (m.have_arm) a.s.set_armed(t, m.armed);
    for (motion::Trick tr; motion::Tricks::get().take_landed(&a.trick_seq, &tr);) a.s.trick(t, tr);
    if (m.have_sensors) a.s.set_compass(t, m.compass);
    if (came(MspTelem::G_ALT) && m.have_alt && !exact) a.s.height(at(MspTelem::G_ALT), m.alt_m, m.vario_ms);

    ar::Facts f;
    if ((!u.info.kestrel && !u.stock) || u.takes_ar) a.no_ar_us = 0;
    else if (!a.no_ar_us) a.no_ar_us = now;
    f.unit_known = u.takes_ar || (a.no_ar_us && now - a.no_ar_us > 5000000);
    f.unit_takes_ar = u.takes_ar;
    ar_fc_facts(m, us, now, sei_us_, a.baro, &f);
    if (a.s.quad().gps) f.gps_period_s = a.s.quad().gps_period_s;
    const bool armed = m.have_arm && m.armed;
    room_.heard(f, f.fix, armed);
    if (!armed) a.s.set_baro(t, a.baro = settings_.get(hud::setting::ar_baro));
    a.s.set_need(t, ar::need_of(f), m.sats);

    const ArChoice c = choice();
    a.s.set_layers(c.courses(), c.signal, c.home);
    if (a.ceiling_m != ceiling_m_ || a.zone_gen != zones::generation()) a.ceiling_m = ceiling_m_, a.zone_gen = zones::generation(), a.extras.ceiling = ar_ceiling_of(ceiling_m_);
    c.extras(&a.extras);
    a.extras.area_m = a.area_m;
    a.extras.angle_mode = m.have_modes && !std::strcmp(m.mode, "ANGL");
    a.extras.coin_files = a.extras.area_files = true;
    a.s.set_extras(a.extras);
    follow_area(a);
    follow_coins(a);
    follow_mod(a);
    if (c.signal) follow_signal(a, now_.link, now_.live_dbm, now_.warning, t, false, now);
    if (c.courses() && !a.noticed && m.have_gps && m.fix && m.sats >= 6 && a.s.course_id().empty() && !a.s.recording() && !a.s.own_course()) {
        a.noticed = true;
        const auto near = a.s.library().nearby(m.lat, m.lon, 300);
        if (!near.empty()) a.s.notify("course nearby: " + near[0].name, t);
    }
    const auto run = [&](const char* cmd) {
        std::string reply, id;
        a.s.command(t, cmd, &reply);
        if (!reply.empty()) reply_ = ar_words::upper(reply);
        if (a.s.take_course_change(&id)) settings_.set(hud::setting::ar_course_id, id);
    };
    const uint64_t modes_us = us[bit(MspTelem::G_MODES)];
    const bool modes = modes_us && now - modes_us <= 2000000;
    if (modes) a.s.set_button(m.have_user);
    switch (a.user1.step((c.courses() || c.game || a.s.area_maker().on()) && m.have_user && modes, m.user1, now)) {
    case ar::UserButton::kDown:  run("user1 down"); break;
    case ar::UserButton::kPress: run("user1 press"); break;
    case ar::UserButton::kHold:  run("user1 hold"); break;
    default: break;
    }
    if (a.user1_held && !a.user1.held()) run("user1 up");
    a.user1_held = a.user1.held();
    area_ = area_state(a);
}

// One of them, for the picture captured at `target` (the air unit's clock), which is on the screen at `up` (ours).
void GogglesAr::picture(uint64_t target, uint64_t up, bool draw) {
    const uint64_t began = monotonic_us();
    std::unique_lock<std::mutex> l(mu_);
    if (!s_) {
        using namespace hud::setting;
        s_ = std::make_unique<State>(c_.width, c_.height);
        State& a = *s_;
        const int fov = settings_.get(ar_fov_deg);
        a.nameless = true;
        a.lens_set = fov >= 60 && fov <= 200, a.fov = a.lens_set ? fov : 0, a.lens_else = kLens;
        a.glow = float(std::clamp(settings_.get(ar_glow_alpha), 0, 100)) / 100, a.cover = float(std::clamp(settings_.get(ar_walls_pct), 50, 140)) / 100;
        a.area_m = settings_.get(hud::setting::ar_area_m), a.baro = settings_.get(ar_baro);
        ar::SessionConfig cfg;
        cfg.library_dir = dir_ + "/courses";
        cfg.learn = cfg.defer_best = true;
        cfg.pose.ekf = settings_.get(ar_ekf), cfg.pose.ekf_accel = settings_.get(ar_ekf_accel);
        a.s.configure(cfg);
        if (a.lens_set) a.s.fix_lens(0, fov);
        a.quads_dir = dir_ + "/quads", a.signal_dir = dir_ + "/signal", a.coins_dir = dir_ + "/coins", a.areas_dir = dir_ + "/areas", a.places_file = dir_ + "/places.txt";
        const std::string last = settings_.get(ar_course_id);
        std::string reply, id;
        if (!last.empty()) a.s.command(0, "select " + last, &reply);
        a.s.take_course_change(&id);
        { std::lock_guard<std::mutex> k(layer_); owns_ = false; whole_ = true; }
    }
    State& a = *s_;
    // The scene in the pixels it is drawn in: half the screen's.
    const int w = a.mesh.width(), h = a.mesh.height();
    const double share = now_.share > 0 ? now_.share / 100.0 : 1.0;
    if (share != a.share) a.share = share, a.s.set_picture(w, h, share);

    // As far as is known: the gyro's newest sample is ahead of the pictures shown, and the turn from there on by its rate.
    const auto st = motion::ImuStream::get().status();
    uint64_t t_us = target;
    if (gyro_ != (int)ar::GyroFrom::kFc && st.live) t_us = std::min<uint64_t>(t_us, uint64_t(std::max<int64_t>(0, st.newest_us)));
    else t_us = std::min<uint64_t>(t_us, uint64_t(int64_t(began) + air_minus_ground_ - 20000));
    if (target - t_us > 200000) t_us = target;
    t_us = std::max<uint64_t>(t_us, uint64_t(std::llround(a.last_t * 1e6)) < t_us + 500000 ? uint64_t(std::llround(a.last_t * 1e6)) : 0);
    const double t = double(t_us) * 1e-6, at = std::max(t, double(target) * 1e-6);
    feed(began, t, unit_);
    ar_dress(a.s, a.glow, a.cover, style_);
    if (at > t && !a.stand_in) {
        motion::Quat turn;
        int64_t newest = 0;
        if (motion::ImuStream::get().turn_ahead(int64_t(t_us), int64_t(target), &turn, &newest)) a.s.ahead(t, at, turn);
    }
    ArView v{ a.scene, w, h };
    v.w = c_.width, v.h = c_.height;
    v.place_map(now_.ui_scale);
    v.box(&a.s);
    a.s.frame(at, draw ? &a.scene : nullptr);
    { base::SoundList none; a.s.take_sounds(&none); a.s.take_cues(); }   // (silent)
    {
        std::string id;
        double best = 0;
        if (a.s.take_best(&id, &best)) a.files.run([dir = dir_ + "/courses", id, best] { ar::Library(dir).set_best(id, best); });
    }
    if (!draw) return;
    const ArChoice c = choice();
    v.armed = now_.arm == 1, v.making = area_ == 2, v.gates = c.courses(), v.signal = c.signal, v.home = c.home, v.game = c.game;
    if (c.game || c.gates) v.game_name = c.game_name();
    v.room_m = -1;
    v.said = now_.arm != 1;          // (the strip does, on the ground)

    const bool stats = now_.stats_page, tricks = now_.tricks_card;
    const float scale = now_.ui_scale;
    l.unlock();                      // (what follows is this thread's own)

    uint32_t* out = nullptr;
    int buffer = -1;
    {
        std::lock_guard<std::mutex> k(layer_);
        if (!px_) return;
        if (!owns_) {
            owns_ = true, whole_ = false;
            if (!words_) words_ = std::make_unique<Words>(assets_, c_.width, c_.height);
            words_->was.clear();
            dirty_.assign(1, kg_rect{ 0, 0, c_.width, c_.height });
            a.mesh.set_hud(words_->hud.data());
            for (int i = 0; i < render::SoftMesh::kBuffers; i++) a.mesh.forget(i);
        }
        compose(&v, scale, stats, tricks);
        buffer = c_.layer_begin(c_.ctx, &out);
    }
    if (buffer < 0 || buffer >= render::SoftMesh::kBuffers || !out) { release(); return; }
    a.mesh.draw(a.scene.soft.data(), int(a.scene.soft.size()), a.scene.mesh.v.data(), a.scene.mesh.vertices(), out, buffer);
    const uint64_t done = monotonic_us();
    const double took = double(done - began);
    a.work_us = took > a.work_us ? std::min(took, a.work_us + 4000) : a.work_us + (took - a.work_us) * 0.05;
    a.drawn++, a.late += done + 1000 > up, a.sum_ms += took / 1000, a.most_ms = std::max(a.most_ms, took / 1000);
    if (done - a.told_us > 10000000) {
        const armod::Waits x = armod::take_waits();
        if (a.told_us) printf("ar: %d pictures, %.1f ms each, %.1f the most, %d late; the game's own program %.2f ms, late in %d\n", a.drawn, a.sum_ms / a.drawn, a.most_ms, a.late,
                              x.pictures ? x.ms / x.pictures : 0.0, x.late);
        a.told_us = done, a.drawn = a.late = 0, a.sum_ms = a.most_ms = 0;
    }
    if (done + kFlipUs < up) std::this_thread::sleep_for(std::chrono::microseconds(up - kFlipUs - done));
    std::lock_guard<std::mutex> k(layer_);
    if (owns_) c_.layer_show(c_.ctx, buffer);
}
