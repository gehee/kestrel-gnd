#include "armod/package.hpp"

#include <cctype>
#include <cmath>
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <exception>

#include "armod/devices.hpp"
#include "armod/mod_kinds.hpp"
#include "armod/recipe.hpp"
#include "base/sound_cmd.hpp"
#include "armod/sha256.hpp"
#include "third_party/nlohmann/json.hpp"

namespace armod {

namespace {

using nlohmann::json;

bool fail(std::string* why, const std::string& s) {
    if (why) *why = s;
    return false;
}

bool id_ok(const std::string& s) {
    if (s.size() < 2 || s.size() > 32 || s.front() == '-' || s.back() == '-') return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

// A setting's: settings.<id> in a script, so '_' between its words ('-' is taken as it was, and said to be awkward).
bool setting_id_ok(const std::string& s) {
    if (s.size() < 2 || s.size() > 16 || !(s[0] >= 'a' && s[0] <= 'z') || s == "defaults") return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return s.back() != '-';
}

// Text the HUD can draw: what its font has, and no line breaks.
bool plain(const std::string& s) {
    for (unsigned char c : s)
        if (c < 0x20 || c == 0x7F) return false;
    return true;
}

bool version_ok(const std::string& s) {
    int a, b, c;
    char end;
    return std::sscanf(s.c_str(), "%d.%d.%d%c", &a, &b, &c, &end) == 3 && a >= 0 && b >= 0 && c >= 0 && s.size() <= 16;
}

struct Reader {
    const json& j;
    std::string* why;
    bool ok = true;
    bool bad(const std::string& s) {
        if (ok && why) *why = "mod.json: " + s;
        return ok = false;
    }
    bool text(const json& o, const char* key, std::string* out, bool needed, size_t most, const char* where = "") {
        if (!ok) return false;
        const auto it = o.find(key);
        if (it == o.end()) return needed ? bad(std::string("\"") + where + key + "\" is missing") : true;
        if (!it->is_string()) return bad(std::string("\"") + where + key + "\" must be text in quotes");
        *out = it->get<std::string>();
        if (out->size() > most) return bad(std::string("\"") + where + key + "\" is over " + std::to_string(most) + " characters");
        if (!plain(*out)) return bad(std::string("\"") + where + key + "\" has a line break or a control character in it");
        return true;
    }
    bool list(const json& o, const char* key, std::vector<std::string>* out, bool needed, size_t most_n, size_t most) {
        if (!ok) return false;
        const auto it = o.find(key);
        if (it == o.end()) return needed ? bad(std::string("\"") + key + "\" is missing") : true;
        if (!it->is_array()) return bad(std::string("\"") + key + "\" must be a list: [\"...\", \"...\"]");
        if (it->size() > most_n) return bad(std::string("\"") + key + "\" has over " + std::to_string(most_n) + " entries");
        for (const json& e : *it) {
            if (!e.is_string()) return bad(std::string("every entry of \"") + key + "\" must be text in quotes");
            const std::string s = e.get<std::string>();
            if (s.size() > most || !plain(s)) return bad(std::string("an entry of \"") + key + "\" is over " + std::to_string(most) + " characters, or has a line break");
            out->push_back(s);
        }
        return true;
    }
};

bool one_of(const std::string& s, std::initializer_list<const char*> all) {
    for (const char* a : all)
        if (s == a) return true;
    return false;
}

// The keys of every kind of mod, and an AR game's own.
const char* const kSharedKeys[] = { "format", "kind", "id", "name", "version", "author", "licence", "license", "devices", "settings", "signature",
                                    "description", "homepage", "repository" };
const char* const kGameKeys[] = { "engine", "api", "plays", "uses", "play_area", "card", "ready", "how", "best", "load", "content" };

// "kind" as a word: a-z, 0-9 and - .
bool kind_word_ok(const std::string& s) {
    if (s.size() < 2 || s.size() > 16) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

}  // namespace

std::string Package::mark() const {
    uint32_t c = 0;
    std::map<std::string, uint32_t> all = left;
    for (const auto& [name, text] : files) all[name] = crc32((const uint8_t*)text.data(), text.size());
    for (const auto& [name, crc] : all) {
        c = crc32((const uint8_t*)name.data(), name.size()) ^ (c << 1 | c >> 31);
        c = crc ^ (c << 1 | c >> 31);
    }
    char s[12];
    std::snprintf(s, sizeof(s), "%08x", c);
    return s;
}

bool Manifest::Setting::takes(int v) const {
    switch (kind) {
    case kChoice: return v >= 0 && v < (int)choices.size();
    case kSwitch: return v == 0 || v == 1;
    case kNumber: return v >= from && v <= to && (v - from) % step == 0;
    default:      return false;
    }
}
int Manifest::Setting::nearest(int v) const {
    switch (kind) {
    case kChoice: return std::min(std::max(v, 0), (int)choices.size() - 1);
    case kSwitch: return v != 0;
    case kNumber: {
        const int in = std::min(std::max(v, from), to);
        return std::min(to, from + (in - from + step / 2) / step * step);
    }
    default:      return 0;
    }
}
int Manifest::Setting::stepped(int v, int dir, bool round) const {
    if (kind == kPage) return v;
    const int lo = kind == kNumber ? from : 0, hi = kind == kNumber ? to : kind == kSwitch ? 1 : (int)choices.size() - 1;
    const int by = kind == kNumber ? step : 1, to_ = nearest(v) + (dir < 0 ? -by : by);
    if (to_ > hi) return round ? lo : hi;
    if (to_ < lo) return round ? hi : lo;
    return to_;
}
std::string Manifest::Setting::says(int v) const {
    switch (kind) {
    case kChoice: return takes(v) ? choices[(size_t)v] : std::string();
    case kSwitch: return v ? "ON" : "OFF";
    case kNumber: return v == 0 && !zero.empty() ? zero : std::to_string(v) + (unit.empty() ? "" : unit == "%" ? " %" : " " + unit);
    default:      return std::string();
    }
}
const char* Manifest::Setting::kind_name() const { return kind == kSwitch ? "switch" : kind == kNumber ? "number" : kind == kPage ? "page" : "choice"; }
const Manifest::Setting* Manifest::setting(const std::string& id) const {
    for (const Setting& s : settings)
        if (s.id == id) return &s;
    return nullptr;
}

const ContentMap* Manifest::map(const std::string& id) const {
    for (const ContentMap& c : content)
        if (c.id == id) return &c;
    return nullptr;
}

bool Manifest::plays_by(const char* what) const { return std::find(plays.begin(), plays.end(), what) != plays.end(); }
bool Manifest::wants(const char* feature) const { return std::find(uses.begin(), uses.end(), feature) != uses.end(); }

bool read_manifest(const std::string& text, Manifest* m, std::vector<std::string>* notes, std::string* why) {
    json j;
    try {
        j = json::parse(text);
    } catch (const std::exception& e) {
        // ("[json.exception.parse_error.101] parse error at line 3, column 5: ...": from "line" on. Not every
        // one is a parse_error: a number too large to be one, "1e999", is an out_of_range, with no line)
        const std::string w = e.what();
        size_t at = w.find("line ");
        if (at == std::string::npos && (at = w.find("] ")) != std::string::npos) at += 2;
        return fail(why, "mod.json is not JSON: " + (at == std::string::npos ? w : w.substr(at)));
    }
    if (!j.is_object()) return fail(why, "mod.json must be one { ... }");
    *m = Manifest();
    Reader r{ j, why };

    if (j.contains("format")) {
        if (!j["format"].is_number_integer()) return r.bad("\"format\" must be the number 1");
        m->format = j["format"].get<int>();
    } else return r.bad("\"format\" is missing: write \"format\": 1");
    if (m->format != 1) return r.bad("\"format\" " + std::to_string(m->format) + " is newer than these goggles know: NEEDS A NEWER fpvOS");
    // Its kind: what is read after what every mod has. One with none is an AR game, as the first mods were.
    const ModKind* kind = &kModKinds[0];
    if (j.contains("kind")) {
        std::string word;
        r.text(j, "kind", &word, false, 16);
        if (r.ok && !kind_word_ok(word)) return r.bad("\"kind\" must be a word like \"ar-game\"");
        kind = mod_kind(word);
        m->kind = kind ? kind->id : word;
        if (notes && kind && word != kind->id) notes->push_back("mod.json: \"kind\": \"" + word + "\" is the older word: write \"" + kind->id + "\"");
    } else if (notes) notes->push_back("mod.json: \"kind\" is missing, and it is taken as an AR game: write \"kind\": \"ar-game\"");
    const bool read_here = kind && kind->here;
    r.text(j, "id", &m->id, true, 32);
    if (r.ok && !id_ok(m->id)) return r.bad("\"id\" must be 2 to 32 of a-z 0-9 and -, like \"popup-gates\"");
    r.text(j, "name", &m->name, true, 24);
    if (r.ok && m->name.empty()) return r.bad("\"name\" is empty");
    r.text(j, "version", &m->version, true, 16);
    if (r.ok && !version_ok(m->version)) return r.bad("\"version\" must be three numbers, like \"1.0.0\"");
    r.text(j, "author", &m->author, false, 48);
    r.text(j, j.contains("licence") ? "licence" : "license", &m->licence, false, 48);
    r.list(j, "devices", &m->devices, true, 32, 40);
    if (r.ok && m->devices.empty()) return r.bad("\"devices\" is empty: list where it runs, like [\"soc:rk3568\"]");
    for (const std::string& d : m->devices) {
        if (!r.ok || !read_here) break;   // (a kind from a later fpvOS may name receivers this one does not know)
        const bool known = d.compare(0, 4, "soc:") == 0 ? soc_known(d.substr(4)) : device_named(d) != nullptr;
        if (known) continue;
        std::string all;
        for (const Device& k : kDevices) all += std::string(all.empty() ? "" : ", ") + k.id;
        return r.bad("\"devices\" has \"" + d + "\", which is no receiver we know. The names: " + all + "; or soc:rk3568, soc:ar9311");
    }
    if (!r.ok) return false;
    if (!read_here) {
        // What this fpvOS has no reader for: what is shared is enough to list it and say why it is not used.
        // A theme runs no code, whatever fpvOS reads it.
        if (kind && !std::strcmp(kind->id, kTheme) && j.contains("engine")) return r.bad("\"engine\" is an AR game's: a theme runs no code");
        m->engine.clear();
        m->plays.clear();
        return true;
    }
    r.text(j, "engine", &m->engine, true, 16);
    if (r.ok && !one_of(m->engine, { "luau", "program" })) return r.bad("\"engine\" \"" + m->engine + "\": write \"luau\" (its rules are main.luau) or \"program\" (its own built code)");
    r.text(j, "api", &m->api, true, 8);
    if (r.ok) {
        int a, b;
        char end;
        if (std::sscanf(m->api.c_str(), "%d.%d%c", &a, &b, &end) != 2 || a < 0 || b < 0) return r.bad(std::string("\"api\" must be two numbers, like \"") + kApiText + "\"");
    }
    r.list(j, "plays", &m->plays, false, 4, 16);
    for (const std::string& p : m->plays)
        if (r.ok && !one_of(p, { "gps", "vision", "indoor" })) return r.bad("\"plays\" has \"" + p + "\": it can have \"gps\", \"vision\", \"indoor\"");
    if (r.ok && m->plays.empty()) m->plays.push_back("gps");
    r.list(j, "uses", &m->uses, false, 16, 24);
    r.text(j, "play_area", &m->play_area, false, 16);
    if (r.ok && !one_of(m->play_area, { "optional", "required", "none" })) return r.bad("\"play_area\" must be \"optional\", \"required\" or \"none\"");
    if (r.ok && j.contains("card")) {
        if (!j["card"].is_object()) return r.bad("\"card\" must be { \"help\": \"...\" }");
        r.text(j["card"], "help", &m->help, false, 400, "card.");
    }
    r.text(j, "ready", &m->ready, false, 95);
    r.list(j, "how", &m->how, false, 6, 95);
    if (r.ok && j.contains("best")) {
        const json& b = j["best"];
        if (!b.is_object()) return r.bad("\"best\" must be { \"unit\": \"POINTS\" }");
        r.text(b, "kind", &m->best.kind, false, 8, "best.");
        if (r.ok && !one_of(m->best.kind, { "number", "time" })) return r.bad("\"best.kind\" must be \"number\" or \"time\"");
        r.text(b, "unit", &m->best.unit, false, 12, "best.");
        r.text(b, "one", &m->best.one, false, 12, "best.");
        if (b.contains("higher_is_better")) {
            if (!b["higher_is_better"].is_boolean()) return r.bad("\"best.higher_is_better\" must be true or false");
            m->best.higher = b["higher_is_better"].get<bool>();
        } else m->best.higher = m->best.kind != "time";
    }
    if (r.ok && j.contains("settings")) {
        const json& s = j["settings"];
        using S = Manifest::Setting;
        if (!s.is_array() || s.size() > (size_t)S::kMost) return r.bad("\"settings\" must be a list of at most " + std::to_string(S::kMost));
        for (const json& e : s) {
            if (!e.is_object()) return r.bad("each of \"settings\" must be { \"id\": ..., \"name\": ..., \"choices\": [...] }");
            S st;
            r.text(e, "id", &st.id, true, 16, "settings.");
            if (r.ok && !setting_id_ok(st.id)) return r.bad("a setting's \"id\" must be 2 to 16 of a-z 0-9 and _, a letter first");
            if (r.ok && notes && st.id.find('-') != std::string::npos)
                notes->push_back("setting \"" + st.id + "\": with a - in its id a script must write settings[\"" + st.id + "\"]; use _ instead");
            const std::string of = "setting \"" + st.id + "\"";
            // (what the Reader says of a key names the key alone: which setting it is in goes before it)
            auto here = [&] {
                if (!r.ok && why && !st.id.empty() && why->compare(0, 10 + of.size(), "mod.json: " + of) != 0) why->insert(10, of + ": ");
                return r.ok;
            };
            if (r.ok && m->setting(st.id)) return r.bad(of + " is there twice");
            r.text(e, "name", &st.name, true, 20, "settings.");
            r.text(e, "help", &st.help, false, 120, "settings.");
            std::string kind = e.contains("choices") ? "choice" : "";
            r.text(e, "kind", &kind, false, 8, "settings.");
            if (!here()) return false;
            if (kind == "choice") st.kind = S::kChoice;
            else if (kind == "switch") st.kind = S::kSwitch;
            else if (kind == "number") st.kind = S::kNumber;
            else if (kind == "page") st.kind = S::kPage;
            else return r.bad(of + ": \"kind\" must be \"choice\" (with \"choices\"), \"switch\" or \"number\" (with \"from\", \"to\")");
            auto whole = [&](const char* key, int* out, bool needed) {
                if (!e.contains(key)) return needed ? r.bad(of + ": \"" + key + "\" is missing") : true;
                if (!e[key].is_number_integer()) return r.bad(of + ": \"" + key + "\" must be a whole number");
                const long long v = e[key].get<long long>();
                if (v < -9999 || v > 9999) return r.bad(of + ": \"" + key + "\" must be from -9999 to 9999");
                *out = (int)v;
                return true;
            };
            if (st.kind == S::kChoice) {
                r.list(e, "choices", &st.choices, true, S::kMostChoices, 12);
                if (!here()) return false;
                if (r.ok && st.choices.size() < 2) return r.bad(of + " needs at least two \"choices\"");
                if (r.ok && e.contains("default") && !e["default"].is_number_integer()) return r.bad(of + ": \"default\" must be the number of a choice, from 0");
                if (!whole("default", &st.def, false)) return false;
                if (r.ok && !st.takes(st.def)) return r.bad(of + ": \"default\" is not one of its choices");
            } else if (st.kind == S::kSwitch) {
                if (e.contains("default")) {
                    if (!e["default"].is_boolean()) return r.bad(of + ": a switch's \"default\" must be true or false");
                    st.def = e["default"].get<bool>();
                }
            } else if (st.kind == S::kNumber) {
                if (!whole("from", &st.from, true) || !whole("to", &st.to, true) || !whole("step", &st.step, false)) return false;
                if (st.to <= st.from) return r.bad(of + ": \"to\" must be more than \"from\"");
                if (st.step < 1 || (st.to - st.from) % st.step) return r.bad(of + ": \"step\" must be 1 or more, and go from \"from\" to \"to\" exactly");
                if ((st.to - st.from) / st.step > 1000) return r.bad(of + " has over 1000 steps");
                st.def = st.from;
                if (!whole("default", &st.def, false)) return false;
                if (!st.takes(st.def)) return r.bad(of + ": \"default\" is not one of its numbers");
                r.text(e, "unit", &st.unit, false, 6, "settings.");
                r.text(e, "zero", &st.zero, false, 16, "settings.");
                if (r.ok && !st.zero.empty() && !st.takes(0)) return r.bad(of + ": \"zero\" is the word for 0, which is not one of its numbers");
            }
            if (!here()) return false;
            if (r.ok && e.contains("difficulty")) {
                if (!e["difficulty"].is_boolean()) return r.bad(of + ": \"difficulty\" must be true or false");
                st.difficulty = e["difficulty"].get<bool>() && st.kind != S::kPage;
            }
            if (r.ok && e.contains("when")) {
                // One option before this one, that is itself always shown, and the values it is shown for.
                const json& w = e["when"];
                if (!w.is_object() || w.size() != 1 || !w.begin().value().is_array() || w.begin().value().empty() || w.begin().value().size() > (size_t)S::kMostChoices)
                    return r.bad(of + ": \"when\" must be { \"another setting\": [its values] }");
                const S* on = m->setting(w.begin().key());
                if (!on) return r.bad(of + ": \"when\" names \"" + w.begin().key().substr(0, 16) + "\", which is not a setting before it");
                if (on->kind != S::kChoice && on->kind != S::kSwitch) return r.bad(of + ": \"when\" can only go by a choice or a switch");
                if (!on->when.empty()) return r.bad(of + ": \"when\" goes by \"" + on->id + "\", which has a \"when\" of its own");
                for (const json& v : w.begin().value()) {
                    int is = -1;
                    if (on->kind == S::kSwitch && v.is_boolean()) is = v.get<bool>();
                    else if (on->kind == S::kChoice && v.is_number_integer() && v.get<long long>() >= 0 && v.get<long long>() < S::kMostChoices) is = v.get<int>();
                    if (is < 0 || !on->takes(is)) return r.bad(of + ": \"when\" has a value that \"" + on->id + "\" does not");
                    st.when_is.push_back(is);
                }
                st.when = on->id;
            }
            if (r.ok && st.kind != S::kChoice && e.contains("choices")) return r.bad(of + ": only a \"choice\" has \"choices\"");
            if (r.ok && notes) {
                static const char* const kKeys[] = { "id", "name", "help", "kind", "choices", "default", "from", "to", "step", "unit", "zero", "difficulty", "when" };
                for (auto it = e.begin(); it != e.end(); ++it) {
                    bool known = false;
                    for (const char* k : kKeys) known = known || it.key() == k;
                    if (!known) notes->push_back(of + ": \"" + it.key() + "\" is not known, and is left out");
                }
            }
            if (r.ok) m->settings.push_back(st);
        }
    }
    if (!r.ok) return false;
    if (j.contains("content")) {
        m->content_text = j["content"].dump(-1, ' ', true, json::error_handler_t::replace);
        read_content(m->content_text, &m->content, notes);
    }
    if (notes)
        for (auto it = j.begin(); it != j.end(); ++it) {
            bool known = false;
            for (const char* k : kSharedKeys) known = known || it.key() == k;
            for (const char* k : kGameKeys) known = known || it.key() == k;
            if (!known) notes->push_back("mod.json: \"" + it.key() + "\" is not a key the goggles read (ignored)");
        }
    return true;
}

const std::string* Package::program_here() const {
    if (std::strcmp(this_device().id, "pc")) return program_for(this_device().soc);
    for (const auto& f : files)
        if (f.first.compare(0, 4, "bin/") == 0) return &f.second;
    return nullptr;
}

std::string kind_refusal(const Manifest& m) {
    const ModKind* k = mod_kind(m.kind);
    if (k && k->here) return std::string();
    if (k) return std::string("this is ") + k->one + ": this fpvOS does not take " + (std::strcmp(k->id, kTheme) ? "that kind of mod" : "themes") + " yet";
    std::string known;
    for (const ModKind& e : kModKinds)
        if (e.here) known += std::string(known.empty() ? "" : ", ") + e.id;
    return "this is a mod of the kind \"" + m.kind + "\", which this fpvOS does not know (it knows: " + known + "): it may need a newer fpvOS";
}

std::vector<std::string> reserved_problems(const std::string& text) {
    std::vector<std::string> out;
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object()) return out;
    if (j.contains("page")) {
        const std::string p = j["page"].is_string() ? j["page"].get<std::string>() : "";
        std::string bad;
        if (p.size() < 11 || p.compare(0, 5, "page/") != 0 || p.compare(p.size() - 5, 5, ".html") != 0 || !safe_name(p, &bad)) out.push_back("\"page\" is an .html file in the mod's page folder, like \"page/index.html\"");
    }
    return out;
}

bool runs_here(const Manifest& m, std::string* why) {
    const ModKind* k = mod_kind(m.kind);
    if (!k) return fail(why, "NEEDS A NEWER fpvOS");
    if (!k->here) return fail(why, k->later);
    int a = 0, b = 0;
    std::sscanf(m.api.c_str(), "%d.%d", &a, &b);
    if (a > kApiMajor || (a == kApiMajor && b > kApiMinor) || (a == 1 && b > kApiOldMinor) ||
        (a == 2 && m.engine != "luau")) return fail(why, "NEEDS A NEWER fpvOS");
    for (const std::string& u : m.uses) {
        bool have = false;
        for (const char* f : kFeatures) have = have || u == f;
        if (!have) return fail(why, "NEEDS A NEWER fpvOS");
    }
    return true;
}

bool jpeg_size(const std::string& d, int* w, int* h) {
    const auto at = [&](size_t i) { return (int)(unsigned char)d[i]; };
    if (d.size() < 4 || at(0) != 0xff || at(1) != 0xd8) return false;
    for (size_t i = 2; i + 9 < d.size();) {
        if (at(i) != 0xff) return false;
        const int mark = at(i + 1);
        if (mark == 0xff) { i++; continue; }                    // (filling)
        if (mark == 0xc0 || mark == 0xc1 || mark == 0xc2) {     // its frame: sequential or progressive
            *h = at(i + 5) << 8 | at(i + 6);
            *w = at(i + 7) << 8 | at(i + 8);
            return *w > 0 && *h > 0;
        }
        if (mark == 0xda || mark == 0xd9 || (mark >= 0xc3 && mark <= 0xcf && mark != 0xc4 && mark != 0xc8 && mark != 0xcc)) return false;
        const int len = at(i + 2) << 8 | at(i + 3);
        if (len < 2) return false;
        i += 2 + (size_t)len;
    }
    return false;
}

namespace {
// A cover that cannot be shown is left out and said, and the mod is played all the same: it is only its picture.
void check_covers(Package* p, const PackageLimits& lim) {
    for (auto it = p->files.begin(); it != p->files.end();) {
        const std::string& n = it->first;
        // "cover" or "cover-<option>-<n>", and the ending of a picture: cover.luau is a script like any other.
        const size_t dot = n.rfind('.');
        std::string end = dot == std::string::npos ? "" : n.substr(dot);
        for (char& c : end) c = (char)std::tolower((unsigned char)c);
        const bool picture = end == ".jpg" || end == ".jpeg" || end == ".png" || end == ".webp" || end == ".gif" || end == ".bmp";
        const bool cover = picture && n.find('/') == std::string::npos && (n.compare(0, dot, "cover") == 0 || n.compare(0, 6, "cover-") == 0);
        int w = 0, h = 0;
        std::string bad;
        if (!cover) { ++it; continue; }
        if (n.size() < 4 || n.compare(n.size() - 4, 4, ".jpg") != 0) bad = "a cover is a JPEG named cover.jpg";
        else if (it->second.size() > lim.most_cover) bad = "it is over " + std::to_string(lim.most_cover >> 10) + " KB";
        else if (!jpeg_size(it->second, &w, &h)) bad = "it is not a JPEG the goggles can read";
        else if (w > lim.most_cover_w || h > lim.most_cover_h || w < 320 || h < 180)
            bad = "it is " + std::to_string(w) + " x " + std::to_string(h) + ": from 320 x 180 to " + std::to_string(lim.most_cover_w) + " x " + std::to_string(lim.most_cover_h);
        if (bad.empty()) { ++it; continue; }
        p->notes.push_back("\"" + n + "\" is not shown: " + bad);
        it = p->files.erase(it);
    }
}

}  // namespace

size_t size_of_sound(const sound::SoundSource& s) {
    return (size_t)((s.file() ? s.info.seconds() : sound::length(s.recipe)) * sound::Pcm::kRate) * 4;
}

bool sound_name_ok(const std::string& s) {
    if (s.empty() || s.size() > (size_t)base::SoundCmd::kMostName) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    return true;
}

namespace {

// The mod's sounds, from sounds.json and sounds/. One that cannot be played is left out and said, and the mod is
// played all the same: the goggles' own is heard for its name, where they have one.
void check_sounds(Package* p, const PackageLimits& lim) {
    std::map<std::string, sound::SoundSource> all;
    std::map<std::string, bool> named;            // the files sounds.json speaks of
    const auto left_out = [&](const std::string& n, const std::string& why) { p->silent.insert(n); p->notes.push_back("the sound \"" + n + "\" is left out: " + why); };
    // A file as a sound; volume and loop are sounds.json's.
    const auto take_file = [&](const std::string& n, const std::string& file, float volume, bool loop) {
        const std::string* f = p->file(file);
        sound::SoundSource s;
        std::string why;
        if (!f) return left_out(n, "there is no \"" + file + "\" in the mod");
        if (f->size() > lim.most_wav) return left_out(n, "\"" + file + "\" is over " + std::to_string(lim.most_wav >> 10) + " KB (IMA ADPCM is a quarter of the size)");
        if (!sound::read_wav(*f, &s.info, &why)) return left_out(n, "\"" + file + "\": " + why);
        const double most = loop ? lim.most_loop_s : lim.most_wav_s;
        if (s.info.seconds() > most) return left_out(n, "\"" + file + "\" is " + std::to_string((int)std::ceil(s.info.seconds())) + " s long; " + std::to_string((int)most) + " s is the most" + (loop ? " for a loop" : ""));
        s.wav = *f;
        s.volume = volume;
        s.loop = loop;
        all[n] = std::move(s);
    };
    if (const std::string* j = p->file("sounds.json")) {
        const json o = j->size() > lim.most_sounds_json ? json() : json::parse(*j, nullptr, false);
        if (!o.is_object()) p->notes.push_back(j->size() > lim.most_sounds_json ? "sounds.json is over " + std::to_string(lim.most_sounds_json >> 10) + " KB, and is left out"
                                                                              : "sounds.json is not JSON, one { \"name\": { ... } }, and is left out");
        else for (auto it = o.begin(); it != o.end(); ++it) {
            const std::string& n = it.key();
            const json& e = it.value();
            if (!sound_name_ok(n)) { left_out(n, "a name is 1 to 24 of a-z 0-9 _ -"); continue; }
            if (e.is_object() && e.contains("file")) {
                float volume = 1;
                bool loop = false;
                std::string bad;
                for (auto k = e.begin(); k != e.end(); ++k) {
                    if (k.key() == "file" && k->is_string()) continue;
                    if (k.key() == "volume" && k->is_number() && k->get<double>() >= 0 && k->get<double>() <= 1) volume = k->get<float>();
                    else if (k.key() == "loop" && k->is_boolean()) loop = k->get<bool>();
                    else bad = "\"" + k.key() + "\": a file has \"file\" (its name), \"volume\" (0 to 1) and \"loop\" (true or false)";
                }
                if (e["file"].is_string()) named[e["file"].get<std::string>()] = true;
                if (bad.empty()) take_file(n, e["file"].get<std::string>(), volume, loop); else left_out(n, bad);
                continue;
            }
            sound::SoundSource s;
            std::string why;
            if (!read_recipe(e, &s.recipe, &why)) { left_out(n, why); continue; }
            s.loop = s.recipe.loop;
            all[n] = std::move(s);
        }
    }
    for (const auto& f : p->files) {
        if (f.first.compare(0, 7, "sounds/") || named.count(f.first)) continue;
        const std::string n = f.first.substr(7);
        if (n.size() < 5 || n.compare(n.size() - 4, 4, ".wav")) { left_out(n, "a sound is a .wav"); continue; }
        const std::string name = n.substr(0, n.size() - 4);
        if (!sound_name_ok(name)) left_out(n, "a name is 1 to 24 of a-z 0-9 _ -");
        else if (all.count(name)) p->notes.push_back("the file \"" + f.first + "\" is left out: " + "sounds.json has a \"" + name + "\" already");
        else take_file(name, f.first, 1, false);
    }
    auto set = std::make_shared<sound::SoundSet>();
    size_t bytes = 0;
    for (auto& s : all) {
        const size_t made = size_of_sound(s.second);
        if (set->sounds.size() >= lim.most_sounds) { left_out(s.first, "over " + std::to_string(lim.most_sounds) + " sounds"); continue; }
        if (bytes + made > lim.most_sound) { left_out(s.first, "over " + std::to_string(lim.most_sound >> 20) + " MB of sound in all (a second is 188 KB, however small its file)"); continue; }
        bytes += made;
        set->sounds[s.first] = std::move(s.second);
    }
    if (set->sounds.empty()) return;
    set->key = p->key();
    p->sounds = std::move(set);
}
}  // namespace

bool make_package(std::vector<ZipFile> files, const PackageLimits& lim, Package* out, std::string* why) {
    Package p;
    size_t sources = 0;
    for (ZipFile& f : files) {
        std::string bad;
        if (!safe_name(f.name, &bad)) return fail(why, bad);
        const bool luau = f.name.size() > 5 && f.name.compare(f.name.size() - 5, 5, ".luau") == 0;
        if (luau) {
            if (f.data.size() > lim.most_source) return fail(why, "\"" + f.name + "\" is over " + std::to_string(lim.most_source >> 10) + " KB of script");
            sources += f.data.size();
            if (f.data.find('\0') != std::string::npos) return fail(why, "\"" + f.name + "\" is not text");
        }
        p.files[f.name] = std::move(f.data);
    }
    if (sources > lim.most_sources) return fail(why, "over " + std::to_string(lim.most_sources >> 20) + " MB of script in all");
    const std::string* man = p.file("mod.json");
    if (!man) return fail(why, "no mod.json in it: a mod is a folder with mod.json at its top");
    if (man->size() > lim.most_manifest) return fail(why, "mod.json is over " + std::to_string(lim.most_manifest >> 10) + " KB");
    if (!read_manifest(*man, &p.m, &p.notes, why)) return false;
    for (const std::string& n : reserved_problems(*man)) p.notes.push_back("mod.json: " + n + " (nothing reads it yet)");
    // Each kind has only its own tools: a theme is data, and runs no code.
    if (p.m.kind == kTheme)
        for (const auto& f : p.files)
            if (f.first.size() > 5 && f.first.compare(f.first.size() - 5, 5, ".luau") == 0)
                return fail(why, "a theme runs no code: \"" + f.first + "\" cannot be in it");
    check_covers(&p, lim);
    check_sounds(&p, lim);
    if (p.m.engine == "luau" && !p.file("main.luau")) return fail(why, "no main.luau in it: \"engine\": \"luau\" runs main.luau");
    // A built program is in it only where the mod says that is what it runs, and where one is looked for.
    bool program = false;
    for (const auto& f : p.files) {
        if (f.first.compare(0, 4, "bin/") != 0) continue;
        if (p.m.engine != "program") return fail(why, "\"" + f.first + "\" is a built program: only a mod with \"engine\": \"program\" has one");
        const size_t slash = f.first.find('/', 4);
        if (slash == std::string::npos || f.first.substr(slash) != "/main" || !soc_known(f.first.substr(4, slash - 4)) || f.first.substr(4, slash - 4) == "pc")
            return fail(why, "\"" + f.first + "\": a built program is bin/<chip>/main, like bin/rk3568/main");
        program = true;
    }
    if (p.m.engine == "program" && !program && !lim.program_apart) return fail(why, "no built program in it: \"engine\": \"program\" runs bin/<chip>/main, like bin/rk3568/main");
    *out = std::move(p);
    return true;
}

bool load_zip(const uint8_t* zip, size_t n, const PackageLimits& lim, Package* out, std::string* why) {
    std::vector<ZipFile> files;
    if (!unzip(zip, n, lim.zip, &files, why)) return false;
    if (!make_package(std::move(files), lim, out, why)) return false;
    out->sum = sha256_hex(zip, n);
    return true;
}

namespace {
bool read_file(const std::string& path, size_t most, std::string* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    char buf[65536];
    size_t n;
    bool ok = true;
    while (ok && (n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        ok = out->size() + n <= most;
        if (ok) out->append(buf, n);
    }
    ok = ok && !std::ferror(f);
    std::fclose(f);
    return ok;
}

// What a release leaves out of its zip is not read from a folder either (modkit/tools/pack.mjs, goesIn): a
// program's source and builds, and beside them what an author keeps in the same folder - pictures of the
// checker's, a film, a zip of the mod itself. (A picture that is a cover is looked at like any other file.)
bool not_of_the_mod(const std::string& rel, const std::string& name) {
    std::string low;
    for (char c : name) low += (char)std::tolower((unsigned char)c);
    if (rel.empty())
        for (const char* n : { "src", "build", "shots", "screenshots", "docs", "test", "tests", "node_modules" })
            if (low == n) return true;
    if (rel.empty() && low.compare(0, 5, "cover") == 0) return false;
    const size_t dot = low.rfind('.');
    if (dot == std::string::npos) return false;
    if ((rel == "assets" || rel.compare(0, 7, "assets/") == 0) && low.compare(dot, std::string::npos, ".png") == 0) return false;   // (a picture it draws)
    for (const char* k : { ".png", ".gif", ".webp", ".mp4", ".mov", ".zip", ".gz", ".xz", ".7z" })
        if (low.compare(dot, std::string::npos, k) == 0) return true;
    return false;
}

bool walk(const std::string& root, const std::string& rel, const PackageLimits& lim, std::vector<ZipFile>* out, size_t* all, std::string* why, int depth) {
    if (depth > 6) return fail(why, "folders over 6 deep");
    DIR* d = opendir((root + (rel.empty() ? "" : "/" + rel)).c_str());
    if (!d) return fail(why, "cannot open the folder \"" + (rel.empty() ? root : rel) + "\"");
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) names.push_back(e->d_name);
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if (n[0] == '.') continue;   // ".", "..", ".git", ".DS_Store"
        if (not_of_the_mod(rel, n)) continue;
        const std::string name = rel.empty() ? n : rel + "/" + n, path = root + "/" + name;
        struct stat st;
        if (lstat(path.c_str(), &st) != 0) return fail(why, "cannot read \"" + name + "\"");
        if (S_ISLNK(st.st_mode)) return fail(why, "\"" + name + "\" is a link");
        if (S_ISDIR(st.st_mode)) {
            if (!walk(root, name, lim, out, all, why, depth + 1)) return false;
            continue;
        }
        if (!S_ISREG(st.st_mode)) return fail(why, "\"" + name + "\" is not a file");
        std::string bad;
        if (!safe_name(name, &bad)) return fail(why, bad);
        const size_t most = lim.zip.most(name);
        if ((size_t)st.st_size > most) return fail(why, "\"" + name + "\" is over " + std::to_string(most >> 10) + " KB");
        if (out->size() >= lim.zip.most_files) return fail(why, "over " + std::to_string(lim.zip.most_files) + " files");
        ZipFile f;
        f.name = name;
        if (!read_file(path, most, &f.data)) return fail(why, "cannot read \"" + name + "\"");
        *all += f.data.size();
        const size_t most_in = lim.assets_left ? lim.most_folder : lim.zip.most_all;
        if (*all > most_in) return fail(why, "over " + std::to_string(most_in >> 20) + " MB in all" + (lim.assets_left ? ": put its zip here in place of the folder" : ""));
        out->push_back(std::move(f));
    }
    return true;
}
}  // namespace

bool load_zip(const std::string& path, const PackageLimits& lim, Package* out, std::string* why) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return fail(why, "cannot open it");
    if (!S_ISREG(st.st_mode)) return fail(why, "it is not a file");
    if ((size_t)st.st_size > lim.zip.most_zip) return fail(why, "the zip is over " + std::to_string(lim.zip.most_zip >> 20) + " MB");
    if (!lim.assets_left) {
        std::string zip;
        if (!read_file(path, lim.zip.most_zip, &zip)) return fail(why, "cannot read it");
        if (!load_zip((const uint8_t*)zip.data(), zip.size(), lim, out, why)) return false;
        out->from = path;
        return true;
    }
    // Its list, and the files that are needed to say what it is: the rest stays on the card.
    // (read, not mapped: a card that is pulled then is a file that cannot be read, not the end of the program)
    const size_t n = (size_t)st.st_size, tail = std::min<size_t>(n, 1u << 20);
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return fail(why, "cannot open it");
    uint8_t* const all = (uint8_t*)mmap(nullptr, std::max<size_t>(n, 1), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (all == MAP_FAILED) { close(fd); return fail(why, "no memory for it"); }
    const auto get = [&](size_t at, size_t m) {        // (its pages are only there where something was read)
        while (m) { const ssize_t k = pread(fd, all + at, m, (off_t)at); if (k <= 0) return false; at += (size_t)k; m -= (size_t)k; }
        return true;
    };
    bool ok = get(n - tail, tail);
    if (!ok) fail(why, "cannot read it");
    std::vector<ZipEntry> list;
    std::vector<ZipFile> files;
    std::map<std::string, uint32_t> left;
    // The list says where each file's own header is, and that is looked at too: a first look brings those in.
    std::vector<size_t> heads;
    if (ok && zip_heads(all, n, n - tail, &heads))
        for (size_t at : heads) ok = ok && get(at, std::min<size_t>(n - at, 30 + 65536 / 64));
    ok = ok && zip_index(all, n, lim.zip, &list, why);
    size_t here = 0;                                   // what stays in memory for as long as the mod is there, of every mod on the card: as much as a folder's
    for (const ZipEntry& e : list) {
        if (!ok) break;
        if (e.name.compare(0, 7, "assets/") == 0) { left[e.name] = e.crc; continue; }
        if ((here += e.size) > lim.most_folder) { ok = fail(why, "its files beside those in assets/ are over " + std::to_string(lim.most_folder >> 20) + " MB"); break; }
        ZipFile f;
        f.name = e.name;
        ok = get(e.at, e.packed) || fail(why, "cannot read it");
        ok = ok && zip_read(all, e, &f.data, why);
        files.push_back(std::move(f));
    }
    munmap(all, std::max<size_t>(n, 1));
    close(fd);
    if (!ok || !make_package(std::move(files), lim, out, why)) return false;
    out->left = std::move(left);
    out->from = path;
    if (out->sounds) {                                 // (named by its mark, which is another with the files that were left)
        auto s = std::make_shared<sound::SoundSet>(*out->sounds);
        s->key = out->key();
        out->sounds = std::move(s);
    }
    return true;
}

std::string zip_sum(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    Sha256 sum;
    std::vector<uint8_t> b(256u << 10);
    size_t n;
    while ((n = std::fread(b.data(), 1, b.size(), f)) > 0) sum.add(b.data(), n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok ? sum.hex() : std::string();
}

bool load_folder(const std::string& path, const PackageLimits& lim, Package* out, std::string* why) {
    std::vector<ZipFile> files;
    size_t all = 0;
    if (!walk(path, "", lim, &files, &all, why, 0)) return false;
    // Names that differ only by case: one file on some disks, two on others.
    for (size_t i = 0; i < files.size(); i++)
        for (size_t k = i + 1; k < files.size(); k++)
            if (files[i].name.size() == files[k].name.size() && strcasecmp(files[i].name.c_str(), files[k].name.c_str()) == 0)
                return fail(why, "\"" + files[i].name + "\" and \"" + files[k].name + "\" differ only by case");
    if (!make_package(std::move(files), lim, out, why)) return false;
    out->from = path;
    return true;
}

bool load_path(const std::string& path, const PackageLimits& lim, Package* out, std::string* why) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return fail(why, "there is no \"" + path + "\"");
    return S_ISDIR(st.st_mode) ? load_folder(path, lim, out, why) : load_zip(path, lim, out, why);
}

}  // namespace armod
