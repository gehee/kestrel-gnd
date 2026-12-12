#pragma once
// DISPLAY > Refresh Sync LEAD: the screen leads and the camera follows - for a
// screen whose own timing cannot be moved (it blanks on NUDGE and on FOLLOW).
// The air unit holds its camera's frames on a grid we give it on its own
// clock (kestrel-air's KA_CMD_CAM_LOCK: a frame's length and one capture time
// on it); this works that grid out, from what each picture already carries -
// its capture stamp on the air unit's clock - and where it was ready here in
// our screen's refresh.
//
// For a picture captured c after a grid point and ready x after a vblank,
// x - c is where it would have been ready had it been captured on the grid:
// that does not depend on where the camera is, only on the way here (the
// link, the decoder) and on how our vblanks lie against the grid. So
//  - the grid's place comes from those, as NUDGE finds the vblank's
//    (lock_target.hpp): the commit deadline just after the pictures;
//  - the grid's frame is our refresh on the air unit's clock: the two clocks
//    differ by some tens of ppm, and x - c against a fixed grid drifts by just
//    that. Read once a second, followed slowly.
// The camera's own place on the grid (how well the air unit holds it) is seen
// here too: held() once its captures are on it.
//
// Pure logic, so it is tested without a display or a radio
// (tools/test/lead_lock_test.cpp).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

#include "display/lock_target.hpp"

namespace display {

class LeadLock {
  public:
    struct Config {
        double cutoff_us = 1300;        // how long before a vblank a picture has to be ready
        // The pictures looked at for the grid's place. The 1-3% that come late
        // decide it, so 2 s (one or two of them) swung it back and forth by
        // hundreds of us a pass once the camera could catch up fast (a 60 fps
        // camera at 60.1 on a 120.192 Hz screen, 2026-12-03): 10 s of the same
        // pictures, replayed, half as many past the deadline (1.6 -> 0.8%)
        // for 0.4 ms more wait, the grid moving a seventh as much.
        double window_us = 10e6;
        size_t min_samples = 50;
        // A better place by less than this much expected wait is not worth a
        // move: more than the screen's own locks take (kLockStayUs), as the
        // camera catches up with a grid that moved earlier only slowly - a few
        // us a frame, what its sensor's fastest rate leaves.
        double stay_us = 150;
        double creep_min_us = 0.5;      // the grid comes earlier at least this fast, us a frame
        // The air clock's rate against ours: a reading a second, the last 40,
        // from 10 on. Crystals: never more than this apart.
        double rate_window_s = 40;
        size_t rate_min = 10;
        double max_ppm = 300;
        double dead_ppm = 3;            // an estimate this near the frame in use is not followed
        double slew_ppm = 2;            // the frame moves this much a pass at most
        // Said again when the air unit's copy would be this far out by the
        // next keep-alive, at most every min_gap_us; and every keepalive_us
        // whatever (kestrel-air lets go after 30 s without a word).
        double say_us = 20;
        double min_gap_us = 250000;
        double keepalive_us = 5e6;
        // The camera counts as on the grid within lock_us, and off it past
        // unlock_us (the grid moving by a millisecond does not unlock it).
        double lock_us = 500;
        double unlock_us = 2000;
    };
    // What the air unit is told: a frame of the grid (us x 256) and the low 32
    // bits of a capture time on it (us, its clock). period_q8 0: nothing yet.
    struct Request {
        uint32_t period_q8 = 0, anchor = 0;
    };

    LeadLock() = default;
    explicit LeadLock(Config c) : c_(c) {}

    void reset() {
        raw_.clear();
        since_ = 0;
        have_ = false;
        held_ = false;
        said_ = Request{};
        said_t_ = 0;
        rate_reset();
        follow_err_ = wait_us_ = late_ = 0;
    }

    // A picture: ready at t_us (our clock), x_us after the vblank before it;
    // captured at air_cap_us on the air unit's clock.
    void add(uint64_t t_us, uint64_t air_cap_us, double x_us) {
        if (!air_cap_us) return;
        // Its clock started over (the air unit rebooted), or a gap: from scratch.
        if (!raw_.empty() && (air_cap_us <= raw_.back().cap || air_cap_us - raw_.back().cap > 1000000)) reset();
        raw_.push_back({t_us, air_cap_us, x_us});
        since_++;
        while (!raw_.empty() && (double)(t_us - raw_.front().t) > c_.window_us) raw_.pop_front();
        if (have_) rate_note(t_us, air_cap_us, x_us);
    }

    // Every few vblanks: our screen's refresh (us), the refreshes a camera
    // frame takes (1; 2 for a 60 fps camera on a 120 Hz screen), the vblank
    // wanted aim_us earlier than the best (Sync Margin: negative), and how
    // much the camera can gain on the grid, us a frame (what its fastest rate
    // leaves over ours). true: request() is to be said to the air unit (again).
    bool update(uint64_t now_us, double refresh_us, int k, double aim_us, double catchup_us) {
        const int since = since_;
        since_ = 0;
        if (refresh_us <= 0 || k < 1) return false;
        if (std::fabs(refresh_us - P_) > 0.01 || k != k_) {
            reset();
            P_ = refresh_us;
            k_ = k;
        }
        if (raw_.size() < c_.min_samples) return false;
        const double cap_last = (double)raw_.back().cap;
        if (!have_) {
            T0_ = T_ = k_ * P_;
            E0_ = E_ = cap_last;
            have_ = true;
        }
        // The frame: toward the air clock's own measure of our refresh.
        double est;
        if (rate_estimate(&est)) {
            const double dead = c_.dead_ppm * 1e-6 * T0_, slew = c_.slew_ppm * 1e-6 * T0_;
            if (chasing_ || std::fabs(est - T_) > dead) {
                const double d = std::clamp(est - T_, -slew, slew);
                chasing_ = std::fabs(est - T_) > slew;
                E_ += std::round((cap_last - E_) / T_) * T_;   // the grid's point nearest now stays put
                T_ += d;
            }
        }
        // The grid's place: the vblank is where it is, so the grid moves the
        // other way - captures g earlier, as the vblank g later.
        u_.clear();
        for (const Raw &r : raw_) u_.push_back(lock_mod(r.x - lock_mod((double)r.cap - E_, T_), P_));
        double g = lock_wrap(
            lock_target(u_, P_, c_.cutoff_us, lock_mod(aim_us, P_), &wait_us_, &late_, c_.stay_us) - aim_us, P_);
        // Later, the camera falls back at once (60 us a frame). Earlier, it
        // can only catch up by what its fastest rate leaves: with the camera
        // on the grid, the grid moves no faster than half of that, so the
        // camera stays on it - a jump would leave it late for seconds, or
        // send it round a whole frame. (A grid a picture or two late in the
        // last 2 s pushed back comes forward again like this.)
        if (g > 0 && held_) g = std::min(g, std::max(0.5 * catchup_us, c_.creep_min_us) * since);
        if (g != 0) {
            E_ -= g;
            lock_cost(u_, P_, c_.cutoff_us, lock_mod(g, P_), &wait_us_, &late_);   // the figures there
        }
        // Where the camera is on it: the last half second's captures.
        err_.clear();
        for (auto it = raw_.rbegin(); it != raw_.rend() && (double)(raw_.back().t - it->t) <= 500000; ++it)
            err_.push_back(lock_wrap((double)it->cap - E_, T_));
        std::nth_element(err_.begin(), err_.begin() + err_.size() / 2, err_.end());
        follow_err_ = err_[err_.size() / 2];
        if (std::fabs(follow_err_) < c_.lock_us) held_ = true;
        else if (std::fabs(follow_err_) > c_.unlock_us) held_ = false;

        // What to say: the grid's point nearest the last capture.
        const double Eq = E_ + std::round((cap_last - E_) / T_) * T_;
        Request r;
        r.period_q8 = (uint32_t)std::llround(T_ * 256);
        r.anchor = (uint32_t)(uint64_t)std::llround(Eq);
        bool say = !said_.period_q8;
        if (!say) {
            const double since = (double)(now_us - said_t_);
            // How far the air unit's copy is from ours now, and by the next
            // keep-alive at its frame.
            const double off = std::fabs(lock_wrap(Eq - said_E_, said_T_));
            const double drift = std::fabs(T_ - said_T_) / T_ * c_.keepalive_us;
            say = since >= c_.keepalive_us || (since >= c_.min_gap_us && off + drift >= c_.say_us);
        }
        if (say) {
            said_ = r;
            said_t_ = now_us;
            said_E_ = Eq;
            said_T_ = r.period_q8 / 256.0;
        }
        return say;
    }

    Request request() const { return said_; }
    bool held() const { return held_; }
    bool started() const { return have_; }
    double frame_us() const { return T_; }                       // the grid's frame, the air unit's clock
    double clock_ppm() const { return have_ ? (T_ / T0_ - 1) * 1e6 : 0; }   // its clock against ours
    double follow_err_us() const { return follow_err_; }         // its captures from the grid (> 0 late)
    double grid_us() const { return E_; }                         // a capture time on the grid (its clock)
    double wait_us() const { return wait_us_; }                   // the expected wait for a vblank
    double late() const { return late_; }                         // the share of pictures past the deadline
    size_t pictures() const { return raw_.size(); }
    double window_s() const { return c_.window_us / 1e6; }        // the time those pictures span

  private:
    struct Raw {
        uint64_t t, cap;
        double x;
    };
    struct Reading {
        double t, phi;
    };

    void rate_reset() {
        hist_.clear();
        bin_n_ = 0;
        bin_c_ = bin_s_ = 0;
        bin_t_ = 0;
        have_m_ = false;
        chasing_ = false;
    }
    // x - c against the first grid (E0, T0), which never moves: a second's
    // worth averaged round the circle (the arrivals spread by milliseconds,
    // a refresh is 8), unwrapped from the one before.
    void rate_note(uint64_t t_us, uint64_t cap, double x) {
        const double s = lock_mod(x - lock_mod((double)cap - E0_, T0_), P_), a = 2 * M_PI * s / P_;
        if (!bin_n_) bin_t_ = t_us;
        bin_c_ += std::cos(a);
        bin_s_ += std::sin(a);
        bin_n_++;
        if (t_us - bin_t_ < 1000000) return;
        if (bin_n_ >= 20) {
            const double m = lock_mod(std::atan2(bin_s_, bin_c_) * P_ / (2 * M_PI), P_);
            if (have_m_) {
                const double d = lock_wrap(m - last_m_, P_);
                // A jump (the way here changed: another MCS, another frame
                // mode) says nothing of the clocks: readings start over.
                if (std::fabs(d) > P_ / 8) hist_.clear();
                else phi_ += d;
            } else {
                phi_ = m;
                have_m_ = true;
            }
            last_m_ = m;
            hist_.push_back({(double)t_us / 1e6, phi_});
            while (hist_.back().t - hist_.front().t > c_.rate_window_s) hist_.pop_front();
        }
        bin_n_ = 0;
        bin_c_ = bin_s_ = 0;
    }
    // Our refresh on the air unit's clock, k of them: the readings fall by
    // (T - T0) a frame, us a second / 1e6 of the frame. The median of the
    // slopes between every two readings (a step in them moves it little).
    bool rate_estimate(double *T) {
        if (hist_.size() < c_.rate_min) return false;
        slopes_.clear();
        for (size_t i = 0; i < hist_.size(); i++)
            for (size_t j = i + 1; j < hist_.size(); j++)
                if (hist_[j].t - hist_[i].t >= 3) slopes_.push_back((hist_[j].phi - hist_[i].phi) / (hist_[j].t - hist_[i].t));
        if (slopes_.size() < c_.rate_min) return false;
        std::nth_element(slopes_.begin(), slopes_.begin() + slopes_.size() / 2, slopes_.end());
        const double b = slopes_[slopes_.size() / 2];   // us a second
        const double lim = c_.max_ppm * 1e-6;
        *T = T0_ * (1 - std::clamp(b * 1e-6, -lim, lim));
        return true;
    }

    Config c_;
    std::deque<Raw> raw_;
    double P_ = 0;
    int k_ = 0;
    bool have_ = false;
    double T0_ = 0, E0_ = 0;            // the first grid: the rate's reference
    double T_ = 0, E_ = 0;              // the grid now
    bool held_ = false, chasing_ = false;
    int since_ = 0;                     // pictures since the last update
    double follow_err_ = 0, wait_us_ = 0, late_ = 0;
    Request said_;
    uint64_t said_t_ = 0;
    double said_E_ = 0, said_T_ = 0;
    // The rate's readings.
    std::deque<Reading> hist_;
    int bin_n_ = 0;
    double bin_c_ = 0, bin_s_ = 0;
    uint64_t bin_t_ = 0;
    bool have_m_ = false;
    double last_m_ = 0, phi_ = 0;
    std::vector<double> u_, err_, slopes_;
};

}  // namespace display
