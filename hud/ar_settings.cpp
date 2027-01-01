#include "hud/ar_settings.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ar/calib.hpp"
#include "ar/pose.hpp"
#include "hud/settings.hpp"

namespace {
using ar::QuadOwn;
constexpr int kM10Ms = 60;   // ar::PoseConfig::gps_delay_exact_s
static_assert(kM10Ms == int(ar::PoseConfig().gps_delay_exact_s * 1000 + 0.5));

struct Range { int lo, hi, step; };
struct Item {
    const char* group;
    const Setting<int>* number;            // one or the other
    const Setting<bool>* flag;
    const char* label;
    const char* help;
    const char* unit;
    Range range;                           // step 0: none
    const char* special;                   // "0=Not set": allowed besides the range
    const char* custom;
    const char* choices;
    bool restart;
    const char* key() const { return number ? number->key : flag->key; }
};

namespace s = hud::setting;
constexpr Item kItems[] = {
    { "games", &s::ar_area_m, nullptr, "Distance from the take-off",
      "How far from the take-off the games put anything. In a field with a Play Area, that area is used instead.",
      "m", { 60, 300, 10 }, nullptr, nullptr, nullptr, false },
    { "games", &s::ar_room_m, nullptr, "Room size",
      "For a quad without a GPS; one with a GPS is outdoors by itself. The side of the clear floor, a square. What the games put up stays inside it. Not set: a room, but what they put up is ahead of you, walls or not. "
      "Outdoors: all of it larger and farther away.",
      "m", { 4, 30, 1 }, "0=Not set|-1=Outdoors", "6=Set the size", nullptr, false },
    { "games", &s::ar_ceiling_m, nullptr, "Ceiling height",
      "The height of the Ceiling, counted from the take-off. The games stay under it. By country: the limit for flying for fun in the country set on "
      "the goggles, where one is known. Check the rules where you fly.",
      "m", { 30, 150, 5 }, "0=By country", "120=Set the height", nullptr, false },
    { "look", &s::ar_glow_alpha, nullptr, "Brightness of the AR lines",
      "How strongly the lines and rings cover the picture. Lower lets more of the picture through; higher is easier to see in sunlight.",
      "%", { 20, 100, 5 }, nullptr, nullptr, nullptr, false },
    { "look", &s::ar_walls_pct, nullptr, "Solid walls",
      "How much the walls of Bando, Floating Island and Sky Canyon hide of the picture behind them. 100 is as they come. Lower lets you see more of what is really there.",
      "%", { 50, 140, 10 }, nullptr, nullptr, nullptr, false },
    { "sound", &s::ar_sounds, nullptr, "Sounds",
      "How loud the games are. They play over HDMI: to the screen's speakers, or headphones on the screen or an audio adapter. Every game brings its own sounds. "
      "Battery and other warnings are beeps of the goggles, and the games go quiet for them.",
      nullptr, {}, nullptr, nullptr, "0=Off|1=Low|2=Medium|3=High", false },
    { "quads", &s::ar_gyro, nullptr, "Gyro",
      "Which gyro turns the AR view, on every quad. Auto: the camera's, or Betaflight's where the camera has none. One that is not there: the other is used.",
      nullptr, {}, nullptr, nullptr, "0=Auto|1=Camera|2=Betaflight", false },
    { "advanced", nullptr, &s::ar_together, "Track with the picture",
      "Finds where the quad is from the picture together with its sensors. Off: GPS and barometer first, corrected by the picture.",
      nullptr, {}, nullptr, nullptr, nullptr, false },
    { "advanced", nullptr, &s::ar_vision, "North from the picture",
      "Puts the heading right by the way the ground moves in the picture, while the GPS alone gives it. Also used to learn a new quad's lens.",
      nullptr, {}, nullptr, nullptr, nullptr, false },
    { "advanced", &s::ar_ground_hz, nullptr, "Pictures used for tracking",
      "How many pictures a second are looked at. Fewer is less work for the goggles and less steady. Off: the quad's place "
      "comes from GPS and barometer alone, and the games cannot be played without a GPS.",
      nullptr, {}, nullptr, nullptr, "0=Off|15=15 a second|20=20 a second|30=30 a second", false },
    { "advanced", nullptr, &s::ar_baro, "Use the barometer",
      "Holds the height with Betaflight's barometer. Off: with the GPS's height, which wanders by several metres. For trying a quad with "
      "and without it. Changed while armed, it counts from the next flight.",
      nullptr, {}, nullptr, nullptr, nullptr, false },
    { "advanced", nullptr, &s::ar_ground_plane, "Follow the ground",
      "Finds the slope and height of the ground, and stands the gates on it. Off: the ground is taken as level with the take-off everywhere.",
      nullptr, {}, nullptr, nullptr, nullptr, true },
    { "advanced", nullptr, &s::ar_record, "Record flights",
      "Saves what the AR was drawn from next to the DVR recordings, a few MB a minute, to look into a flight later. No latitude or longitude is in it.",
      nullptr, {}, nullptr, nullptr, nullptr, true },
};

const Item* item_of(const std::string& key) {
    for (const Item& i : kItems) if (key == i.key()) return &i;
    return nullptr;
}

bool whole(const std::string& v, int* out) {
    const size_t sign = !v.empty() && v[0] == '-';
    if (v.size() == sign || v.size() > 4 + sign || !std::all_of(v.begin() + sign, v.end(), [](unsigned char c) { return std::isdigit(c); })) return false;
    *out = std::atoi(v.c_str());
    return true;
}
bool in(const Range& r, int v) { return r.step > 0 && v >= r.lo && v <= r.hi && (v - r.lo) % r.step == 0; }
// Whether "0=Auto|1=Camera" has v.
bool lists(const char* words, const std::string& v) { return words && ("|" + std::string(words)).find("|" + v + "=") != std::string::npos; }

// Under a quad's heading: quad.<its file's name>.<which>
constexpr Range kLens{ QuadOwn::kLensMin, QuadOwn::kLensMax, 1 }, kDelay{ QuadOwn::kDelayMin, QuadOwn::kDelayMax, 5 };
constexpr int kFcMs = 10;    // ar::PoseConfig::fc_delay_exact_s
static_assert(kFcMs == int(ar::PoseConfig().fc_delay_exact_s * 1000 + 0.5));
// What can be set for a quad instead of what was learned of it. "auto": as learned.
struct OwnItem {
    const char* what;
    int QuadOwn::*at;
    const char* label;
    const char* help;
    const char* unit;
    Range range;           // a number's; step 0: a choice
    const char* choices;
    bool fine;             // under Fine tuning
};
#define STILL_CORRECTED " The tracker still corrects a degree or two in flight."
constexpr OwnItem kOwn[] = {
    { "tilt", &QuadOwn::tilt, "Camera tilt",
      "How far the camera looks up from the frame. Set your own if the goggles never finish learning this quad, or if the gates sit too high or too low."
      STILL_CORRECTED, "degrees", { 0, QuadOwn::kTiltMax, 1 }, nullptr, false },
    { "rate", &QuadOwn::rate, "GPS rate",
      "How many positions a second the GPS gives. Set your own if it is not what the GPS is set to in Betaflight, or if the gates jump at a steady beat.",
      nullptr, {}, "5=5 a second|8=8 a second|10=10 a second|15=15 a second|18=18 a second|20=20 a second|25=25 a second|0=Faster than it is asked", false },
    { "yaw", &QuadOwn::yaw, "Camera turned sideways",
      "How far the camera points right of straight ahead; below 0, left. Set your own if the gates sit off to one side." STILL_CORRECTED,
      "degrees", { -QuadOwn::kSideMax, QuadOwn::kSideMax, 1 }, nullptr, true },
    { "roll", &QuadOwn::roll, "Camera leaning",
      "How far the camera leans to the right on the frame; below 0, to the left. Set your own if the gates lean while you fly level." STILL_CORRECTED,
      "degrees", { -QuadOwn::kSideMax, QuadOwn::kSideMax, 1 }, nullptr, true },
    { "acc", &QuadOwn::acc, "Accelerometer scale",
      "What Betaflight's accelerometer reads at 1 g. Learned while the quad stands still. Set your own only if it is never learned, or is plainly wrong.",
      nullptr, {}, "256=256|512=512|1024=1024|2048=2048|4096=4096", true },
    { "fc", &QuadOwn::fc_ms, "Betaflight delay",
      "How old Betaflight's attitude and height are when they reach the air unit. Not learned: 10 ms was measured on one quad. "
      "Raise it if the gates lag as you pitch and roll, with a slow link between the two.",
      "ms", { 0, QuadOwn::kFcMax, 5 }, nullptr, true },
};
const OwnItem* own_item(const std::string& what) {
    for (const OwnItem& i : kOwn) if (what == i.what) return &i;
    return nullptr;
}
bool own_takes(const OwnItem& i, const std::string& value, int* v) {
    if (value == "default" || (value == "auto" && i.at != &QuadOwn::fc_ms)) { *v = QuadOwn::kNone; return true; }
    return whole(value, v) && (i.choices ? lists(i.choices, std::to_string(*v)) : in(i.range, *v));
}

bool quad_key(const std::string& key, std::string* id, std::string* what) {
    if (key.rfind("quad.", 0) != 0) return false;
    const size_t dot = key.find('.', 5);
    if (dot == std::string::npos) return false;
    *id = key.substr(5, dot - 5);
    *what = key.substr(dot + 1);
    return true;
}
bool quad_id(const std::string& s) {
    return !s.empty() && s.size() <= 32 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) || (c >= 'A' && c <= 'F'); });
}
bool ends(const std::string& s, const char* e, std::string* stem) {
    const std::string x = e;
    if (s.size() <= x.size() || s.compare(s.size() - x.size(), x.size(), x)) return false;
    *stem = s.substr(0, s.size() - x.size());
    return true;
}
std::string number(double v, int places) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.*f", places, v);
    return b;
}
std::string degrees(double v) {   // (never "-0")
    const int d = (int)std::lround(v);
    return std::to_string(d) + (std::abs(d) == 1 ? " degree" : " degrees");
}
void range_line(const std::string& key, const Range& r, std::string* o) {
    *o += "range." + key + ": " + std::to_string(r.lo) + "," + std::to_string(r.hi) + "," + std::to_string(r.step) + "\n";
}
}  // namespace

std::string ArSettings::dir() const { return settings_.get(s::ar_quads_dir); }

// The quads there is a file of, the ones flown or set last first, and the one linked before them all.
std::vector<ArSettings::Quad> ArSettings::quads() const {
    std::vector<std::pair<time_t, std::string>> found;
    if (DIR* d = opendir(dir().c_str())) {
        while (const dirent* e = readdir(d)) {
            std::string id;
            if ((!ends(e->d_name, ".txt", &id) && !ends(e->d_name, ".own", &id)) || !quad_id(id)) continue;
            struct stat st{};
            if (stat((dir() + "/" + e->d_name).c_str(), &st)) continue;
            const auto had = std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.second == id; });
            if (had == found.end()) found.push_back({ st.st_mtime, id });
            else had->first = std::max(had->first, st.st_mtime);
        }
        closedir(d);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::vector<Quad> out;
    const Quad now = linked ? linked() : Quad{};
    if (quad_id(now.id)) out.push_back(now);
    for (const auto& f : found) if (f.second != now.id && out.size() < kMostQuads) out.push_back({ f.second, "" });
    return out;
}

// `first`: the quad described first; what is the same for each is said of that one alone.
void ArSettings::quad_text(const Quad& q, bool now, const std::string& first, std::string* out) const {
    std::string& o = *out;
    const std::string path = dir() + "/" + q.id, g = "quad." + q.id;
    const QuadOwn own = ar::load_own(path + ".own");
    ar::Learned l;
    const bool learned = ar::load_quad(path + ".txt", &l);
    // (its name as one line of plain text: it comes from the air unit)
    std::string name;
    for (char c : q.model.empty() ? own.model : q.model) if (c >= 0x20 && c <= 0x7e && name.size() < 40) name += c;
    const double known = ar::known_lens(name, q.sensor);
    o += "group." + g + ": " + (name.empty() ? "Air unit" : name) + " " + q.id.substr(q.id.size() > 4 ? q.id.size() - 4 : 0) + "\n";
    if (now) o += "badge." + g + ": Linked now\n";
    const std::string none = "not learned yet";
    o += "facts." + g + ": Camera tilt=" + (l.mount ? degrees(l.tilt_deg) : none) +
         "|Lens width=" + (known > 0 ? number(known, 0) + " degrees, known for this camera" : l.lens ? number(l.hfov_deg, 0) + " degrees" : none) +
         "|GPS rate=" + (!l.gps ? none : l.gps_period_s > 0 ? number(1 / l.gps_period_s, 0) + " fixes a second" : "faster than it is asked") +
         "|Accelerometer=" + (l.acc_1g > 0 ? number(l.acc_1g, 0) + " counts at 1 g" : none) + "\n";

    const bool full = q.id == first;
    auto same = [&](const std::string& k, const char* what) { o += "as." + k + ": quad." + first + "." + what + "\n"; };
    auto learned_as = [](bool known, const std::string& value) { return "auto=As learned (" + (known ? value : "not yet") + ")"; };

    std::string k = g + ".lens";
    o += "item." + k + ": " + g + " number\n" + k + ": " + (own.lens_deg ? std::to_string(own.lens_deg) : "auto") + "\n";
    o += "special." + k + ": " + learned_as(known > 0 || l.lens, degrees(known > 0 ? known : l.hfov_deg)) + "\ncustom." + k + ": " + number(known > 0 ? known : l.lens ? std::clamp(l.hfov_deg, 70.0, 190.0) : 127, 0) + "=Set your own\n";
    if (!full) same(k, "lens");
    else {
        o += "label." + k + ": Lens width\nunit." + k + ": degrees\ndefault." + k + ": auto\n";
        range_line(k, kLens, &o);
        o += "help." + k + ": How wide the camera sees from left to right, over its whole sensor. Set your own if the gates swim against the ground as you turn.\n";
    }

    k = g + ".gps";
    o += "item." + k + ": " + g + " number\n" + k + ": " +
         (own.gps == QuadOwn::kCustom ? std::to_string(own.gps_ms) : own.gps == QuadOwn::kM8 ? "m8" : "m10") + "\n";
    if (!full) same(k, "gps");
    else {
        o += "label." + k + ": GPS delay\nunit." + k + ": ms\ndefault." + k + ": m10\n";
        range_line(k, kDelay, &o);
        o += "special." + k + ": m10=M10 (" + std::to_string(kM10Ms) + " ms)|m8=M8 (" + std::to_string(QuadOwn::kM8Ms) + " ms, a starting point)\n";
        o += "custom." + k + ": " + std::to_string(kM10Ms) + "=Custom\n";
        o += "help." + k + ": How old a GPS position is when it reaches the air unit. M10 was measured in flight; no M8 has been, so its choice starts from the same figure. "
             "If the gates slide ahead the faster you fly, choose Custom and raise it; if they fall behind, lower it.\n";
    }

    // The rest, a table's: the plain ones, then "learn again", then the fine ones.
    auto own_text = [&](const OwnItem& i) {
        const std::string k = g + "." + i.what;
        const int v = own.*i.at;
        const bool fc = i.at == &QuadOwn::fc_ms;
        o += "item." + k + ": " + g + (i.choices ? " choice\n" : " number\n");
        o += k + ": " + (v != QuadOwn::kNone ? std::to_string(v) : fc ? std::to_string(kFcMs) : "auto") + "\n";
        if (!fc) {
            // (as learned, in words; and what a value set by hand starts from)
            const int hz = l.gps_period_s > 0 ? (int)std::lround(1 / l.gps_period_s) : 0;
            std::string as;
            int from = 0;
            if (i.at == &QuadOwn::tilt) as = learned_as(l.mount, degrees(l.tilt_deg)), from = (int)std::lround(l.tilt_deg);
            else if (i.at == &QuadOwn::yaw) as = learned_as(l.mount, degrees(l.yaw_deg)), from = (int)std::lround(l.yaw_deg);
            else if (i.at == &QuadOwn::roll) as = learned_as(l.mount, degrees(l.roll_deg)), from = (int)std::lround(l.roll_deg);
            else if (i.at == &QuadOwn::rate) as = learned_as(l.gps, hz ? std::to_string(hz) + " a second" : "faster than it is asked");
            else as = learned_as(l.acc_1g > 0, number(l.acc_1g, 0));
            if (i.choices) o += "choices." + k + ": " + as + "|" + i.choices + "\n";
            else o += "special." + k + ": " + as + "\ncustom." + k + ": " + std::to_string(std::clamp(from, i.range.lo, i.range.hi)) + "=Set your own\n";
        }
        if (!full) { same(k, i.what); return; }
        o += "label." + k + ": " + i.label + "\nhelp." + k + ": " + i.help + "\ndefault." + k + ": " + (fc ? std::to_string(kFcMs) : "auto") + "\n";
        if (i.unit) o += "unit." + k + ": " + i.unit + "\n";
        if (i.range.step) range_line(k, i.range, &o);
        if (i.fine) o += "fold." + k + ": Fine tuning\n";
    };
    for (const OwnItem& i : kOwn) if (!i.fine) own_text(i);

    if (learned) {
        k = g + ".learn";
        o += "item." + k + ": " + g + " action\n" + k + ": go\nlabel." + k + ": Learn again\n";
        o += "help." + k + ": Forgets what was learned of this quad. Do it after changing its camera, flight controller or GPS.\n";
        o += "confirm." + k + ": Forget what was learned of this quad? It is learned again on its next flight: half a minute to a minute of flying and turning before AR is shown.\n";
    }
    for (const OwnItem& i : kOwn) if (i.fine) own_text(i);
}

// What a mod wrote, on one line of this page: none of the marks that part its lists.
static std::string word(std::string s) {
    for (char& c : s) if (c == '|' || c == '=' || c == '\n' || c == '\r') c = '/';
    return s;
}

const armod::Manifest::Setting* ArSettings::game_option(const std::string& key, std::string* mod, std::shared_ptr<const armod::Library>* held) const {
    if (key.rfind("game.", 0) != 0 || !mods) return nullptr;
    const size_t dot = key.find('.', 5);
    if (dot == std::string::npos) return nullptr;
    auto all = mods();
    const armod::Mod* m = all ? all->find(key.substr(5, dot - 5)) : nullptr;
    if (!m || !m->ok() || !m->pkg) return nullptr;
    const armod::Manifest::Setting* o = m->pkg->m.setting(key.substr(dot + 1));
    if (!o || o->kind == armod::Manifest::Setting::kPage) return nullptr;
    *mod = m->id;
    *held = std::move(all);   // (the option is in it)
    return o;
}

// A group for each game that has options of its own, as its mod has them: the ones that came with the
// goggles first, in the panel's order, then the pilot's.
void ArSettings::games_text(std::string* out) const {
    const auto all = mods ? mods() : nullptr;
    if (!all) return;
    using Kind = armod::Manifest::Setting;
    std::string& o = *out;
    const std::string on = game_on ? game_on() : std::string();
    std::vector<const armod::Mod*> order;
    for (int slot = 0; slot <= (int)ar::GameId::kMod; slot++)
        if (const armod::Mod* m = all->slot(slot)) order.push_back(m);
    for (const armod::Mod* m : all->installed()) order.push_back(m);
    for (const armod::Mod* m : order) {
        if (!m->ok() || !m->pkg || !m->game()) continue;
        const auto& list = m->pkg->m.settings;
        if (std::none_of(list.begin(), list.end(), [](const Kind& s) { return s.kind != Kind::kPage; })) continue;
        const std::string g = "game." + m->id;
        o += "group." + g + ": " + word(m->name) + "\npart." + g + ": Each game\n";
        if (m->id == on) o += "badge." + g + ": On now\n";
        if (m->slot < 0) o += "about." + g + ": A mod put on these goggles" + (m->pkg->m.author.empty() ? "" : ", by " + word(m->pkg->m.author)) + ".\n";
        for (const Kind& s : list) {
            if (s.kind == Kind::kPage) continue;
            const std::string k = g + "." + s.id;
            const int now = options_.get(m->id, s);
            auto says = [&](int v) { return s.kind == Kind::kSwitch ? std::string(v ? "on" : "off") : std::to_string(v); };
            o += "item." + k + ": " + g + " " + s.kind_name() + "\n" + k + ": " + says(now) + "\ndefault." + k + ": " + says(s.def) + "\n";
            o += "label." + k + ": " + word(s.name) + "\n";
            if (!s.help.empty()) o += "help." + k + ": " + s.help + "\n";
            if (const Kind* by = s.when.empty() ? nullptr : m->pkg->m.setting(s.when)) {   // of use only while another is one of these
                o += "shown." + k + ": " + g + "." + by->id + "=";
                for (size_t i = 0; i < s.when_is.size(); i++) o += (i ? "," : "") + (by->kind == Kind::kSwitch ? std::string(s.when_is[i] ? "on" : "off") : std::to_string(s.when_is[i]));
                o += "\n";
            }
            if (s.kind == Kind::kChoice) {
                o += "choices." + k + ": ";
                for (size_t i = 0; i < s.choices.size(); i++) o += (i ? "|" : "") + std::to_string(i) + "=" + word(s.choices[i]);
                o += "\n";
            } else if (s.kind == Kind::kNumber) {
                // (a 0 that is a word: chosen from a list, the numbers after it)
                const bool zero = !s.zero.empty() && s.from == 0;
                range_line(k, { zero ? s.step : s.from, s.to, s.step }, &o);
                if (!s.unit.empty()) o += "unit." + k + ": " + word(s.unit) + "\n";
                if (zero) o += "special." + k + ": 0=" + word(s.zero) + "\ncustom." + k + ": " + std::to_string(now ? now : s.step) + "=Set the number\n";
            }
        }
    }
}

std::string ArSettings::text() {
    if (settle) settle();
    const std::vector<Quad> all = quads();
    const Quad now = linked ? linked() : Quad{};
    std::string o;
    auto items = [&](const char* group) {
        for (const Item& i : kItems) {
            if (std::string(group) != i.group) continue;
            const std::string k = i.key();
            const char* kind = i.flag ? "switch" : i.choices ? "choice" : "number";
            o += "item." + k + ": " + group + " " + kind + "\n";
            if (i.flag) o += k + ": " + (settings_.get(*i.flag) ? "on" : "off") + "\ndefault." + k + ": " + (i.flag->def ? "on" : "off") + "\n";
            else o += k + ": " + std::to_string(settings_.get(*i.number)) + "\ndefault." + k + ": " + std::to_string(i.number->def) + "\n";
            o += "label." + k + ": " + i.label + "\nhelp." + k + ": " + i.help + "\n";
            if (i.unit) o += "unit." + k + ": " + i.unit + "\n";
            if (i.range.step) range_line(k, i.range, &o);
            if (i.special) o += "special." + k + ": " + i.special + "\n";
            if (i.custom) o += "custom." + k + ": " + i.custom + "\n";
            if (i.choices) o += "choices." + k + ": " + i.choices + "\n";
            if (i.restart) o += "when." + k + ": restart\n";
        }
    };
    // AR's own, whatever the game; then each game's; then the quads, and what is left to those who know.
    o += "group.games: Where the games play\npart.games: AR engine\n";
    o += "about.games: For every game. A game reads these and cannot change them: the room, the Play Area and the ceiling are yours.\n";
    items("games");
    o += "group.look: Look\npart.look: AR engine\n";
    items("look");
    o += "group.sound: Sound\npart.sound: AR engine\n";
    items("sound");
    games_text(&o);
    o += "group.quads: Quads\npart.quads: Quads and tuning\n";
    o += all.empty() ? "about.quads: No quad has been flown with AR yet. What the goggles learn of one, and its own settings, are shown here once it has been linked.\n"
                     : "about.quads: What the goggles learned of each air unit from flying it, and settings kept for that one alone. A change made while it is armed waits until it is disarmed.\n";
    items("quads");
    for (const Quad& q : all) {
        quad_text(q, q.id == now.id, all.front().id, &o);
        o += "part.quad." + q.id + ": Quads and tuning\n";
    }
    o += "group.advanced: Advanced\npart.advanced: Quads and tuning\nabout.advanced: How the goggles keep track of the quad. The defaults are what AR was flown with; change one at a time.\n";
    items("advanced");
    return o;
}

ArSettings::Check ArSettings::check(const std::string& key, const std::string& value, std::string& error) {
    const bool def = value == "default";
    int v = 0;
    bool ok = false;
    std::string id, what;
    std::shared_ptr<const armod::Library> held;
    if (const armod::Manifest::Setting* o = game_option(key, &id, &held)) {
        // A game's own: one of its values. Not in the air, where the game would start over under the pilot.
        const std::string why = busy ? busy() : std::string();
        if (!why.empty()) { error = why; return Check::Bad; }
        if (o->kind == armod::Manifest::Setting::kSwitch) ok = def || value == "on" || value == "off";
        else ok = def || (whole(value, &v) && o->takes(v));
    } else if (key.rfind("game.", 0) == 0) {
        error = "that game, or that option of it, is not on these goggles";
        return Check::Bad;
    } else if (const Item* i = item_of(key)) {
        if (i->flag) ok = def || value == "on" || value == "off";
        else ok = def || lists(i->choices, value) || lists(i->special, value) || (whole(value, &v) && in(i->range, v));
    } else if (quad_key(key, &id, &what) && (what == "lens" || what == "gps" || what == "learn" || own_item(what))) {
        const std::vector<Quad> all = quads();
        if (std::none_of(all.begin(), all.end(), [&](const Quad& q) { return q.id == id; })) { error = "that quad is not known here"; return Check::Bad; }
        if (what == "learn") ok = value == "go";
        else if (what == "lens") ok = def || value == "auto" || (whole(value, &v) && in(kLens, v));
        else if (const OwnItem* i = own_item(what)) ok = own_takes(*i, value, &v);
        else ok = def || value == "m10" || value == "m8" || (whole(value, &v) && in(kDelay, v));
    } else return Check::NotMine;
    if (!ok) error = key + " does not take " + value;
    return ok ? Check::Ok : Check::Bad;
}

std::string ArSettings::done() {
    if (games_changed_) options_.flush();
    games_changed_ = false;
    return "";
}

bool ArSettings::take(const std::string& key, const std::string& value) {
    changed_ = true;
    {
        std::string mod;
        std::shared_ptr<const armod::Library> held;
        if (const armod::Manifest::Setting* o = game_option(key, &mod, &held)) {
            if (busy && !busy().empty()) return false;
            const int v = value == "default" ? o->def : o->kind == armod::Manifest::Setting::kSwitch ? value == "on" : std::atoi(value.c_str());
            const bool kept = options_.set(mod, *o, v);
            games_changed_ |= kept;
            return kept;
        }
    }
    if (const Item* i = item_of(key)) {
        if (value == "default") { if (i->flag) settings_.remove(*i->flag); else settings_.remove(*i->number); }
        else if (i->flag) settings_.set(*i->flag, value == "on");
        else settings_.set(*i->number, std::atoi(value.c_str()));
        return true;
    }
    std::string id, what;
    if (!quad_key(key, &id, &what)) return false;
    if (settle) settle();
    const std::string path = dir() + "/" + id;
    quads_changed_.insert(id);
    if (what == "learn") return unlink((path + ".txt").c_str()) == 0 || errno == ENOENT;
    mkdir(dir().c_str(), 0755);
    return ar::change_own(path + ".own", [&](QuadOwn& o) {
        if (what == "lens") { o.lens_deg = value == "default" || value == "auto" ? 0 : std::atoi(value.c_str()); return; }
        if (const OwnItem* i = own_item(what)) {
            int v = QuadOwn::kNone;
            if (own_takes(*i, value, &v)) o.*i->at = i->at == &QuadOwn::fc_ms && v == kFcMs ? QuadOwn::kNone : v;
            return;
        }
        o.gps = value == "default" || value == "m10" ? QuadOwn::kM10 : value == "m8" ? QuadOwn::kM8 : QuadOwn::kCustom;
        o.gps_ms = o.gps == QuadOwn::kCustom ? std::atoi(value.c_str()) : 0;
    });
}

bool ArSettings::changed(std::set<std::string>* quads) {
    const bool c = changed_;
    changed_ = false;
    quads->clear();
    quads->swap(quads_changed_);
    return c;
}
