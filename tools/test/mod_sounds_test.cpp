// Host test of a mod's own sounds (armod/, synth/): what of its sounds.json and sounds/ is taken, what is left out and
// how that is said, the .wav files it may bring, and sound.play and sound.make in its script; and that every game that
// comes with the goggles has sounds of its own, clean ones. All of it made up here or by the recipes in the tree.
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>

#include "armod/library.hpp"
#include "armod/recipe.hpp"
#include "tools/test/armod_helpers.hpp"

using base::SoundCmd;

namespace {

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
void p16(std::string* s, uint32_t v) { *s += char(v & 255); *s += char(v >> 8 & 255); }
void p32(std::string* s, uint32_t v) { p16(s, v & 0xffff); p16(s, v >> 16); }

std::string wav_of(int kind, int channels, int rate, int bits, int block, const std::string& data) {
    std::string f, w;
    p16(&f, uint32_t(kind)); p16(&f, uint32_t(channels)); p32(&f, uint32_t(rate)); p32(&f, uint32_t(rate * block)); p16(&f, uint32_t(block)); p16(&f, uint32_t(bits));
    w = "WAVEfmt "; p32(&w, uint32_t(f.size())); w += f;
    w += "LIST"; p32(&w, 5); w += std::string("abcde\0", 6);        // (something else in it, of an odd length)
    w += "data"; p32(&w, uint32_t(data.size())); w += data;
    std::string all = "RIFF"; p32(&all, uint32_t(w.size()));
    return all + w;
}
// So many seconds of a tone.
std::string wav(double secs, int rate = 24000, int channels = 1, double hz = 500) {
    std::string d;
    for (int i = 0; i < int(secs * rate); i++)
        for (int c = 0; c < channels; c++) p16(&d, uint16_t(int16_t((c ? 6000 : 12000) * std::sin(2 * M_PI * hz * i / rate))));
    return wav_of(1, channels, rate, 16, 2 * channels, d);
}

const char* const kManifest = R"({"format":1,"kind":"ar-game","id":"test-mod","name":"TEST MOD","version":"1.0.0","engine":"luau","api":"2.0","devices":["soc:rk3568"]})";
const char* const kPing = R"({"layers":[{"wave":"sine","hz":440,"decay":0.2}]})";

std::shared_ptr<Package> mod_of(const std::string& main, std::vector<ZipFile> more = {}, const PackageLimits& lim = PackageLimits()) {
    more.push_back({ "mod.json", kManifest });
    more.push_back({ "main.luau", main });
    auto p = std::make_shared<Package>();
    std::string why;
    if (!make_package(std::move(more), lim, p.get(), &why)) { std::printf("%s\n", why.c_str()); fails++; }
    return p;
}
std::string notes(const Package& p) { std::string s; for (const auto& n : p.notes) s += n + "\n"; return s; }
double energy(const sound::Pcm& p, size_t from, size_t to, int c) {
    double e = 0;
    for (size_t i = from; i < std::min(to, p.frames()); i++) e += double(p.lr[2 * i + size_t(c)]) * p.lr[2 * i + size_t(c)];
    return std::sqrt(e / double(std::max<size_t>(1, to - from)));
}
int crossings(const sound::Pcm& p) { int n = 0; for (size_t i = 1; i < p.frames(); i++) n += p.lr[2 * i - 2] < 0 && p.lr[2 * i] >= 0; return n; }

void files() {
    sound::WavInfo w;
    std::string why;
    // Up to 48 kHz, on both sides, the same pitch and as loud.
    for (const int rate : { 8000, 22050, 24000, 44100, 48000 }) {
        const std::string f = wav(1, rate);
        CHECK(sound::read_wav(f, &w, &why) && w.rate == rate && !w.adpcm);
        const sound::Pcm p = sound::decode_wav(f, w);
        CHECK(std::abs(long(p.frames()) - 48000) <= 8 && std::abs(crossings(p) - 499) <= 1);
        CHECK(std::fabs(energy(p, 2400, 45600, 0) / (12000 / std::sqrt(2)) - 1) < 0.01 && energy(p, 2400, 45600, 1) == energy(p, 2400, 45600, 0));
    }
    const std::string two = wav(0.5, 44100, 2);
    CHECK(sound::read_wav(two, &w, &why) && w.channels == 2);
    const sound::Pcm p2 = sound::decode_wav(two, w);
    CHECK(std::fabs(energy(p2, 2400, 21600, 0) / energy(p2, 2400, 21600, 1) - 2) < 0.02);
    // ADPCM by hand: a block of 36 bytes has 65 samples, and a nibble of 7 from step 7 is 7+3+1 up.
    std::string b;
    p16(&b, 1000); p16(&b, 0);
    b += char(0x07); b += std::string(31, '\0');
    const std::string a = wav_of(0x11, 1, 48000, 4, 36, b + b.substr(0, 12));
    CHECK(sound::read_wav(a, &w, &why) && w.adpcm && w.frames == 65 + 17);
    const sound::Pcm pa = sound::decode_wav(a, w);
    CHECK(pa.lr[0] == 1000 && pa.lr[2] == 1011 && pa.lr[4] == 1013 && pa.lr[2 * 65] == 1000 && pa.lr[2 * 66] == 1011);
    // The ones that are not taken, each said for what it is; and no part of one, or a wrong byte, does harm.
    const auto refused = [&](const std::string& f, const char* say) { why.clear(); return !sound::read_wav(f, &w, &why) && has(why, say); };
    CHECK(refused("", "not a .wav") && refused(std::string(100, 'x'), "not a .wav") && refused(wav_of(1, 2, 48000, 24, 6, std::string(600, 1)), "24-bit"));
    CHECK(refused(wav_of(3, 1, 48000, 32, 4, std::string(600, 1)), "neither") && refused(wav_of(1, 6, 48000, 16, 12, std::string(600, 1)), "6 channels"));
    CHECK(refused(wav_of(1, 1, 96000, 16, 2, std::string(600, 1)), "96000") && refused(wav_of(1, 1, 48000, 16, 2, ""), "no sound"));
    CHECK(refused(wav_of(0x11, 1, 48000, 4, 3, std::string(600, 1)), "whole"));
    for (const std::string& f : { a, wav(0.01) }) {
        for (size_t n = 0; n < f.size(); n++) if (sound::read_wav(f.substr(0, n), &w, &why)) CHECK(sound::decode_wav(f.substr(0, n), w).frames() < 5000);
        for (size_t i = 0; i < std::min<size_t>(f.size(), 80); i++)
            for (const int x : { 0x5a, 0xff, 0x80 }) {
                std::string g = f;
                g[i] = char(g[i] ^ x);
                if (sound::read_wav(g, &w, &why)) CHECK(sound::decode_wav(g, w).frames() < 200000);
            }
    }
}

void packages() {
    CHECK(!mod_of("return {}")->sounds);
    // Recipes and files, by name; and what is wrong with one leaves only that one out.
    const auto p = mod_of("return {}", {
        { "sounds.json", std::string(R"({"ping":)") + kPing + R"(,"pass":{"file":"sounds/whoosh.wav","volume":0.5},"bed":{"file":"sounds/hum.wav","loop":true},
           "bad":{"layers":[{"wave":"trumpet"}]},"Bad Name":{},"gone":{"file":"sounds/none.wav"},"odd":{"file":"sounds/whoosh.wav","speed":2}})" },
        { "sounds/whoosh.wav", wav(0.5) }, { "sounds/hum.wav", wav(12) }, { "sounds/click.wav", wav(0.1) }, { "sounds/ping.wav", wav(0.1) },
        { "sounds/long.wav", wav(11, 8000) }, { "sounds/big.wav", wav(9, 48000, 2) }, { "sounds/notes.txt", "x" } });
    CHECK(p->sounds && p->sounds->sounds.size() == 4);
    if (!p->sounds) return;
    const auto& s = p->sounds->sounds;
    CHECK(s.count("ping") && !s.at("ping").file() && s.count("pass") && s.at("pass").volume == 0.5f && s.count("bed") && s.at("bed").loop && s.count("click"));
    const std::string n = notes(*p);
    CHECK(has(n, "\"bad\" is left out: layer 1") && has(n, "\"Bad Name\" is left out") && has(n, "no \"sounds/none.wav\"") && has(n, "\"speed\""));
    CHECK(has(n, "\"long\" is left out") && has(n, "11 s long; 10 s is the most") && has(n, "\"big\" is left out") && has(n, "over 1024 KB") && has(n, "\"notes.txt\" is left out"));
    CHECK(has(n, "sounds/ping.wav\" is left out: sounds.json has a \"ping\""));
    CHECK(p->silent.count("bad") && p->silent.count("gone") && !p->silent.count("ping"));
    CHECK(std::fabs(energy(sound::make(s.at("pass")), 2400, 21600, 0) / (6000 / std::sqrt(2)) - 1) < 0.01);
    // Another when anything in it is: the goggles make them anew.
    CHECK(p->sounds->key != mod_of("return {}", { { "sounds/click.wav", wav(0.1) } })->sounds->key);
    // No JSON, too many, too much of it in all.
    CHECK(has(notes(*mod_of("return {}", { { "sounds.json", "[1" } })), "sounds.json is not JSON"));
    CHECK(has(notes(*mod_of("return {}", { { "sounds.json", "{" + std::string(200000, ' ') + "}" } })), "sounds.json is over 128 KB"));
    std::string many = "{";
    for (int i = 0; i < 40; i++) many += std::string(i ? "," : "") + "\"s" + std::to_string(i) + "\":" + kPing;
    const auto m = mod_of("return {}", { { "sounds.json", many + "}" } });
    CHECK(m->sounds->sounds.size() == 32 && has(notes(*m), "over 32 sounds"));
    std::vector<ZipFile> f;
    for (int i = 0; i < 12; i++) f.push_back({ "sounds/w" + std::to_string(i) + ".wav", wav(9.5, 8000) });
    const auto w = mod_of("return {}", f);
    size_t all = 0;
    for (const auto& e : w->sounds->sounds) all += size_of_sound(e.second);
    CHECK(w->sounds->sounds.size() == 9 && all <= (16u << 20) && has(notes(*w), "over 16 MB of sound in all"));
}

// A mod's script on a flight: what it wants heard.
struct Flight {
    ScriptGame g;
    Pilot q;
    Field f = field();
    std::vector<SoundCmd> all;
    explicit Flight(std::shared_ptr<Package> p) : g(std::move(p)) { g.keep_log(true); }
    void hear() { for (const SoundCmd& c : g.sounds()) all.push_back(c); g.sounds().clear(); }
    void fly(double secs) { for (const double to = q.t + secs; q.t < to;) { q.to({ 0, 0, -12 }, 6); g.step(q.t, q.pose(), f); hear(); } }
    void land() { g.landed(q.t); hear(); }
    std::string why() const { return g.stopped() ? g.vm().why_text() : ""; }
    int plays(const char* n) const { int k = 0; for (const SoundCmd& c : all) k += c.op == SoundCmd::kPlay && !std::strcmp(c.name, n); return k; }
};

void scripts() {
    const std::string body = R"(
        sound.make("engine", { volume = 0.5, loop = true, layers = { { wave = "saw", hz = {80, 90}, notes = {0, 7}, attack = 0.1, hold = 0.8, decay = 0.1 } } })
        local mode, e = {}, nil
        function mode.start() e = sound.play("engine", { volume = 0.4, pan = -0.5 }) sound.play("ping") sound.play("pass") sound.play("bad") end
        function mode.update() if e then e.pitch = drone.speed; e.volume = 5 end if time.run > 2 and e then e:stop(0.5) e.pitch = 3 e = nil end end
        function mode.land() sound.play("ping", { pitch = -12 }) end
        return mode)";
    Flight a(mod_of(body, { { "sounds.json", std::string(R"({"ping":)") + kPing + R"(,"bad":{}})" } }));
    a.fly(8);
    a.land();
    CHECK(a.why().empty());
    const auto set = a.g.sound_set();
    CHECK(set && set->sounds.count("engine") && set->sounds.at("engine").loop && set->sounds.count("ping") && set->key.find('+') != std::string::npos);
    CHECK(a.plays("engine") == 1 && a.plays("ping") == 2 && a.plays("pass") == 1 && a.plays("bad") == 1);   // (one that was left out stops nothing)
    uint32_t id = 0;
    int stops = 0, sets = 0, after = 0;
    float most = 0, vol = 0;
    for (const SoundCmd& c : a.all) {
        if (c.op == SoundCmd::kPlay && !std::strcmp(c.name, "engine")) { id = c.id; CHECK(c.loop && c.volume <= 1 && c.pan == -0.5f); }
        if (!id || c.id != id) continue;
        if (c.op == SoundCmd::kStop) { stops++; CHECK(c.seconds == 0.5f); }
        if (c.op == SoundCmd::kSet) { sets++; after += stops; most = std::max(most, c.pitch); vol = c.volume; }
    }
    CHECK(id && stops == 1 && sets > 20 && !after && most > 1 && most <= 24 && vol == 1);   // (held to what there is)
    // What goes round ends with the flight, and before what is said on landing.
    int end = -1, low = -1;
    for (size_t i = 0; i < a.all.size(); i++) {
        if (a.all[i].op == SoundCmd::kStop && !a.all[i].id) end = int(i);
        if (a.all[i].pitch == -12) low = int(i);
    }
    CHECK(end >= 0 && low > end);
    // As it always was: a name alone, one of the goggles' own.
    Flight old(mod_of("local mode = {} function mode.start() sound.play(\"go\") sound.play(\"pass\") end return mode"));
    old.fly(3);
    CHECK(old.why().empty() && !old.g.sound_set() && old.plays("go") == 1 && old.plays("pass") == 1 && old.g.take_cues() == (cue_bit(Cue::kGo) | cue_bit(Cue::kPass)));
    // Mistakes are said by name.
    const auto wrong = [&](const std::string& in_start, const char* say, const std::string& first = "") {
        Flight x(mod_of(first + " local mode = {} function mode.start() " + in_start + " end return mode"));
        x.fly(3);
        const bool ok = x.g.stopped() && has(x.why(), say);
        if (!ok) std::printf("  %s: %s\n", in_start.c_str(), x.why().c_str());
        return ok;
    };
    CHECK(wrong("sound.play(\"trumpet\")", "there is no sound \"trumpet\". The sounds: shot"));
    CHECK(wrong("sound.play(\"pass\", { speed = 2 })", "speed") && wrong("sound.play(\"pass\", { volume = 2 })", "from 0 to 1") && wrong("sound.play(\"pass\").tempo = 2", "tempo"));
    CHECK(wrong(std::string("sound.make(\"x\", ") + "{ layers = { {} } })", "as the script is read"));
    CHECK(wrong("", "sound.make \"x\": layer 1", "sound.make(\"x\", { layers = { { wave = \"trumpet\" } } })") && wrong("", "names in it, not both", "sound.make(\"x\", { 1, a = 2 })"));
    CHECK(wrong("", "sound.make \"x\"", "local t = {} t.t = t sound.make(\"x\", t)") && wrong("", "over 32 sounds", "for i = 1, 40 do sound.make(\"s\" .. i, { layers = { { decay = 0.1 } } }) end"));
    CHECK(wrong("", "a name is", "sound.make(\"Big Name\", { layers = { { decay = 0.1 } } })"));
    // One that plays a sound at every chance there is: stopped by its steps, or heard for a few; nothing grows.
    Flight mad(mod_of("local mode = {} function mode.update() for i = 1, 300 do sound.play(\"pass\", { pitch = i % 12 }) end end return mode"));
    for (int i = 0; i < 200; i++) { mad.q.to({ 0, 0, -12 }, 6); mad.g.step(mad.q.t, mad.q.pose(), mad.f); CHECK(mad.g.sounds().size() <= base::SoundList::kMost); }
}

void clean(const std::string& of, const sound::SoundSet& s) {
    size_t bytes = 0;
    for (const auto& e : s.sounds) {
        const sound::Pcm p = sound::make(e.second);
        bytes += p.lr.size() * 2;
        int peak = 0;
        for (const int16_t v : p.lr) peak = std::max(peak, std::abs(int(v)));
        const size_t n = p.frames();
        const auto step = [&](size_t a, size_t b) { return std::max(std::abs(p.lr[2 * a] - p.lr[2 * b]), std::abs(p.lr[2 * a + 1] - p.lr[2 * b + 1])); };
        const bool bed = e.first == "bed";
        // Loud enough to be there, never at the top; it begins and ends at nothing, and one that goes round has no seam.
        const bool ok = n > 4800 && p.lr.size() * 2 <= size_of_sound(e.second) + 8 && peak < 32000 && peak > (bed ? 1000 : 8000) && p.loop == bed
                        && (bed ? step(0, n - 1) < 700 : std::abs(p.lr[2 * n - 2]) < 60 && std::abs(p.lr[2 * n - 1]) < 60);
        if (!ok) { std::printf("%s/%s: %zu frames, peak %d, seam %d\n", of.c_str(), e.first.c_str(), n, peak, step(0, n - 1)); fails++; }
    }
    CHECK(bytes < (16u << 20));
}

void built_in() {
    const auto own = default_sounds();
    CHECK((int)own->sounds.size() == kCueCount);
    for (const char* n : kCueNames) CHECK(own->sounds.count(n));
    clean("goggles", *own);
    // What each game that is C++ says, by its cues; the others by their scripts.
    const std::map<std::string, std::vector<std::string>> native = {
        { "ar-gates", { "pass", "go", "lap", "best" } }, { "bando", { "crash", "best", "bonus", "point", "pass" } },
        { "worlds", { "crash", "best", "bonus", "point", "pass", "go", "done", "over" } } };
    std::set<std::string> passes;
    for (const char* id : { "air-race", "ar-gates", "bando", "coin-run", "freestyle-playground", "lockdown", "popup-gates", "snake", "worlds" }) {
        const auto p = builtin(id);
        CHECK(p->sounds && notes(*p).empty());
        if (!p->sounds) { std::printf("%s: no sounds\n%s", id, notes(*p).c_str()); continue; }
        std::set<std::string> said;
        const auto n = native.find(id);
        if (n != native.end()) said.insert(n->second.begin(), n->second.end());
        else {
            const std::string s = *p->file("main.luau");
            const std::regex call("sound\\.play\\(([^\\n]*)"), word("\"([a-z]+)\"");
            for (std::sregex_iterator i(s.begin(), s.end(), call), e; i != e; ++i) {
                const std::string args = (*i)[1];
                for (std::sregex_iterator w(args.begin(), args.end(), word), z; w != z; ++w) said.insert((*w)[1]);
            }
        }
        CHECK(!said.empty());
        for (const std::string& w : said) if (!p->sounds->sounds.count(w)) { std::printf("%s has no \"%s\" of its own\n", id, w.c_str()); fails++; }
        for (const auto& e : p->sounds->sounds) if (e.first != "bed" && !said.count(e.first)) { std::printf("%s never plays its \"%s\"\n", id, e.first.c_str()); fails++; }
        clean(id, *p->sounds);
        if (const std::string* j = p->file("sounds.json")) passes.insert(*j);
    }
    CHECK(passes.size() == 9);   // (none like another's)
    Package ten;
    std::string why;
    CHECK(load_folder(std::string(ARMOD_MODS_DIR) + "/../modkit/examples/ten-rings", PackageLimits(), &ten, &why) && ten.sounds && notes(ten).empty());
    if (ten.sounds) {
        CHECK(ten.sounds->sounds.size() == 3 && ten.sounds->sounds.count("moved") && ten.sounds->sounds.at("moved").info.adpcm);
        clean("ten-rings", *ten.sounds);
    }
}

}  // namespace

int main() {
    files();
    packages();
    scripts();
    built_in();
    std::printf("mod_sounds_test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
