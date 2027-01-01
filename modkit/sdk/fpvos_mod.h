/* SPDX-License-Identifier: MIT (the text: LICENSE beside this file)
 *
 * fpvos_mod.h - fpvOS ModKit: an AR game whose rules are a program ("engine": "program").
 *
 * One header, C99, nothing else to link. In ONE .c file of the mod:
 *
 *     #define FPVOS_MOD_IMPLEMENTATION
 *     #include "fpvos_mod.h"
 *
 * The API is the script API (templates/ar-game/AGENTS.md), event for event and nearly call for call (its AGENTS.md says what is missing):
 * the goggles run the same code for both, so what a script may ask for is what a program may.
 *
 *     static int score;
 *     static void start(void) { score = 0; fm_add("ring", "place={ahead={40,80}}"); }
 *     static void pass(void)  { score++; fm_flash(1, "+1"); fm_add("ring", "place={ahead={40,80}}"); }
 *     static void show(void)  { fm_title("SCORE %d", score); }
 *     int main(void) {
 *         fm_on("start", start); fm_on("pass", pass); fm_on("show", show);
 *         return fm_run();
 *     }
 *
 * The program runs in a box on the goggles: it has no file, no network, no other process and
 * no clock of the day, and only the memory it is given. It talks to the goggles over its
 * standard input and output, which this header does: do not read or write them yourself
 * (fm_print is the way to say something to the checker's list).
 *
 * It must answer each event within a few thousandths of a second. Do long work a piece a picture.
 *
 * Protocol 1. This header is the whole of the other end: see armod/script_game.cpp.
 */
#ifndef FPVOS_MOD_H
#define FPVOS_MOD_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { double x, y, z; } fm_vec;   /* metres: x east, y north, z up, from the take-off */
typedef int fm_thing;                        /* what fm_add gives; 0: none */

#if defined(__GNUC__)
#define FM_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define FM_PRINTF(a, b)
#endif

/* ---- events: mode.start is fm_on("start", fn). "load" runs once, when the mod is chosen. */
void fm_on(const char* event, void (*fn)(void));
int fm_run(void);   /* from main, after the fm_on calls: it returns only when the game is over */

/* The values an event came with (inside its function): pass has the thing;
 * update has dt; hit has the gun, an id and a flag ... as the script's functions do. */
int fm_argc(void);
double fm_arg_num(int i);
int fm_arg_flag(int i);
fm_thing fm_arg_thing(int i);
const char* fm_arg_text(int i);                    /* until the next fm_ call */
double fm_arg_key_num(int i, const char* key);     /* a value that is a table (trick): its t.turns */
const char* fm_arg_key_text(int i, const char* key);

/* ---- what a script reads as drone.speed, field.floor, time.now, settings.<id>, best.value ...
 * by that name. New with each picture. */
int fm_has(const char* name);            /* there is one, and it is not nil */
double fm_num(const char* name);         /* 0 where there is none */
int fm_flag(const char* name);
fm_vec fm_vec3(const char* name);
const char* fm_text(const char* name);   /* "" where there is none; until the next fm_ call */

/* ---- calls. Options and values are written as in a script:
 *     fm_add("ring", "place={ahead={%g,%g}}, radius=3, color=\"warn\"", near, far);
 *     fm_call("hud.sub", "\"RUN OVER\", \"important\"");
 *     n = (int)fm_ask_num("rng.int", "1,6");
 * A thing in them is @ and its number: fm_call("hud.bar", "@%d", ring).  A place is <x,y,z>. */
fm_thing fm_add(const char* kind, const char* options, ...) FM_PRINTF(2, 3);
void fm_call(const char* name, const char* values, ...) FM_PRINTF(2, 3);
double fm_ask_num(const char* name, const char* values, ...) FM_PRINTF(2, 3);
int fm_ask_flag(const char* name, const char* values, ...) FM_PRINTF(2, 3);

/* A thing's own: thing.dist, thing.health = 50, line:lay(). */
double fm_get_num(fm_thing t, const char* key);
int fm_get_flag(fm_thing t, const char* key);
fm_vec fm_get_vec(fm_thing t, const char* key);
void fm_set_num(fm_thing t, const char* key, double v);
void fm_set_flag(fm_thing t, const char* key, int v);
void fm_do(fm_thing t, const char* method, const char* values, ...) FM_PRINTF(3, 4);
double fm_do_num(fm_thing t, const char* method, const char* values, ...) FM_PRINTF(3, 4);
void fm_remove(fm_thing t);

/* The ones every game uses. Text is printf's; quotes in it are looked after. */
void fm_title(const char* text, ...) FM_PRINTF(1, 2);
void fm_sub(const char* text, ...) FM_PRINTF(1, 2);
void fm_flash(int good, const char* text, ...) FM_PRINTF(2, 3);
void fm_bar(double part);                 /* 0 to 1; under 0: none */
void fm_sound(const char* name);          /* "pass", "point", "go" ... */
double fm_rng_unit(void);                 /* use these, not rand(): the same flight then plays the */
double fm_rng_range(double a, double b);  /* same way again, in the checker and in tests           */
int fm_rng_int(int a, int b);
int fm_best_submit(double value);         /* 1: a new best */
void fm_print(const char* text, ...) FM_PRINTF(1, 2);   /* the checker's list; nowhere on the goggles */

#ifdef __cplusplus
}
#endif
#endif /* FPVOS_MOD_H */

#ifdef FPVOS_MOD_IMPLEMENTATION
#ifndef FPVOS_MOD_IMPLEMENTED
#define FPVOS_MOD_IMPLEMENTED

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FM__IN 65536
#define FM__OUT 131072
#define FM__FACTS 160
#define FM__HANDLERS 48
#define FM__ARGS 12

static char fm__in[FM__IN + 1];
static size_t fm__in_n, fm__in_at;
static char fm__out[FM__OUT];
static size_t fm__out_n;
static char fm__later[FM__IN];          /* events that came while an answer was waited for */
static size_t fm__later_n, fm__later_at;
static struct { char key[48]; char val[112]; } fm__fact[FM__FACTS];
static int fm__facts;
static struct { const char* name; void (*fn)(void); } fm__handler[FM__HANDLERS];
static int fm__handlers;
static char fm__args[4096];
static const char* fm__arg[FM__ARGS];
static int fm__argc;
static char fm__answer[1024];
static char fm__scratch[1024];
static int fm__next_thing = 1;

static void fm__die(int code) { _exit(code); }

static void fm__flush(void) {
    size_t at = 0;
    while (at < fm__out_n) {
        const ssize_t k = write(1, fm__out + at, fm__out_n - at);
        if (k <= 0) fm__die(0);   /* the goggles are gone */
        at += (size_t)k;
    }
    fm__out_n = 0;
}

/* One line to the goggles: head, then the printf text. */
static void fm__send(const char* head, const char* tail, const char* fmt, va_list ap) {
    for (int again = 0; again < 2; again++) {
        const size_t room = FM__OUT - fm__out_n;
        size_t n = strlen(head);
        if (n < room) {
            memcpy(fm__out + fm__out_n, head, n);
            if (fmt) {
                va_list c;
                va_copy(c, ap);
                const int k = vsnprintf(fm__out + fm__out_n + n, room - n, fmt, c);
                va_end(c);
                n = k < 0 ? room : n + (size_t)k;
            }
            const size_t t = strlen(tail);
            if (n + t + 1 < room) {
                for (size_t i = fm__out_n; i < fm__out_n + n; i++)
                    if (fm__out[i] == '\n' || fm__out[i] == '\r') fm__out[i] = ' ';   /* a line is a line */
                memcpy(fm__out + fm__out_n + n, tail, t);
                fm__out[fm__out_n + n + t] = '\n';
                fm__out_n += n + t + 1;
                return;
            }
        }
        fm__flush();   /* no room: once more, with all of it */
    }
    fm__die(4);   /* one call longer than a line may be */
}
static void fm__sendf(const char* head, const char* tail, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fm__send(head, tail, fmt, ap);
    va_end(ap);
}

/* The next line from the goggles, ended with a 0. */
static char* fm__line(void) {
    for (;;) {
        char* nl = (char*)memchr(fm__in + fm__in_at, '\n', fm__in_n - fm__in_at);
        if (nl) {
            char* line = fm__in + fm__in_at;
            *nl = 0;
            fm__in_at = (size_t)(nl - fm__in) + 1;
            return line;
        }
        if (fm__in_at) {
            memmove(fm__in, fm__in + fm__in_at, fm__in_n - fm__in_at);
            fm__in_n -= fm__in_at;
            fm__in_at = 0;
        }
        if (fm__in_n >= FM__IN) fm__die(3);
        const ssize_t k = read(0, fm__in + fm__in_n, FM__IN - fm__in_n);
        if (k <= 0) fm__die(0);
        fm__in_n += (size_t)k;
    }
}

/* Where a value ends: at a , or a space outside of "text", { } and < >. */
static const char* fm__end(const char* p, char stop) {
    int deep = 0;
    for (; *p; p++) {
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++)
                if (*p == '\\' && p[1]) p++;
            if (!*p) break;
        } else if (*p == '{' || *p == '<') deep++;
        else if (*p == '}' || *p == '>') deep--;
        else if (*p == stop && deep <= 0) break;
    }
    return p;
}

static void fm__facts_of(const char* p) {
    while (*p) {
        while (*p == ' ') p++;
        const char* eq = strchr(p, '=');
        if (!eq) return;
        const char* e = fm__end(eq + 1, ' ');
        const size_t kn = (size_t)(eq - p), vn = (size_t)(e - eq - 1);
        if (kn < sizeof(fm__fact[0].key) && vn < sizeof(fm__fact[0].val)) {
            int i = 0;
            while (i < fm__facts && (strncmp(fm__fact[i].key, p, kn) || fm__fact[i].key[kn])) i++;
            if (i == fm__facts && fm__facts < FM__FACTS) fm__facts++;
            if (i < fm__facts) {
                memcpy(fm__fact[i].key, p, kn);
                fm__fact[i].key[kn] = 0;
                memcpy(fm__fact[i].val, eq + 1, vn);
                fm__fact[i].val[vn] = 0;
            }
        }
        p = e;
    }
}
static const char* fm__value(const char* name) {
    for (int i = 0; i < fm__facts; i++)
        if (!strcmp(fm__fact[i].key, name)) return fm__fact[i].val;
    return "nil";
}
static const char* fm__unquote(const char* v) {
    char* o = fm__scratch;
    if (*v != '"') { fm__scratch[0] = 0; return fm__scratch; }
    for (v++; *v && *v != '"' && o < fm__scratch + sizeof(fm__scratch) - 1; v++) {
        if (*v == '\\' && v[1]) {
            v++;
            if (*v == 'n') *o++ = '\n';
            else if (*v == 'x' && v[1] && v[2]) { char h[3] = { v[1], v[2], 0 }; *o++ = (char)strtol(h, 0, 16); v += 2; }
            else *o++ = *v;
        } else *o++ = *v;
    }
    *o = 0;
    return fm__scratch;
}
static fm_vec fm__vec(const char* v) {
    fm_vec o = { 0, 0, 0 };
    if (*v != '<') return o;
    char* e = 0;
    o.x = strtod(v + 1, &e);
    if (*e == ',') o.y = strtod(e + 1, &e);
    if (*e == ',') o.z = strtod(e + 1, &e);
    return o;
}
static int fm__true(const char* v) { return !strncmp(v, "true", 4); }

static void fm__event(char* line) {   /* "pass @7,2" */
    char* sp = strchr(line, ' ');
    if (sp) *sp = 0;
    fm__argc = 0;
    fm__args[0] = 0;
    if (sp) {
        strncpy(fm__args, sp + 1, sizeof(fm__args) - 1);
        fm__args[sizeof(fm__args) - 1] = 0;
        char* p = fm__args;
        while (*p && fm__argc < FM__ARGS) {
            fm__arg[fm__argc++] = p;
            char* e = (char*)fm__end(p, ',');
            if (!*e) break;
            *e = 0;
            p = e + 1;
        }
    }
    for (int i = 0; i < fm__handlers; i++)
        if (!strcmp(fm__handler[i].name, line)) { fm__handler[i].fn(); break; }
    fm__sendf(".", "", 0);
    fm__flush();
}

/* The answer to a call that has one. Events that come before it wait for their turn. */
static const char* fm__wait(void) {
    fm__flush();
    for (;;) {
        char* l = fm__line();
        if (l[0] == 'V') {
            strncpy(fm__answer, l[1] ? l + 2 : "", sizeof(fm__answer) - 1);
            fm__answer[sizeof(fm__answer) - 1] = 0;
            return fm__answer;
        }
        if (l[0] == 'F') fm__facts_of(l + 1);
        else if (l[0] == 'E' && l[1] == ' ') {
            const size_t n = strlen(l + 2) + 1;
            if (fm__later_n + n > sizeof(fm__later)) fm__die(5);
            memcpy(fm__later + fm__later_n, l + 2, n);
            fm__later_n += n;
        }
    }
}

void fm_on(const char* event, void (*fn)(void)) {
    if (fm__handlers < FM__HANDLERS) { fm__handler[fm__handlers].name = event; fm__handler[fm__handlers].fn = fn; fm__handlers++; }
}

int fm_run(void) {
    char* l = fm__line();
    if (strncmp(l, "H fpvos-mod ", 12)) return 2;
    fm__sendf("H 1", "", 0);
    fm__out_n--;   /* (the events it has, on the same line) */
    for (int i = 0; i < fm__handlers; i++) fm__sendf(" ", "", "%s", fm__handler[i].name), fm__out_n--;
    fm__out[fm__out_n++] = '\n';
    fm__flush();
    for (;;) {
        if (fm__later_at < fm__later_n) {
            char* e = fm__later + fm__later_at;
            fm__later_at += strlen(e) + 1;
            if (fm__later_at >= fm__later_n) fm__later_at = fm__later_n = 0, fm__event(e);
            else fm__event(e);
            continue;
        }
        l = fm__line();
        if (l[0] == 'F') fm__facts_of(l + 1);
        else if (l[0] == 'E' && l[1] == ' ') fm__event(l + 2);
    }
}

int fm_argc(void) { return fm__argc; }
double fm_arg_num(int i) { return i >= 0 && i < fm__argc ? strtod(fm__arg[i], 0) : 0; }
int fm_arg_flag(int i) { return i >= 0 && i < fm__argc && fm__true(fm__arg[i]); }
fm_thing fm_arg_thing(int i) { return i >= 0 && i < fm__argc && fm__arg[i][0] == '@' ? atoi(fm__arg[i] + 1) : 0; }
const char* fm_arg_text(int i) { return fm__unquote(i >= 0 && i < fm__argc ? fm__arg[i] : ""); }
static const char* fm__key(int i, const char* key) {
    if (i < 0 || i >= fm__argc || fm__arg[i][0] != '{') return "nil";
    const size_t n = strlen(key);
    for (const char* p = fm__arg[i] + 1; *p && *p != '}';) {
        const char* e = fm__end(p, ',');
        if (!strncmp(p, key, n) && p[n] == '=') return p + n + 1;
        p = *e == ',' ? e + 1 : e;
    }
    return "nil";
}
double fm_arg_key_num(int i, const char* key) { return strtod(fm__key(i, key), 0); }
const char* fm_arg_key_text(int i, const char* key) { return fm__unquote(fm__key(i, key)); }

int fm_has(const char* name) { return strncmp(fm__value(name), "nil", 3) != 0; }
double fm_num(const char* name) { return strtod(fm__value(name), 0); }
int fm_flag(const char* name) { return fm__true(fm__value(name)); }
fm_vec fm_vec3(const char* name) { return fm__vec(fm__value(name)); }
const char* fm_text(const char* name) { return fm__unquote(fm__value(name)); }

fm_thing fm_add(const char* kind, const char* options, ...) {
    char head[96];
    const fm_thing t = fm__next_thing++;
    snprintf(head, sizeof(head), "A %d %.40s {", t, kind);
    va_list ap;
    va_start(ap, options);
    fm__send(head, "}", options, ap);
    va_end(ap);
    return t;
}
#define FM__CALL(letter)                                    \
    char head[96];                                          \
    snprintf(head, sizeof(head), letter " %.60s ", name);   \
    va_list ap;                                             \
    va_start(ap, values);                                   \
    fm__send(head, "", values, ap);                         \
    va_end(ap)
void fm_call(const char* name, const char* values, ...) { FM__CALL("C"); }
double fm_ask_num(const char* name, const char* values, ...) { FM__CALL("Q"); return strtod(fm__wait(), 0); }
int fm_ask_flag(const char* name, const char* values, ...) { FM__CALL("Q"); return fm__true(fm__wait()); }
#undef FM__CALL

double fm_get_num(fm_thing t, const char* key) { fm__sendf("G ", "", "%d %.40s", t, key); return strtod(fm__wait(), 0); }
int fm_get_flag(fm_thing t, const char* key) { fm__sendf("G ", "", "%d %.40s", t, key); return fm__true(fm__wait()); }
fm_vec fm_get_vec(fm_thing t, const char* key) { fm__sendf("G ", "", "%d %.40s", t, key); return fm__vec(fm__wait()); }
void fm_set_num(fm_thing t, const char* key, double v) { fm__sendf("S ", "", "%d %.40s %.10g", t, key, v); }
void fm_set_flag(fm_thing t, const char* key, int v) { fm__sendf("S ", "", "%d %.40s %s", t, key, v ? "true" : "false"); }
#define FM__DO(letter)                                              \
    char head[96];                                                  \
    snprintf(head, sizeof(head), letter " %d %.40s ", t, method);   \
    va_list ap;                                                     \
    va_start(ap, values);                                           \
    fm__send(head, "", values, ap);                                 \
    va_end(ap)
void fm_do(fm_thing t, const char* method, const char* values, ...) { FM__DO("M"); }
double fm_do_num(fm_thing t, const char* method, const char* values, ...) { FM__DO("N"); return strtod(fm__wait(), 0); }
#undef FM__DO
void fm_remove(fm_thing t) { fm__sendf("C world.remove ", "", "@%d", t); }

/* printf's text as one "quoted" value, in fm__scratch. */
static const char* fm__quoted(const char* text, va_list ap) {
    char raw[400];
    vsnprintf(raw, sizeof(raw), text, ap);
    char* o = fm__scratch;
    *o++ = '"';
    for (const char* p = raw; *p && o < fm__scratch + sizeof(fm__scratch) - 4; p++) {
        if (*p == '"' || *p == '\\') *o++ = '\\';
        *o++ = *p == '\n' ? ' ' : *p;
    }
    *o++ = '"';
    *o = 0;
    return fm__scratch;
}
void fm_title(const char* text, ...) { va_list ap; va_start(ap, text); const char* q = fm__quoted(text, ap); va_end(ap); fm__sendf("C hud.title ", "", "%s", q); }
void fm_sub(const char* text, ...) { va_list ap; va_start(ap, text); const char* q = fm__quoted(text, ap); va_end(ap); fm__sendf("C hud.sub ", "", "%s", q); }
void fm_flash(int good, const char* text, ...) {
    va_list ap;
    va_start(ap, text);
    const char* q = fm__quoted(text, ap);
    va_end(ap);
    fm__sendf("C hud.flash ", "", "%s,\"%s\"", q, good ? "good" : "bad");
}
void fm_bar(double part) { if (part < 0) fm__sendf("C hud.bar ", "", "nil"); else fm__sendf("C hud.bar ", "", "%.6g", part); }
void fm_sound(const char* name) { fm__sendf("C sound.play ", "", "\"%.24s\"", name); }
double fm_rng_unit(void) { return fm_ask_num("rng.unit", "%s", ""); }
double fm_rng_range(double a, double b) { return fm_ask_num("rng.range", "%.10g,%.10g", a, b); }
int fm_rng_int(int a, int b) { return (int)fm_ask_num("rng.int", "%d,%d", a, b); }
int fm_best_submit(double value) { return fm_ask_flag("best.submit", "%.10g", value); }
void fm_print(const char* text, ...) { va_list ap; va_start(ap, text); fm__send("P ", "", text, ap); va_end(ap); }

#ifdef __cplusplus
}
#endif
#endif /* FPVOS_MOD_IMPLEMENTED */
#endif /* FPVOS_MOD_IMPLEMENTATION */
