/* Programs that speak to the goggles in ways the kit's own never do, one for each MODE: the test
 * (armod_box_test) runs each and looks at what the goggles' side made of it. They write their lines
 * themselves, without the kit. Made up; nothing real in it. */
#include <string.h>
#include <time.h>
#include <unistd.h>

/* One line of the goggles', a byte at a time (nothing of the next one is taken). Its first letter; 0: no more. */
static char line_in(void) {
    char c, first = 0;
    for (;;) {
        if (read(0, &c, 1) != 1) return 0;
        if (c == '\n') return first ? first : ' ';
        if (!first) first = c;
    }
}
static void say(const char* s) { (void)!write(1, s, strlen(s)); }
static void rest(long ms) { struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&ts, 0); }

#if MODE == 1   /* done with every event before it is told of it, and then it reads one line every few ms */
int main(void) {
    static char dots[40000];
    if (!line_in()) return 1;
    say("H 1 update show\n");
    for (size_t i = 0; i < sizeof(dots); i += 2) { dots[i] = '.'; dots[i + 1] = '\n'; }
    (void)!write(1, dots, sizeof(dots));
    while (line_in()) rest(4);
    return 0;
}
#elif MODE == 2   /* a hello that names one event fifty thousand times */
int main(void) {
    static char hello[4 + 5 * 50000 + 1];
    if (!line_in()) return 1;
    memcpy(hello, "H 1", 3);
    size_t n = 3;
    for (int i = 0; i < 50000; i++) { memcpy(hello + n, " show", 5); n += 5; }
    hello[n++] = '\n';
    for (size_t at = 0; at < n;) {
        const ssize_t k = write(1, hello + at, n - at);
        if (k <= 0) return 1;
        at += (size_t)k;
    }
    for (char c; (c = line_in()) != 0;)
        if (c == 'E') say(".\n");
    return 0;
}
#elif MODE == 3   /* a kind's name with bytes in it that are no letters: an escape, a return, a bell */
int main(void) {
    if (!line_in()) return 1;
    say("H 1 load\n");
    for (char c; (c = line_in()) != 0;)
        if (c == 'E') say("A 1 \033[31mdoor\r\a\x01 {}\n.\n");
    return 0;
}
#endif
