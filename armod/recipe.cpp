#include "armod/recipe.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "third_party/nlohmann/json.hpp"

namespace armod {
namespace {

using nlohmann::json;
using sound::Layer;
using sound::Recipe;
using sound::Slide;

std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%g", v);
    return b;
}

struct Keys {
    const json& o;
    std::string where, why;
    size_t seen = 0;
    bool ok = true;
    void bad(const std::string& s) { if (ok) { ok = false; why = where + s; } }
    const json* get(const char* k) {
        const auto it = o.find(k);
        if (it == o.end()) return nullptr;
        seen++;
        return &*it;
    }
    bool in(const json& v, const char* k, double lo, double hi, float* out) {
        if (!v.is_number() || !(v.get<double>() >= lo && v.get<double>() <= hi)) {
            bad(std::string("\"") + k + "\" is " + num(lo) + " to " + num(hi) + (v.is_number() ? ", not " + num(v.get<double>()) : ", a number"));
            return false;
        }
        *out = (float)v.get<double>();
        return true;
    }
    void number(const char* k, double lo, double hi, float* out) {
        if (const json* v = get(k)) in(*v, k, lo, hi, out);
    }
    void slide(const char* k, double lo, double hi, Slide* out) {
        const json* v = get(k);
        if (!v) return;
        if (!v->is_array()) { if (in(*v, k, lo, hi, &out->from)) out->to = out->from; return; }
        if (v->size() != 2) return bad(std::string("\"") + k + "\" is a number, or two: [from, to]");
        in((*v)[0], k, lo, hi, &out->from);
        in((*v)[1], k, lo, hi, &out->to);
    }
    void flag(const char* k, bool* out) {
        if (const json* v = get(k)) { if (v->is_boolean()) *out = v->get<bool>(); else bad(std::string("\"") + k + "\" is true or false"); }
    }
    // One of some words, by its number.
    void word(const char* k, std::initializer_list<const char*> all, int* out) {
        const json* v = get(k);
        if (!v) return;
        int i = 0;
        std::string says;
        for (const char* a : all) {
            if (v->is_string() && v->get<std::string>() == a) { *out = i; return; }
            says += std::string(i++ ? ", \"" : "\"") + a + "\"";
        }
        bad(std::string("\"") + k + "\" is one of " + says);
    }
    void all_read(std::initializer_list<const char*> known) {
        if (!ok || seen == o.size()) return;
        for (auto it = o.begin(); it != o.end(); ++it) {
            bool have = false;
            std::string says;
            for (const char* k : known) { have = have || it.key() == k; says += std::string(says.empty() ? "" : ", ") + k; }
            if (!have) return bad("there is no \"" + it.key() + "\". There is: " + says);
        }
    }
};

}  // namespace

bool read_recipe(const json& j, Recipe* out, std::string* why) {
    const auto fail = [&](const std::string& s) { if (why) *why = s; return false; };
    if (!j.is_object()) return fail("a sound is one { ... } with \"layers\" in it");
    Recipe r;
    Keys k{ j, "", "" };
    k.number("volume", 0, 1, &r.volume);
    k.number("room", 0, 1, &r.room);
    k.number("room_seconds", 0.1, 5, &r.room_seconds);
    k.number("room_tone", 300, 16000, &r.room_tone);
    k.number("echo", 0, 0.8, &r.echo);
    k.number("echo_seconds", 0.02, 1, &r.echo_seconds);
    k.number("punch", 0, 1, &r.punch);
    k.number("seconds", 0.02, Recipe::kMostSeconds, &r.seconds);
    k.flag("loop", &r.loop);
    const json* layers = k.get("layers");
    if (!layers || !layers->is_array() || layers->empty() || layers->size() > (size_t)Recipe::kMostLayers)
        k.bad("\"layers\" is a list of 1 to " + std::to_string(Recipe::kMostLayers) + " layers");
    k.all_read({ "layers", "volume", "room", "room_seconds", "room_tone", "echo", "echo_seconds", "punch", "seconds", "loop" });
    if (!k.ok) return fail(k.why);
    for (size_t i = 0; i < layers->size(); i++) {
        const json& e = (*layers)[i];
        const std::string where = "layer " + std::to_string(i + 1) + ": ";
        if (!e.is_object()) return fail(where + "it is one { ... }");
        Layer l;
        Keys q{ e, where, "" };
        int wave = l.wave, filter = Layer::kNone;
        q.word("wave", { "sine", "triangle", "saw", "square", "noise", "bell", "glass" }, &wave);
        l.wave = (Layer::Wave)wave;
        q.number("at", 0, Recipe::kMostSeconds, &l.at);
        q.number("attack", 0, Recipe::kMostSeconds, &l.attack);
        q.number("hold", 0, Recipe::kMostSeconds, &l.hold);
        q.number("decay", 0.005, Recipe::kMostSeconds, &l.decay);
        q.flag("swell", &l.swell);
        q.slide("hz", 16, 16000, &l.hz);
        q.number("glide", 0, Recipe::kMostSeconds, &l.glide);
        if (const json* n = q.get("notes")) {
            if (!n->is_array() || n->empty() || n->size() > (size_t)Layer::kMostNotes) q.bad("\"notes\" is a list of 1 to 6 numbers: semitones from \"hz\"");
            else for (const json& v : *n) if (!q.in(v, "notes", -48, 48, &l.notes[l.n_notes++])) break;
        }
        float voices = 1;
        q.number("voices", 1, Layer::kMostVoices, &voices);
        l.voices = (int)voices;
        q.number("detune", 0, 100, &l.detune);
        q.number("width", 0, 1, &l.width);
        q.number("level", 0, 1, &l.level);
        q.number("pan", -1, 1, &l.pan);
        q.word("filter", { "none", "low", "high", "band" }, &filter);
        l.filter = (Layer::Filter)filter;
        q.slide("cutoff", 20, 18000, &l.cutoff);
        q.number("sweep", 0, Recipe::kMostSeconds, &l.sweep);
        q.number("q", 0.5, 12, &l.q);
        q.number("drive", 0, 1, &l.drive);
        q.number("fm", 0, 12, &l.fm);
        q.number("fm_ratio", 0.1, 16, &l.fm_ratio);
        q.number("fm_decay", 0, Recipe::kMostSeconds, &l.fm_decay);
        q.number("vibrato", 0, 12, &l.vibrato);
        q.number("vibrato_hz", 0.1, 40, &l.vibrato_hz);
        q.number("tremolo", 0, 1, &l.tremolo);
        q.number("tremolo_hz", 0.1, 60, &l.tremolo_hz);
        q.all_read({ "wave", "at", "attack", "hold", "decay", "swell", "hz", "glide", "notes", "voices", "detune", "width", "level", "pan", "filter", "cutoff",
                     "sweep", "q", "drive", "fm", "fm_ratio", "fm_decay", "vibrato", "vibrato_hz", "tremolo", "tremolo_hz" });
        if (!q.ok) return fail(q.why);
        if (l.at + l.length() > Recipe::kMostSeconds) return fail(where + "it ends after " + num(l.at + l.length()) + " s; " + num(Recipe::kMostSeconds) + " is the most");
        r.layers.push_back(l);
    }
    *out = std::move(r);
    return true;
}

}  // namespace armod
