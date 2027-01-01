#include "armod/content.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <set>

#include "ar/course.hpp"
#include "third_party/nlohmann/json.hpp"

namespace armod {

namespace {

using nlohmann::json;
constexpr double kTopM = ar::kMaxGateTopM;
constexpr double kNearM = 2000;          // nothing on a map is farther from its take-off than this

double clamp(double v, double lo, double hi) { return std::min(std::max(v, lo), hi); }

// As a script writes it: content.arenas.turret.
bool id_ok(const std::string& s) {
    if (s.size() < 2 || s.size() > 16 || !(s[0] >= 'a' && s[0] <= 'z')) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}
const json* at(const json& o, const char* key) {
    const auto it = o.find(key);
    return it == o.end() ? nullptr : &*it;
}
double number(const json* v, double lo, double hi, double def) { return v && v->is_number() && std::isfinite(v->get<double>()) ? clamp(v->get<double>(), lo, hi) : def; }
int whole(const json* v, double lo, double hi, double def) { return (int)std::lround(number(v, lo, hi, def)); }
void range(const json* v, double lo, double hi, double* a, double* b) {
    if (!v || !v->is_array() || v->size() != 2) return;
    const double x = number(&(*v)[0], lo, hi, *a), y = number(&(*v)[1], lo, hi, *b);
    if (x <= y) { *a = x; *b = y; }
}
// Some words: no line breaks, no more than so many letters (never half of one), one space between them.
std::string words(const json* v, size_t most) {
    std::string out;
    if (!v || !v->is_string()) return out;
    size_t letters = 0;
    for (const char ch : v->get_ref<const std::string&>()) {
        const unsigned char c = (unsigned char)ch;
        const bool more = (c & 0xc0) == 0x80, space = c <= 0x20 || c == 0x7f;
        if (space && (out.empty() || out.back() == ' ')) continue;
        if (!more && letters++ >= most) break;
        out += space ? ' ' : ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
std::string upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return s;
}

struct Notes {
    std::vector<std::string>* to;
    void left(const std::string& what) const { if (to) to->push_back("mod.json: content: " + what + " is left out"); }
};

// An entry's id: a right one, and the first with it.
bool named(const json& e, std::set<std::string>* taken, std::string* id) {
    // (what a script reads beside them)
    static const std::set<std::string> kOurs = { "name", "pos", "facing", "size", "points", "top", "bottom", "radius" };
    const json* v = e.is_object() ? at(e, "id") : nullptr;
    if (!v || !v->is_string()) return false;
    *id = v->get<std::string>();
    return id_ok(*id) && !kOurs.count(*id) && taken->insert(*id).second;
}

std::vector<ContentField> fields_of(const json* list, std::set<std::string>* taken, const std::string& of, const Notes& notes) {
    std::vector<ContentField> out;
    if (!list || !list->is_array()) return out;
    size_t seen = 0;
    for (const json& e : *list) {
        ContentField f;
        if (++seen > 2u * ContentMap::kMostFields || (int)out.size() >= ContentMap::kMostFields) { notes.left("what is over " + std::to_string(ContentMap::kMostFields) + " fields of " + of); break; }
        if (!named(e, taken, &f.id)) { notes.left("a field of " + of + " (its \"id\": 2 to 16 of a-z 0-9 _, a letter first, and once)"); continue; }
        f.name = words(at(e, "name"), 24);
        if (f.name.empty()) f.name = upper(f.id);
        const json* k = at(e, "kind");
        const std::string kind = k && k->is_string() ? k->get<std::string>() : "";
        const json* def = at(e, "default");
        if (kind == "number") {
            f.from = number(at(e, "from"), -1e6, 1e6, 0);
            f.to = number(at(e, "to"), -1e6, 1e6, 100);
            if (f.from > f.to) { f.from = 0; f.to = 100; }
            f.step = number(at(e, "step"), 0.01, 1e6, 1);
            f.def = number(def, f.from, f.to, f.from);
        } else if (kind == "choice") {
            f.kind = ContentField::kChoice;
            if (const json* c = at(e, "choices"); c && c->is_array())
                for (size_t i = 0; i < c->size() && i < 16; i++)
                    if (const std::string w = words(&(*c)[i], 24); !w.empty()) f.choices.push_back(w);
            if (f.choices.size() < 2) { notes.left("\"" + f.id + "\" (a choice has two \"choices\" or more)"); continue; }
            f.def = whole(def, 0, (double)f.choices.size() - 1, 0);
        } else if (kind == "switch") {
            f.kind = ContentField::kSwitch;
            f.def = def && def->is_boolean() && def->get<bool>();
        } else if (kind == "text") {
            f.kind = ContentField::kText;
            f.most = whole(at(e, "most"), 1, 80, 40);
            f.text = words(def, (size_t)f.most);
        } else { notes.left("\"" + f.id + "\" (a field's \"kind\" is number, choice, switch or text)"); continue; }
        out.push_back(std::move(f));
    }
    return out;
}

std::vector<ContentValue> values_of(const std::vector<ContentField>& fields, const json* given) {
    std::vector<ContentValue> out;
    for (const ContentField& f : fields) {
        const json* v = given && given->is_object() ? at(*given, f.id.c_str()) : nullptr;
        ContentValue one;
        one.n = f.def;
        one.text = f.text;
        switch (f.kind) {
        case ContentField::kNumber: one.n = number(v, f.from, f.to, f.def); break;
        case ContentField::kChoice: if (v && v->is_number_integer() && v->get<double>() >= 0 && v->get<double>() < (double)f.choices.size()) one.n = v->get<int>(); break;
        case ContentField::kSwitch: if (v && v->is_boolean()) one.n = v->get<bool>(); break;
        case ContentField::kText:   if (v && v->is_string()) one.text = words(v, (size_t)f.most); break;
        }
        out.push_back(std::move(one));
    }
    return out;
}

bool fail(std::string* why, const std::string& s) {
    if (why) *why = s;
    return false;
}
bool metres(const json* v, double* out) {
    if (!v || !v->is_number()) return false;
    *out = v->get<double>();
    return std::isfinite(*out) && std::fabs(*out) <= kNearM;
}

}  // namespace

const ContentItem* ContentMap::item(const std::string& what, int* n) const {
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].id == what) { if (n) *n = (int)i; return &items[i]; }
    return nullptr;
}

int MapFile::count(int item) const {
    return (int)std::count_if(things.begin(), things.end(), [&](const MapThing& t) { return t.item == item; });
}

void read_content(const std::string& text, std::vector<ContentMap>* out, std::vector<std::string>* to) {
    out->clear();
    const Notes notes{ to };
    json j;
    try {
        j = json::parse(text);
        if (!j.is_array()) { notes.left("all of it (it is a list: [{ ... }])"); return; }
        std::set<std::string> ids;
        size_t seen = 0;
        for (const json& e : j) {
            if (++seen > 32 || (int)out->size() >= ContentMap::kMostMaps) { notes.left("what is over " + std::to_string(ContentMap::kMostMaps) + " maps"); break; }
            const json* kind = e.is_object() ? at(e, "kind") : nullptr;
            if (!kind || *kind != "map") { notes.left("an entry that is no map (\"kind\": \"map\")"); continue; }
            ContentMap m;
            if (!named(e, &ids, &m.id)) { notes.left("a map (its \"id\": 2 to 16 of a-z 0-9 _, a letter first, and once)"); continue; }
            m.name = words(at(e, "name"), 24);
            if (m.name.empty()) m.name = upper(m.id);
            m.most = whole(at(e, "most"), 1, 200, 20);
            std::set<std::string> taken;
            m.fields = fields_of(at(e, "fields"), &taken, "\"" + m.id + "\"", notes);
            size_t n = 0;
            if (const json* items = at(e, "items"); items && items->is_array())
                for (const json& i : *items) {
                    if (++n > 2u * ContentMap::kMostItems || (int)m.items.size() >= ContentMap::kMostItems) { notes.left("what is over " + std::to_string(ContentMap::kMostItems) + " items of \"" + m.id + "\""); break; }
                    ContentItem one;
                    const json* s = i.is_object() ? at(i, "shape") : nullptr;
                    static const char* const kShapes[] = { "point", "gate", "path", "zone" };
                    int shape = -1;
                    for (int k = 0; k < 4; k++) if (s && *s == kShapes[k]) shape = k;
                    if (shape < 0) { notes.left("an item of \"" + m.id + "\" (its \"shape\": point, gate, path or zone)"); continue; }
                    if (!named(i, &taken, &one.id)) { notes.left("an item of \"" + m.id + "\" (its \"id\": 2 to 16 of a-z 0-9 _, a letter first, and once)"); continue; }
                    one.shape = (ContentItem::Shape)shape;
                    one.name = words(at(i, "name"), 20);
                    if (one.name.empty()) one.name = upper(one.id);
                    range(at(i, "height"), kMapLowM, kTopM, &one.low, &one.high);
                    const bool gate = one.shape == ContentItem::kGate;
                    one.small = gate ? 2 : 3;
                    one.large = gate ? 30 : 100;
                    range(at(i, "size"), gate ? 2 : 1, gate ? 30 : 500, &one.small, &one.large);
                    const int all = gate ? ar::kMaxGates : MapFile::kMostThings;
                    one.most = whole(at(i, "most"), 1, all, gate ? all : 50);
                    one.least = whole(at(i, "least"), 0, one.most, 0);
                    one.turns = at(i, "turns") && *at(i, "turns") == true;
                    std::set<std::string> own;
                    one.fields = fields_of(at(i, "fields"), &own, "\"" + one.id + "\"", notes);
                    m.items.push_back(std::move(one));
                }
            if (m.items.empty()) { notes.left("\"" + m.id + "\" (it has no items)"); continue; }
            out->push_back(std::move(m));
        }
    } catch (const std::exception&) {
        out->clear();
        notes.left("all of it (it could not be read)");
    }
}

bool read_map(const std::string& text, const std::string& mod, const ContentMap& decl, MapFile* out, std::string* why) try {
    if (text.size() > MapFile::kMostBytes) return fail(why, "the map is too large (64 KB at the most)");
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object() || !at(j, "things") || !at(j, "things")->is_array()) return fail(why, "that is not a map");
    if (!at(j, "format") || *at(j, "format") != 1) return fail(why, "that map needs a newer fpvOS");
    if (!at(j, "mod") || *at(j, "mod") != mod || !at(j, "content") || *at(j, "content") != decl.id) return fail(why, "that map is for something else");
    MapFile m;
    m.decl = decl;
    m.mod = mod;
    m.name = words(at(j, "name"), 40);
    for (char& c : m.name) if ((unsigned char)c >= 0x7f) c = '?';   // (what the HUD can write)
    if (m.name.empty()) m.name = "MAP";
    if (const json* s = at(j, "start"); s && !s->is_null()) {
        const json *lat = s->is_object() ? at(*s, "lat") : nullptr, *lon = s->is_object() ? at(*s, "lon") : nullptr;
        if (!lat || !lon || !lat->is_number() || !lon->is_number() || !(std::fabs(lat->get<double>()) <= 90) || !(std::fabs(lon->get<double>()) <= 180))
            return fail(why, "the map's take-off is no place");
        m.placed = true;
        m.lat = lat->get<double>();
        m.lon = lon->get<double>();
    }
    m.values = values_of(decl.fields, at(j, "values"));
    std::vector<int> n(decl.items.size());
    const json& things = *at(j, "things");
    if (things.size() > (size_t)MapFile::kMostThings) return fail(why, "the map has over " + std::to_string(MapFile::kMostThings) + " things");
    for (const json& t : things) {
        const json* what = t.is_object() ? at(t, "item") : nullptr;
        if (!what || !what->is_string()) return fail(why, "a thing on the map is not named");
        int k = 0;
        const ContentItem* item = decl.item(what->get<std::string>(), &k);
        if (!item) continue;                              // (the mod had it once)
        if (++n[(size_t)k] > item->most) return fail(why, "too many: " + item->name + ", " + std::to_string(item->most) + " at the most");
        MapThing one;
        one.item = k;
        one.values = values_of(item->fields, at(t, "values"));
        if (item->shape == ContentItem::kPath) {
            const json* p = at(t, "points");
            if (!p || !p->is_array() || p->empty() || p->size() > (size_t)MapFile::kMostPoints) return fail(why, item->name + ": a path has 1 to " + std::to_string(MapFile::kMostPoints) + " points");
            for (const json& q : *p) {
                MapPoint c;
                if (!q.is_array() || q.size() != 3 || !metres(&q[0], &c.x) || !metres(&q[1], &c.y) || !metres(&q[2], &c.z)) return fail(why, item->name + ": a point is no place");
                c.z = clamp(c.z, item->low, item->high);
                one.points.push_back(c);
            }
            one.at = one.points[0];
        } else {
            if (!metres(at(t, "x"), &one.at.x) || !metres(at(t, "y"), &one.at.y)) return fail(why, item->name + ": one is nowhere");
            if (item->shape == ContentItem::kZone) {
                one.size = number(at(t, "radius"), item->small, item->large, item->small);
                one.at.z = number(at(t, "bottom"), 0, kTopM - 1, 0);
                one.top = number(at(t, "top"), one.at.z + 1, kTopM, std::max(one.at.z + 1, item->high));
            } else {
                if (!metres(at(t, "z"), &one.at.z)) return fail(why, item->name + ": one has no height");
                one.facing = std::fmod(number(at(t, "facing"), -3600, 3600, 0) + 3600, 360);
                if (item->shape == ContentItem::kGate) {
                    one.size = number(at(t, "size"), item->small, item->large, item->small);
                    one.at.z = clamp(one.at.z, ar::min_gate_centre(one.size), kTopM - one.size / 2);
                } else one.at.z = clamp(one.at.z, item->low, item->high);
            }
        }
        m.things.push_back(std::move(one));
    }
    for (size_t i = 0; i < n.size(); i++)
        if (n[i] < decl.items[i].least) return fail(why, "too few: " + decl.items[i].name + ", " + std::to_string(decl.items[i].least) + " at the least");
    *out = std::move(m);
    return true;
} catch (const std::exception&) {
    return fail(why, "the map could not be read");
}

void settle(MapFile* m, double east, double north, bool indoors) {
    const auto put = [&](MapPoint* p, double r) {
        p->x += east;
        p->y += north;
        if (indoors) return;
        p->z = std::max(p->z, kMapLowM);
        const double d = std::hypot(p->x, p->y), least = kMapClearM + r;
        if (d >= least) return;
        // Straight out, as far as it takes; one right over the take-off goes north.
        const double ux = d > 0.01 ? p->x / d : 0, uy = d > 0.01 ? p->y / d : 1;
        p->x = ux * least;
        p->y = uy * least;
    };
    for (MapThing& t : m->things) {
        const ContentItem& item = m->decl.items[(size_t)t.item];
        if (item.shape == ContentItem::kZone) { t.at.x += east; t.at.y += north; continue; }
        if (item.shape == ContentItem::kPath) {
            for (MapPoint& p : t.points) put(&p, 0);
            t.at = t.points[0];
        } else put(&t.at, item.shape == ContentItem::kGate ? t.size / 2 : 0);
    }
}

std::string json_lines(const std::string& text) try {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return "";
    std::string out;
    size_t line = 0;
    bool quoted = false, escaped = false;
    for (const char c : j.dump(-1, ' ', true)) {
        out += c;
        line++;
        if (escaped) { escaped = false; continue; }
        if (quoted) { escaped = c == '\\'; quoted = c != '"'; continue; }
        quoted = c == '"';
        if (c == ',' && line > 200) { out += '\n'; line = 0; }
    }
    return out + "\n";
} catch (const std::exception&) {
    return "";
}

}  // namespace armod
