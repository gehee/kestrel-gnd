// What a mod's own process (modhost/) would be if a mod had taken it over: it answers as it should at first, and then
// writes made-up and broken lines, and figures of all kinds into the memory in common (armod/scene_wire.hpp). Told
// which way by a number the test writes over the one in kWay. For armod_scene_test hostile; nothing in it reaches out of its box.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <unistd.h>

static volatile char kWay[] = "WAY=00000000";
static uint32_t s;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static char in[1 << 16];
static size_t have;
static int line(char* o, size_t n) {
    for (;;) {
        char* nl = memchr(in, '\n', have);
        if (nl) {
            size_t k = (size_t)(nl - in), c = k < n - 1 ? k : n - 1;
            memcpy(o, in, c); o[c] = 0;
            have -= k + 1; memmove(in, nl + 1, have);
            return 1;
        }
        if (have == sizeof(in)) have = 0;
        ssize_t r = read(0, in + have, sizeof(in) - have);
        if (r <= 0) return 0;
        have += (size_t)r;
    }
}
static void out(const char* t) { write(1, t, strlen(t)); }

int main(void) {
    char l[8192];
    unsigned long long files = 0, common = 0;
    unsigned seed = 1;
    if (!line(l, sizeof(l)) || sscanf(l, "H fpvos-host 1 %llu %llu %u", &files, &common, &seed) != 3) return 2;
    seed = (unsigned)strtoul((const char*)kWay + 4, 0, 10);
    s = seed * 2654435761u | 1;
    // (armod/scene_wire.hpp: 16 bytes, three lists of 96 bytes, 1000 things of 192 and 2000 copies of 44, the window)
    uint32_t* m = mmap(0, common, PROT_READ | PROT_WRITE, MAP_SHARED, 5, 0);
    if (m == MAP_FAILED) return 3;
    // 0 to 2: only the memory; 3: only it, with figures that are none; 4: many lines; 5: never loads; 6: some lines
    const unsigned how = seed % 7;
    // What the box is there for: none of it works, and it all goes on.
    ftruncate(5, 10); ftruncate(4, 10);
    if (open("/etc/passwd", O_RDONLY) >= 0 || socket(AF_INET, SOCK_STREAM, 0) >= 0 || syscall(SYS_kill, -1, 0) == 0) out("P the box is open\n");
    if (mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0) != MAP_FAILED) out("P its files can be written\n");
    out("H 1 host\n");
    static const char* const bits[] = { "image", "part", "done", "mesh", "anim", "shader", "1", "2", "0", "-1", "4294967295", "99999999999999", "16", "256", "3", "24", "\"pass\"", "{volume=1e99}", "<1,2,3>", "<nan,1,2>", "@1", "nan", "ring",
                                        "{place={ahead={20,40}}}", "{place={at=<0,0,1>}}", "scene.place", "hud.title", "world.add", "volume", "stop", "start", "update", "radius", "\"", "{", "}", "," };
    static const char kind[] = "KLBUXZACQMNGSPV.HEF!";
    while (line(l, sizeof(l))) {
        if (l[0] != 'E') continue;
        const int load = !strncmp(l, "E load", 6);
        if (load && how != 5) {
            // One proper model, so that lists have something to be of.
            uint8_t* w = (uint8_t*)m + common - (4u << 20);
            float p[9] = { 0, -1, 0, 0, 1, 0, 0, 0, -1 };
            uint32_t ix[3] = { 0, 1, 2 };
            memset(w, 0, 200);
            for (int i = 0; i < 3; i++) memcpy(w + 28 * i, p + 3 * i, 12);
            memcpy(w + 84, ix, 12);
            out("Z part 1 0 -1 4 3 3\n"); line(l, sizeof(l));
            out("Z done 1\n"); line(l, sizeof(l));
            // And one that moves, for the copies and the clips: a joint, two frames, one clip.
            memset(w, 0, 400);
            for (int i = 0; i < 3; i++) { memcpy(w + 28 * i, p + 3 * i, 12); w[96 + 8 * i + 4] = 255; }
            memcpy(w + 84, ix, 12);
            out("Z part 2 0 -1 20 3 3\n"); line(l, sizeof(l));
            for (int f = 0; f < 2; f++) for (int i = 0; i < 12; i++) ((float*)w)[12 * f + i] = i % 5 == 0;
            ((uint32_t*)w)[24] = 0; ((uint32_t*)w)[25] = 2;
            out("Z anim 2 1 2 1\n"); line(l, sizeof(l));
            out("Z done 2\n"); line(l, sizeof(l));
            static const char look[] = "vec4 color(vec2 uv, vec3 normal, float time) { return base * glow; }";
            char sh[80];
            memcpy(w, look, sizeof(look) - 1);
            snprintf(sh, sizeof(sh), "Z shader 1 0 0 1 %d 0 glow:1\n", (int)sizeof(look) - 1);
            out(sh); line(l, sizeof(l));
            out("K start update show pass land\n.\n");
            continue;
        }
        const int n = how <= 3 ? 0 : how == 4 ? 3000 : (int)(rnd() % 3);
        for (int i = 0; i < n; i++) {
            char b[600];
            size_t at = 0;
            // (mostly of the kinds that are taken: a line that is none ends it at once)
            b[at++] = rnd() % 60 ? "LBUPCAGSM"[rnd() % 9] : kind[rnd() % (sizeof(kind) - 1)];
            b[at++] = ' ';
            for (unsigned k = rnd() % 6 + 1; k--;) at += (size_t)snprintf(b + at, sizeof(b) - at - 2, "%s%s", bits[rnd() % (sizeof(bits) / sizeof(bits[0]))], rnd() % 4 ? " " : ",");
            if (rnd() % 200 == 0) b[rnd() % at] = (char)rnd();
            b[at++] = '\n';
            write(1, b, at);
        }
        if (how == 0 || how == 6) {                             // shapes, in the middle of a flight: right ones and wrong ones
            uint8_t* w = (uint8_t*)m + common - (4u << 20);
            for (int i = 0; i < 400; i++) ((uint32_t*)w)[i] = rnd() % 3 ? 0x3f800000u + (rnd() & 0xffffff) : i > 80 ? rnd() % 9 : rnd();
            char b[80];
            snprintf(b, sizeof(b), "Z mesh %u %d %u %u %u\n", rnd() % 4 + 2, (int)(rnd() % 3) - 1, rnd() % 40, rnd() % 40 ? 9u : rnd(), rnd() % 40 ? 9u : rnd());
            if (rnd() % 30 == 0) { out(b); line(l, sizeof(l)); }
        }
        for (int i = 0; i < 4000; i++) {                       // the lists and their number, anything at all
            const uint32_t at = rnd() % ((uint32_t)((common - (4u << 20)) / 4));
            m[at] = how == 3 ? (rnd() & 1 ? 0x7fc00000u : 0xff800000u) : rnd() % 3 ? rnd() : 0x3f800000u + (rnd() & 0x3ffffff);
        }
        for (int i = 0; i < 3 && how != 3; i++) {              // and some that are nearly right: a target on the ground
            uint32_t* o = m + 4 + i * ((96 + 192 * 1000 + 44 * 2000) / 4);
            uint32_t* t = o + 24;
            o[2] = 2;
            float f[16] = { 20, 0, 0, 1, 0, 0, 0, 0, 0, 50, 0, 0, 0, 1, 1, 1 };
            t[0] = 7; t[1] = 1; t[2] = 1 + (rnd() % 2 ? 32 + 64 : 0);
            memcpy(t + 3, f, sizeof(f));
            // The front it comes up behind: as one may be, but for a figure or two.
            float w[19] = { 0, 10, 0, 0, 1, 0, 0, 5, 20, 1, 0, 8, 2, 8, 25, 2, 1, 1, 1 };
            memcpy(o + 4, w, sizeof(w));
            o[4] = rnd() % 8 ? 1 : rnd();
            if (rnd() % 3 == 0) o[5 + rnd() % 18] = rnd() % 2 ? rnd() : 0x7fc00000u;
            // A crowd that plays, wherever its figures say; as a target too, which it cannot be.
            uint32_t* q = t + 48;
            memcpy(q, t, 192);
            q[0] = 8; q[1] = 2; q[2] = 1 + 4 + (rnd() % 2 ? 32 + 64 : 0);
            q[21] = 1; q[22] = 1; q[23] = rnd(); q[24] = rnd() % 2 ? 0x3f800000u : rnd();
            q[25] = rnd() % 40; q[26] = rnd() % 50 ? rnd() % 300 : rnd();
            o[3] = rnd() % 2000;
            // Now and then as many crowds as there can be things, each of them all the copies there can be.
            if (how == 0 && rnd() % 4 == 0) {
                for (int c = 2; c < 1000; c++) { memcpy(t + 48 * c, q, 192); t[48 * c + 25] = 0; t[48 * c + 26] = 2000; }
                o[2] = 1000; o[3] = 2000;
            }
        }
        m[2] = rnd();
        if (how == 2 && rnd() % 100 == 0) for (;;) {}
        if (how == 1 && rnd() % 100 == 0) abort();
        out(".\n");
    }
    return 0;
}
