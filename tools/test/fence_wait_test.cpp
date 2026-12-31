// platform/fence_wait.hpp: a HUD picture is handed over once the graphics chip has finished it, however late, and
// not before. A pipe stands in for the fence: it turns readable when something is written.
#include "platform/fence_wait.hpp"

#include <csignal>
#include <cstdio>
#include <pthread.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); bad++; } } while (0)

// The wait on a fence that comes up after `up_ms` (never: -1); how long it took.
static bool wait_for(int up_ms, int limit_ms, double* took) {
    int p[2];
    if (pipe(p)) return false;
    std::thread t([&] { if (up_ms >= 0) { usleep(up_ms * 1000); if (write(p[1], "x", 1) != 1) bad++; } });
    const uint64_t a = get_time_us();
    const bool ok = platform::fence_done(p[0], limit_ms);
    *took = (get_time_us() - a) / 1000.0;
    t.join();
    close(p[0]); close(p[1]);
    return ok;
}

int main() {
    double ms;
    CHECK(wait_for(0, 2000, &ms));
    // Later than the 100 ms after which an unfinished picture used to go out.
    CHECK(wait_for(300, 2000, &ms) && ms >= 295);
    // One that never comes: given up at the limit, and told so.
    CHECK(!wait_for(-1, 150, &ms) && ms >= 145 && ms < 1000);
    // Signals arriving all the while end no wait.
    struct sigaction sa = {};
    sa.sa_handler = [](int) {};
    sigaction(SIGALRM, &sa, nullptr);
    struct itimerval it = { { 0, 20000 }, { 0, 20000 } };
    setitimer(ITIMER_REAL, &it, nullptr);
    CHECK(wait_for(300, 2000, &ms) && ms >= 295);
    CHECK(!wait_for(-1, 150, &ms) && ms >= 145);
    printf("fence_wait_test: %s\n", bad ? "FAILED" : "ok");
    return bad ? 1 : 0;
}
