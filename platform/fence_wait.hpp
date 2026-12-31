#pragma once
// Waiting for the graphics chip to finish a HUD picture, by its native fence
// (a file that turns readable once the work is done).
#include <cerrno>
#include <cstdint>
#include <poll.h>

#include "base/time_util.h"

namespace platform {

// Whether the fence came up within limit_ms. A signal cuts no wait short.
inline bool fence_done(int fd, int limit_ms) {
    const uint64_t end = get_time_us() + (uint64_t)limit_ms * 1000;
    for (;;) {
        const uint64_t now = get_time_us();
        struct pollfd p = { fd, POLLIN, 0 };
        const int r = poll(&p, 1, now < end ? (int)((end - now + 999) / 1000) : 0);
        if (r > 0) return (p.revents & POLLIN) != 0;
        if (r == 0) return false;
        if (errno != EINTR && errno != EAGAIN) return false;
    }
}

}  // namespace platform
