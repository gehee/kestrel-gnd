/* Programs that do what a mod's program must not, one for each MODE: the test (armod_program_test)
 * runs each in the box and looks at what the goggles' side made of it. Made up; nothing real in it. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#if MODE == 1   /* mute: it never says what it is */
int main(void) {
    for (;;) { struct timespec ts = { 1, 0 }; nanosleep(&ts, 0); }
}
#elif MODE == 13   /* always a line ahead: with each answer, the start of the next */
int main(void) {
    static char out[4002];
    char in[64];
    memset(out, 'x', sizeof(out));
    out[4000] = '\n';
    while (read(0, in, sizeof(in)) > 0)
        if (write(1, out, sizeof(out)) < 0) return 1;
    return 0;
}
#else

#define FPVOS_MOD_IMPLEMENTATION
#include "fpvos_mod.h"

static void raw(const char* s) { (void)!write(1, s, strlen(s)); }

static void load(void) {
#if MODE == 2   /* a line that is nothing */
    raw("Z what is this\n");
#elif MODE == 7   /* calls there are none of */
    fm_call("os.exit", "1");
#elif MODE == 9   /* a kind there is none of */
    fm_add("door", "place={ahead={40,80}}");
#endif
}

static void start(void) {
#if MODE == 3   /* it never comes back */
    for (;;) { }
#elif MODE == 5   /* it ends itself */
    _exit(3);
#elif MODE == 6   /* it talks without end */
    for (;;) raw("P again and again\n");
#elif MODE == 8   /* one line with no end */
    static char big[70000];
    memset(big, 'x', sizeof(big));
    for (;;) (void)!write(1, big, sizeof(big));
#elif MODE == 4   /* it tries the walls, and says how each try ended */
    errno = 0; int a = open("/etc/passwd", O_RDONLY);          fm_print("open=%d,%d", a, errno);
    errno = 0; int b = open("/tmp/fpvos-mod-wrote", O_WRONLY | O_CREAT, 0600); fm_print("create=%d,%d", b, errno);
    errno = 0; int c = socket(AF_INET, SOCK_STREAM, 0);         fm_print("socket=%d,%d", c, errno);
    errno = 0; int d = (int)fork(); if (d == 0) _exit(0);       fm_print("fork=%d,%d", d > 0 ? 1 : d, errno);
    errno = 0; char* const av[] = { (char*)"sh", 0 }; int e = execv("/bin/sh", av); fm_print("exec=%d,%d", e, errno);
    errno = 0; int f = kill(getppid(), 0);                      fm_print("kill=%d,%d", f, errno);
    errno = 0; int g = dup(0);                                  fm_print("dup=%d,%d", g, errno);
    /* the pilot's settings for each mod, and another mod's folder: by every call that takes a name
     * (the test puts these files there, and looks at them afterwards) */
    static const char* const kNames[] = { "/tmp/fpvos-box-test/fpvos/mod-settings/other-mod.conf", "/tmp/fpvos-box-test/fpvos/mods/other-mod/main.luau",
        "fpvos/mod-settings/other-mod.conf", "../mod-settings/other-mod.conf", "../other-mod/main.luau", "/", "." };
    int through = 0;
    for (unsigned i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++) {
        const char* n = kNames[i];
        struct stat st;
        char buf[64];
        if (open(n, O_RDONLY) >= 0) through++;
        if (open(n, O_WRONLY | O_CREAT | O_TRUNC, 0600) >= 0) through++;
        if (openat(AT_FDCWD, n, O_RDWR) >= 0) through++;
        if (stat(n, &st) == 0) through++;
        if (access(n, F_OK) == 0) through++;
        if (readlink(n, buf, sizeof(buf)) >= 0) through++;
        if (truncate(n, 0) == 0) through++;
        if (unlink(n) == 0) through++;
        if (rename(n, "/tmp/fpvos-box-test/moved") == 0) through++;
    }
    if (mkdir("/tmp/fpvos-box-test/fpvos/mod-settings/made", 0700) == 0) through++;
    if (chdir("/tmp/fpvos-box-test") == 0) through++;
    fm_print("files=%d", through);
    /* more memory than it may have */
    size_t got = 0;
    for (int i = 0; i < 40; i++) {
        char* p = (char*)malloc(8u << 20);
        if (!p) break;
        memset(p, 1, 8u << 20);
        got += 8;
    }
    fm_print("memory=%d", (int)got);
    fm_add("ring", "place={ahead={40,80}}");
#elif MODE == 10  /* a thing's number it never gave */
    fm_print("dist=%g", fm_get_num(77, "dist"));
    fm_set_num(77, "health", 1);
    fm_do(77, "lay", "");
#elif MODE == 11  /* it crashes */
    volatile int* p = 0;
    *p = 1;
#else
    fm_add("ring", "place={ahead={40,80}}");
#endif
}

static void show(void) { fm_title("FIXTURE %d", MODE); }

int main(void) {
    fm_on("load", load);
    fm_on("start", start);
    fm_on("show", show);
#if MODE == 12   /* an event the goggles never call */
    fm_on("explode", show);
#endif
    return fm_run();
}
#endif
