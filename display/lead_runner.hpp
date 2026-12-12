#pragma once
// DISPLAY > Refresh Sync LEAD, the same on every display: the screen leads and
// the air unit's camera follows (base/camera_lead.hpp, kestrel-air's
// KA_CMD_CAM_LOCK). A display feeds it at each vblank the pictures ready since
// the one before - when each was ready here, and its capture stamp on the air
// unit's clock - and its refresh and the camera's frame; this works out the
// camera's grid (display/lead_lock.hpp), says it to the air unit through
// g_camera_lead, and lets the camera go when LEAD stops. The VRX Pro's display
// lock (display/display_lock.cpp) and the AR9311 screen
// (display/ar9311_screen.cpp) both run it.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <unistd.h>
#include <vector>

#include "base/camera_lead.hpp"
#include "display/lead_lock.hpp"
#include "display/lock_target.hpp"

namespace display {

class LeadRunner {
  public:
    struct Arrival { uint64_t t_us, air_cap_us; };
    // The camera has to be able to gain on its grid, so the screen this much
    // slower, at least, than the fastest the camera goes (2.5 us a frame at 120).
    static constexpr double kHeadroom = 300e-6;

    // cutoff_us: how long before a vblank a picture has to be ready to go up
    // in it. tag: the log lines' start ("display lock", "screen lock").
    LeadRunner(double cutoff_us, const char* tag) : lead_(config(cutoff_us)), tag_(tag) {}
    ~LeadRunner() {
        stop();
        if (trace_) fclose(trace_);
    }

    // Whether LEAD can hold with a refresh of Pm and a camera frame of Pc (us):
    // an air unit that holds its camera to a grid (its info's camlock=), the
    // refresh a whole multiple of the camera's frame rate - the camera is moved
    // by a fraction of a percent, not to another rate - and kHeadroom slower
    // than the fastest that camera goes. If not, why.
    static bool usable(double Pm, double Pc, const char** why) {
        if (Pm <= 0 || Pc <= 0) { *why = "waiting for the camera's frame rate"; return false; }
        const double fastest = g_camera_lead_mfps.load(std::memory_order_relaxed) / 1000.0;
        if (fastest <= 0) { *why = "this air unit does not hold its camera to a screen"; return false; }
        const double k = std::round(Pc / Pm);
        if (k < 1 || std::fabs(Pc - k * Pm) > 0.01 * Pc) {
            *why = "the refresh is not a whole multiple of the camera's frame rate";
            return false;
        }
        if (1e6 / (k * Pm) > fastest * (1 - kHeadroom)) { *why = "the screen is faster than the camera goes"; return false; }
        return true;
    }

    bool running() const { return running_; }
    // The camera on its grid now; if not, why ("" while running and held).
    bool held() const { return held_; }
    const char* why() const { return why_; }

    // At each vblank vb while LEAD runs: the pictures ready since the last one
    // (in: each ready before vb), the refresh Pm and the camera's frame Pc
    // (us), aim_us earlier than the least expected wait (Sync Margin), now.
    void vblank(uint64_t vb, const std::vector<Arrival>& in, double Pm, double Pc, double aim_us, uint64_t now) {
        // The refresh held as it was at the start: LeadLock starts over at any
        // change of it, and a display that measures its refresh (the AR9311s:
        // no fixed period, its clock trimmed) reads it a fraction of a us apart
        // each pass. A real change (another mode) is percents. What is left
        // over, LeadLock takes as the clocks' rate, as a crystal's.
        if (!Pm_ || std::fabs(Pm - Pm_) > Pm_ * 5e-4) Pm_ = Pm;
        Pm = Pm_;
        if (!running_) {
            running_ = true;
            lead_.reset();
            frames_ = 0;
            vb_prev_ = 0;
            held_ = false;
            why_ = "waiting for the camera's capture stamps";
            said_ = "";
            printf("%s: on (LEAD: the screen left alone, the air unit's camera held to its refresh)\n", tag_);
            fflush(stdout);
        }
        if (now >= trace_t_ + 1000000) {
            // Tests: with /tmp/kg-lead-trace there, each picture (A ready-us
            // cap-us x-us) and each pass (U now-us refresh-us k catchup-us
            // grid-us err-us said held) into /tmp/kg-lead.trace.
            trace_t_ = now;
            const bool on = access("/tmp/kg-lead-trace", F_OK) == 0;
            if (on && !trace_) trace_ = fopen("/tmp/kg-lead.trace", "w");
            if (!on && trace_) { fclose(trace_); trace_ = nullptr; }
        }
        if (vb_prev_)
            for (const Arrival& a : in) {
                const double x = lock_mod((double)a.t_us - (double)vb_prev_, Pm);
                lead_.add(a.t_us, a.air_cap_us, x);
                if (trace_)
                    fprintf(trace_, "A %llu %llu %.1f\n", (unsigned long long)a.t_us, (unsigned long long)a.air_cap_us, x);
            }
        vb_prev_ = vb;
        if (++frames_ < 10) return;
        frames_ = 0;
        const double k = std::max(1.0, std::round(Pc / Pm));
        const double fastest = g_camera_lead_mfps.load(std::memory_order_relaxed) / 1000.0;
        // What the camera can gain on the grid, us a frame.
        const double catchup = fastest > 0 ? k * Pm - 1e6 / fastest : 0;
        const bool said = lead_.update(now, Pm, (int)k, aim_us, catchup);
        if (said) {
            const LeadLock::Request r = lead_.request();
            g_camera_lead.store((uint64_t)r.period_q8 << 32 | r.anchor, std::memory_order_relaxed);
            g_camera_lead_seq.fetch_add(1, std::memory_order_relaxed);
        }
        if (trace_)
            fprintf(trace_, "U %llu %.3f %d %.2f %.1f %.1f %d %d\n", (unsigned long long)now, Pm, (int)k, catchup,
                    lead_.grid_us(), lead_.follow_err_us(), said, lead_.held());
        held_ = lead_.held();
        const char* st = held_ ? nullptr
                       : lead_.started() ? "bringing the camera into step"
                       : "waiting for the camera's capture stamps";
        why_ = st;
        if (st != said_) {
            said_ = st;
            printf("%s: %s\n", tag_, st ? st : "in step");
            fflush(stdout);
        }
        if (lead_.started() && now >= log_t_ + 5000000) {
            if (log_t_)
                printf("%s: expected wait %.2f ms, %.1f%% past the deadline (%zu pictures in %.0f s), the camera %+.0f us "
                       "from its grid, a frame of %.3f us on its clock (%+.1f ppm from ours)\n",
                       tag_, lead_.wait_us() / 1000, lead_.late() * 100, lead_.pictures(), lead_.window_s(),
                       lead_.follow_err_us(), lead_.frame_us(), lead_.clock_ppm());
            fflush(stdout);
            log_t_ = now;
        }
    }

    // LEAD over (turned off, another value, not usable any more): the camera
    // back at its own rate (said once).
    void stop() {
        if (g_camera_lead.exchange(0, std::memory_order_relaxed) != 0)
            g_camera_lead_seq.fetch_add(1, std::memory_order_relaxed);
        if (!running_) return;
        running_ = false;
        held_ = false;
        Pm_ = 0;
        lead_.reset();
        said_ = "";
        log_t_ = 0;
    }

  private:
    static LeadLock::Config config(double cutoff_us) {
        LeadLock::Config c;
        c.cutoff_us = cutoff_us;
        return c;
    }
    LeadLock lead_;
    const char* tag_;
    bool running_ = false, held_ = false;
    const char* why_ = nullptr;
    const char* said_ = "";
    uint64_t vb_prev_ = 0, log_t_ = 0, trace_t_ = 0;
    double Pm_ = 0;   // the refresh held (vblank)
    int frames_ = 0;
    FILE* trace_ = nullptr;
};

}  // namespace display
