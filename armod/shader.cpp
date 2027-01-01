#include "armod/shader.hpp"

#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "armod/program.hpp"
#include "armod/scene_wire.hpp"

extern char** environ;

namespace armod {

std::string shader_trial_program;

namespace {

struct Tok { std::string s; int line; bool word, num; };

bool one_of(const std::string& s, std::initializer_list<const char*> all) { for (const char* a : all) if (s == a) return true; return false; }

// Words that are not taken anywhere: what could run for ever or reach out, and the goggles' own switches.
const char* refused(const std::string& w) {
    if (one_of(w, { "while", "do" })) return "only \"for\" loops are taken, with the number of turns written in them: for (int i = 0; i < 8; i++)";
    if (one_of(w, { "goto", "switch", "asm", "struct", "union", "enum", "typedef", "template", "class", "extern", "external", "interface", "volatile", "static", "inline" })) return "it is not taken here";
    if (one_of(w, { "uniform", "attribute", "varying", "invariant", "precision", "buffer", "shared", "layout" })) return "the goggles declare what comes from outside: your own figures go into \"values\"";
    if (one_of(w, { "inout", "out" })) return "a function gives back what it works out with \"return\"";
    if (one_of(w, { "samplerCube", "sampler3D", "sampler2DRect", "sampler2D" })) return "the one picture there is, is \"image\"";
    if (one_of(w, { "LAYERS", "WAVE", "TEXTURE", "FLOW", "SUN", "CUT", "MANY", "SKIN", "CUSTOM", "CLEAR", "SHAPE", "COLOR", "TINT", "COVER", "AT", "GL_ES" })) return "this name is the goggles'";
    return nullptr;
}
// The goggles' own at the top level, in either of the two programs.
bool ours(const std::string& w) {
    return one_of(w, { "main", "mvp", "cam", "lens", "bend", "nearest", "in_picture", "placed", "ease", "fo", "fn", "f1", "f2", "light", "front", "pos", "col", "lit", "uv", "nrm", "e0", "e1", "e2", "e3", "e4", "turned", "tint",
                       "turn", "at", "joint", "weight", "bones", "bonez", "hang", "stand", "reach", "look", "close", "fog", "fogc", "thin", "spot", "spotc", "spotw", "time", "v_col", "v_uv", "v_n", "v_place", "whole", "tex",
                       "image", "base", "place", "sunlight" });
}
int steps_of(const std::string& f) {
    if (f.compare(0, 9, "texture2D") == 0) return 8;
    if (one_of(f, { "sin", "cos", "tan", "asin", "acos", "atan", "pow", "exp", "log", "exp2", "log2", "sqrt", "inversesqrt", "normalize", "length", "distance", "refract", "smoothstep" })) return 4;
    if (one_of(f, { "float", "int", "bool", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4" })) return 0;
    return 1;
}
bool type_word(const std::string& w) { return one_of(w, { "void", "float", "int", "bool", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4" }); }

struct Checker {
    std::vector<Tok> t;
    std::string bad;
    int bad_line = 0;
    std::map<std::string, double> fn;                  // what is defined so far, and what one call of it takes
    std::set<std::string> later;                       // called, and not there yet

    bool no(int line, const std::string& s) { if (bad.empty()) { bad = s; bad_line = line; } return false; }

    bool split(const std::string& s) {
        int line = 1;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = (unsigned char)s[i];
            if (c == '\n') { line++; i++; continue; }
            if (c == ' ' || c == '\t' || c == '\r') { i++; continue; }
            if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') { while (i < s.size() && s[i] != '\n') { if (s[i] == '\\') return no(line, "\"\\\" in a remark"); i++; } continue; }
            if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
                const size_t e = s.find("*/", i + 2);
                if (e == std::string::npos) return no(line, "a remark that does not end");
                for (; i < e + 2; i++) line += s[i] == '\n';
                continue;
            }
            if (c == '#') return no(line, "lines with \"#\" are not taken: write \"const float NAME = 1.0;\" for a figure");
            if (c >= 127 || c < 32 || c == '"' || c == '\'' || c == '\\' || c == '`' || c == '$' || c == '@') return no(line, "a character that does not belong here");
            size_t e = i;
            if (std::isalpha(c) || c == '_') {
                while (e < s.size() && (std::isalnum((unsigned char)s[e]) || s[e] == '_')) e++;
                t.push_back({ s.substr(i, e - i), line, true, false });
                const std::string& w = t.back().s;
                if (w.compare(0, 3, "gl_") == 0 || w.find("__") != std::string::npos || w.size() > 60) return no(line, "\"" + w.substr(0, 40) + "\" is a name of the graphics chip's own");
                if (const char* r = refused(w)) return no(line, "\"" + w + "\": " + r);
            } else if (std::isdigit(c) || (c == '.' && i + 1 < s.size() && std::isdigit((unsigned char)s[i + 1]))) {
                while (e < s.size() && (std::isalnum((unsigned char)s[e]) || s[e] == '.' || ((s[e] == '-' || s[e] == '+') && (s[e - 1] == 'e' || s[e - 1] == 'E') && s.compare(i, 2, "0x")))) e++;
                t.push_back({ s.substr(i, e - i), line, false, true });
            } else {
                static const char* const two[] = { "++", "--", "+=", "-=", "*=", "/=", "<=", ">=", "==", "!=", "&&", "||", "^^", "<<", ">>" };
                e = i + 1;
                for (const char* q : two) if (!s.compare(i, 2, q)) e = i + 2;
                t.push_back({ s.substr(i, e - i), line, false, false });
            }
            i = e;
        }
        return true;
    }
    const std::string& at(size_t i) const { static const std::string none; return i < t.size() ? t[i].s : none; }
    int line(size_t i) const { return t.empty() ? 1 : t[std::min(i, t.size() - 1)].line; }
    size_t mate(size_t i) const {                      // the bracket that closes this one; the end: none
        const std::string& o = at(i);
        const std::string c = o == "(" ? ")" : o == "{" ? "}" : "]";
        int deep = 0;
        for (size_t k = i; k < t.size(); k++) { deep += t[k].s == o; deep -= t[k].s == c; if (!deep) return k; }
        return t.size();
    }
    // for (int i = 0; i < 8; i++): how often; -1: it is not one of these.
    double turns(size_t i, size_t e, std::string* var) {
        size_t k = i + 1;
        const std::string type = at(k++);
        if (type != "int" && type != "float") return -1;
        *var = at(k++);
        const auto num = [&](double* v) {
            const bool minus = at(k) == "-";
            if (minus) k++;
            if (k >= t.size() || !t[k].num) return false;
            char* end = nullptr;
            *v = std::strtod(t[k].s.c_str(), &end);
            if (*end && std::strcmp(end, "f")) return false;
            if (minus) *v = -*v;
            k++;
            return std::fabs(*v) < 1e6;
        };
        double a = 0, b = 0, step = 1;
        if (at(k++) != "=" || !num(&a) || at(k++) != ";" || at(k++) != *var) return -1;
        const std::string op = at(k++);
        if (!one_of(op, { "<", "<=", ">", ">=" }) || !num(&b) || at(k++) != ";") return -1;
        if (at(k) == "++" || at(k) == "--") { step = at(k) == "++" ? 1 : -1; k++; if (at(k++) != *var) return -1; }
        else {
            if (at(k++) != *var) return -1;
            const std::string how = at(k++);
            if (how == "++") step = 1;
            else if (how == "--") step = -1;
            else if ((how != "+=" && how != "-=") || !num(&step)) return -1;
            else if (how == "-=") step = -step;
        }
        if (k != e || !(std::fabs(step) > 1e-3) || (step > 0) != (op[0] == '<')) return -1;
        const double n = (b - a) / step;
        return std::max(0.0, std::floor(n) + 1);
    }
    // What the tokens from i to e take: each turn of a loop counted.
    double cost(size_t i, size_t e, std::vector<std::string>& loops, int deep) {
        double sum = 0;
        if (deep > 40) { no(line(i), "too many brackets in one another"); return 0; }
        while (i < e && bad.empty()) {
            const Tok& k = t[i];
            if (k.s == "for") {
                std::string var;
                const size_t c = at(i + 1) == "(" ? mate(i + 1) : t.size();
                const double n = c < e ? turns(i + 1, c, &var) : -1;
                if (n < 0) { no(k.line, "a loop is written with its number of turns: for (int i = 0; i < 8; i++)"); return 0; }
                if (n > 64) { no(k.line, "a loop of " + std::to_string((int)n) + " turns: 64 is the most"); return 0; }
                size_t end;
                if (at(c + 1) == "{") end = mate(c + 1) + 1;
                else { no(k.line, "what a loop does stands in { }"); return 0; }
                if (end > e) { no(k.line, "a \"{\" that does not close"); return 0; }
                loops.push_back(var);
                sum += n * (cost(c + 2, end - 1, loops, deep + 1) + 2);
                loops.pop_back();
                i = end;
                continue;
            }
            if (k.s == "[") {
                const std::string& n = at(i + 1);
                if (!(t.size() > i + 2 && t[i + 1].num && n.find_first_not_of("0123456789") == std::string::npos && at(i + 2) == "]")) { no(k.line, "in [ ] only a plain number is taken"); return 0; }
                i += 3;
                continue;
            }
            if (k.word) {
                for (const std::string& v : loops)
                    if (k.s == v && (one_of(at(i + 1), { "=", "+=", "-=", "*=", "/=", "++", "--" }) || (i && one_of(at(i - 1), { "++", "--" })) || (i && type_word(at(i - 1))))) { no(k.line, "\"" + v + "\" counts the loop's turns, and is not changed in it"); return 0; }
                if (at(i + 1) == "(" && !one_of(k.s, { "if", "return", "else" })) {
                    const auto f = fn.find(k.s);
                    if (f != fn.end()) sum += f->second + 1;
                    else { later.insert(k.s); sum += steps_of(k.s); }
                }
            } else if (!k.num && !one_of(k.s, { "(", ")", "{", "}", ",", ";", ".", ":", "]", "=" })) sum += 1;
            if (sum > 1e6) return sum;
            i++;
        }
        return sum;
    }
    bool all(const std::string& want, const std::string& type) {
        size_t i = 0;
        while (i < t.size() && bad.empty()) {
            // The top level: functions and const figures, and nothing else.
            const int l = t[i].line;
            const bool fixed = at(i) == "const";
            if (fixed) i++;
            while (one_of(at(i), { "highp", "mediump", "lowp" })) i++;
            if (!type_word(at(i))) return no(l, "a function or \"const float NAME = 1.0;\" was expected here, not \"" + at(i).substr(0, 40) + "\"");
            const std::string kind = at(i), name = at(i + 1);
            if (i + 1 >= t.size() || !t[i + 1].word) return no(l, "a name is missing after \"" + kind + "\"");
            if (ours(name)) return no(l, "the name \"" + name + "\" is the goggles': take another one");
            i += 2;
            if (at(i) == "(" && !fixed) {
                const size_t c = mate(i), end = at(c + 1) == "{" ? mate(c + 1) : t.size();
                if (end >= t.size()) return no(l, "\"" + name + "\" has no { } with what it does");
                if (later.count(name) || fn.count(name)) return no(l, fn.count(name) ? "there are two \"" + name + "\"" : "\"" + name + "\" is called before it is there: put it above");
                later.erase(name);
                later.insert(name);                    // (nor may it call itself)
                std::set<std::string> before = later;
                later.clear();
                std::vector<std::string> loops;
                const double n = cost(c + 2, end, loops, 0);
                if (later.count(name)) return no(l, "\"" + name + "\" calls itself: that is not taken");
                later.insert(before.begin(), before.end());
                later.erase(name);
                if (name == want && kind != type) return no(l, "\"" + want + "\" gives a " + type);
                fn[name] = n;
                i = end + 1;
            } else {
                if (!fixed) return no(l, "\"" + name + "\" outside of the functions has to be \"const\"");
                std::vector<std::string> loops;
                size_t e = i;
                while (e < t.size() && t[e].s != ";") e++;
                if (e >= t.size()) return no(l, "a \";\" is missing");
                cost(i, e, loops, 0);
                i = e + 1;
            }
        }
        if (!bad.empty()) return false;
        if (!fn.count(want)) return no(line(t.size()), want == "color" ? "there is no \"vec4 color(vec2 uv, vec3 normal, float time) { ... }\" in it" : "there is no \"vec3 shape(vec3 pos, vec3 normal, float time) { ... }\" in it");
        return true;
    }
};

}  // namespace

bool check_shader(const std::string& text, bool pixel, int* cost, std::string* why) {
    Checker c;
    const auto no = [&](int line, const std::string& s) { if (why) *why = (line ? "line " + std::to_string(line) + ": " : std::string()) + s; return false; };
    if (text.size() > wire::kShaderText) return no(0, "it is over " + std::to_string(wire::kShaderText >> 10) + " KB");
    const std::string want = pixel ? "color" : "shape";
    if (!c.split(text) || !c.all(want, pixel ? "vec4" : "vec3")) return no(c.bad_line, c.bad);
    const double n = c.fn[want];
    const int most = pixel ? kMostColorSteps : kMostShapeSteps;
    if (n > most) return no(0, "it takes about " + std::to_string((long long)std::min(n, 1e9)) + " steps for each " + (pixel ? "place in the picture" : "corner") + ": " + std::to_string(most) + " is the most");
    if (cost) *cost = (int)n + 1;
    return true;
}

bool read_shader_values(const std::string& s, std::vector<scene3d::Shader::Value>* out, std::string* why) {
    out->clear();
    if (s == "-") return true;
    int all = 0;
    for (size_t at = 0; at <= s.size();) {
        const size_t e = std::min(s.find(',', at), s.size());
        const std::string one = s.substr(at, e - at);
        const size_t c = one.find(':');
        const std::string name = one.substr(0, c);
        const int n = c != std::string::npos && one.size() == c + 2 ? one[c + 1] - '0' : 0;
        bool ok = !name.empty() && name.size() <= 24 && std::isalpha((unsigned char)name[0]) && n >= 1 && n <= 3;
        for (char q : name) ok = ok && (std::isalnum((unsigned char)q) || q == '_');
        ok = ok && !ours(name) && !refused(name) && !type_word(name) && name.compare(0, 3, "gl_") && name.find("__") == std::string::npos && !one_of(name, { "color", "shape", "const", "for", "if", "else", "return", "break", "continue", "discard", "true", "false", "in", "highp", "mediump", "lowp", "flat", "half", "fixed", "double", "long", "short", "unsigned", "input", "output", "sizeof", "cast", "namespace", "using", "this", "packed", "noinline", "public", "default", "superp" });
        for (const auto& v : *out) ok = ok && v.name != name;
        if (!ok) { if (why) *why = "\"" + name.substr(0, 40) + "\" cannot be the name of a figure (letters, digits and _, 24 at the most, and not a name of the goggles')"; return false; }
        out->push_back({ name, n });
        all += n;
        at = e + 1;
    }
    if (all > wire::kValues) { if (why) *why = "its figures are " + std::to_string(all) + " numbers (a vector is three): " + std::to_string(wire::kValues) + " is the most"; return false; }
    return true;
}

std::string pack_shaders(const std::vector<scene3d::ShaderRef>& all) {
    std::string o;
    for (const auto& s : all) {
        std::string v;
        for (const auto& k : s->value) v += (v.empty() ? "" : ",") + k.name + ":" + std::to_string(k.n);
        o += std::to_string(s->pixel.size()) + " " + std::to_string(s->shape.size()) + " " + std::to_string(s->reach) + " " + (s->clear ? "1 " : "0 ") + (v.empty() ? "-" : v) + "\n" + s->pixel + s->shape;
    }
    return o;
}
bool unpack_shaders(const std::string& s, std::vector<std::shared_ptr<scene3d::Shader>>* all) {
    for (size_t at = 0; at < s.size();) {
        const size_t nl = s.find('\n', at);
        if (nl == std::string::npos) return false;
        size_t p = 0, q = 0;
        float reach = 0;
        int clear = 0;
        char v[300];
        if (std::sscanf(s.substr(at, nl - at).c_str(), "%zu %zu %f %d %299s", &p, &q, &reach, &clear, v) != 5 || p > s.size() || q > s.size() || nl + 1 + p + q > s.size()) return false;
        auto o = std::make_shared<scene3d::Shader>();
        o->pixel = s.substr(nl + 1, p);
        o->shape = s.substr(nl + 1 + p, q);
        o->reach = reach;
        o->clear = clear;
        if (!read_shader_values(v, &o->value, nullptr)) return false;
        all->push_back(o);
        at = nl + 1 + p + q;
    }
    return true;
}

// ---- the trial

ShaderTrial::~ShaderTrial() { end(state_); }

void ShaderTrial::end(State s, const std::string& why) {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    if (pid_ > 0) { kill(pid_, SIGKILL); Process::let_go(pid_); }
    pid_ = -1;
    state_ = s;
    if (!why.empty()) why_ = why;
}

void ShaderTrial::start(const std::vector<scene3d::ShaderRef>& all) {
    many_ = all.size();
    const std::string text = pack_shaders(all);
    const int in = Process::memory(text.size(), &text, true);
    int p[2];
    if (in < 0 || pipe(p) < 0) { if (in >= 0) close(in); return end(kFailed, "there is no memory to try its shaders in"); }
    for (int f : p) fcntl(f, F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t a;
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_adddup2(&a, in, 0);
    posix_spawn_file_actions_adddup2(&a, p[1], 1);
    char* const argv[] = { (char*)shader_trial_program.c_str(), (char*)kShaderTrialWord, nullptr };
    pid_t pid = -1;
    // Not with the turn of the thread that starts it: that is the HUD's, which goes before every ordinary program, and
    // a driver that hangs with it leaves the HUD no time to end it. (musl has no such attribute: app/shader_trial does
    // it again, and lets go of the HUD's core, as the first thing.)
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
#ifdef __GLIBC__
    const sched_param plain = {};
    posix_spawnattr_setschedpolicy(&at, SCHED_OTHER);
    posix_spawnattr_setschedparam(&at, &plain);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSCHEDULER);
#endif
    const int err = posix_spawn(&pid, shader_trial_program.c_str(), &a, &at, argv, environ);
    posix_spawnattr_destroy(&at);
    posix_spawn_file_actions_destroy(&a);
    close(in);
    close(p[1]);
    fd_ = p[0];
    if (err) return end(kFailed, "its shaders could not be tried");
    pid_ = pid;
    fcntl(fd_, F_SETFL, O_NONBLOCK);
    till_ = Process::now_ms() + 15000;
    state_ = kRunning;
}

// It says for each: "1 ok 3.21" (nanoseconds for a place), or "2 bad what is wrong"; and "end".
ShaderTrial::State ShaderTrial::poll() {
    if (state_ != kRunning) return state_;
    char b[2048];
    ssize_t k;
    while ((k = read(fd_, b, sizeof(b))) > 0 && said_.size() < 65536) said_.append(b, (size_t)k);
    const bool over = k == 0 || Process::now_ms() > till_;
    size_t nl;
    while ((nl = said_.find('\n')) != std::string::npos) {
        const std::string l = said_.substr(0, nl);
        said_.erase(0, nl + 1);
        int n = 0, at = 0;
        double ns = 0;
        if (l == "end" && ns_.size() == many_) { end(kPassed); return state_; }
        if (std::sscanf(l.c_str(), "%d ok %lf", &n, &ns) == 2 && n == (int)ns_.size() + 1 && std::isfinite(ns) && ns >= 0) {
            ns_.push_back(ns);
            if (ns > kMostNs) {
                which_ = n;
                char w[160];
                std::snprintf(w, sizeof(w), "it is too slow: over the whole picture it would take %.0f ms, and %.0f is the most", ns * 2.0736, kMostNs * 2.0736);
                end(kFailed, w);
                return state_;
            }
        } else if (std::sscanf(l.c_str(), "%d bad %n", &n, &at) == 1 && at) {
            which_ = n;
            end(kFailed, l.substr((size_t)at, 300));
            return state_;
        }   // (anything else is the driver's own chatter)
    }
    if (over) { which_ = std::min((int)many_, (int)ns_.size() + 1); end(kFailed, "the graphics chip's driver could not be made to take it"); }
    return state_;
}

}  // namespace armod
