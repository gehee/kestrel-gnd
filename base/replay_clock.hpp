#pragma once
// Built with KESTREL_AR_REPLAY only (tools/bench/ar_replay_goggles.md): which picture of a file
// played in place of the radio is due when, so that the AR drawn over it is that picture's.
#include <atomic>
#include <cstdint>

namespace base {
struct ReplayClock {
    std::atomic<uint64_t> start_us{ 0 };      // the first picture of this pass was handed over then (0: none yet)
    std::atomic<uint32_t> period_us{ 0 }, pass{ 0 };
    static ReplayClock& get() { static ReplayClock c; return c; }
};
}  // namespace base
