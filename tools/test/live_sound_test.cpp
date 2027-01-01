// DISPLAY > HDMI Sound: the resampler (8 kHz to 48 kHz, its step trimmed)
// and the live player's cushion on an output that plays in made-up time -
// steady sound, a microphone clock that runs fast, a stall and its burst,
// sound the link lost, and off. And the same player the way the goggles run
// it: into the one owner of the device (sound/output.hpp), which plays it on -
// late pictures and a stall, by what the device was given to play.
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "sound/live_sound.hpp"

namespace {

int failures = 0;
std::string state;   // the player's, said with a failure
void check(bool ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s%s%s\n", what, state.empty() ? "" : " - ", state.c_str());
        ++failures;
    }
}

// How much of `f` Hz there is in x, as an amplitude.
double tone(const std::vector<int16_t>& x, size_t from, double f, double rate) {
    double re = 0, im = 0;
    for (size_t i = from; i < x.size(); ++i) {
        re += x[i] * std::cos(2 * M_PI * f * double(i) / rate);
        im += x[i] * std::sin(2 * M_PI * f * double(i) / rate);
    }
    return 2 * std::sqrt(re * re + im * im) / double(x.size() - from);
}

// An output that plays 48 frames each ms of the test's time, and stops when
// it runs dry, as the HDMI device does.
struct FakeSink : sound::PcmSink {
    bool opened = false, stopped = false, running = false, refuse = false;
    double queued = 0;
    long peak = 0, opens = 0;
    uint64_t written = 0;
    bool keep = false;             // what it was given, to look through (the left channel)
    std::vector<int16_t> heard;
    bool open() override {
        if (refuse) return false;
        opened = true;
        stopped = running = false;
        queued = 0;
        ++opens;
        return true;
    }
    void close() override { opened = false; }
    bool is_open() const override { return opened; }
    long delay() override { return stopped ? -1 : long(queued); }
    bool restart() override {
        stopped = false;
        return true;
    }
    long write(const int16_t* frames, size_t n) override {
        if (stopped) return -1;
        const long room = buffer_frames() - long(queued);
        const long w = std::min<long>(long(n), room);
        for (long i = 0; keep && i < w; ++i) heard.push_back(frames[2 * i]);
        queued += double(w);
        written += uint64_t(w);
        running = true;
        if (long(queued) > peak) peak = long(queued);
        return w;
    }
    long buffer_frames() const override { return 15360; }
    void play(double ms) {
        if (!opened || !running) return;
        queued -= 48.0 * ms;
        if (queued < 0) {
            queued = 0;
            running = false;
            stopped = true;
        }
    }
};

dvr::rec::AudioMsg message(uint32_t first, int samples) {
    dvr::rec::AudioMsg m;
    m.codec = 3;
    m.first = first;
    m.samples = uint16_t(samples);
    m.codes.assign(size_t(samples) * 3 / 8, uint8_t(0x5a + first % 7));
    return m;
}

// A loud rough tone, 500 Hz: never near nothing for 2 ms unless it stopped.
dvr::rec::AudioMsg loud(uint32_t first, int samples) {
    dvr::rec::AudioMsg m;
    m.codec = 3;
    m.first = first;
    m.samples = uint16_t(samples);
    m.codes.assign(size_t(samples) * 3 / 8, 0);
    for (int i = 0; i < samples; ++i) {
        const int code = ((first + uint32_t(i)) / 8) % 2 ? 3 : 4;
        for (int k = 0; k < 3; ++k)
            if (code >> k & 1) m.codes[size_t(i * 3 + k) / 8] |= uint8_t(1u << ((i * 3 + k) % 8));
    }
    return m;
}

// Gaps one hears in what a device was given from `from` on: stretches of 2 ms
// or more of next to nothing. Their number, and how long they are in all (ms).
struct Gaps { int count = 0; double ms = 0; };
Gaps gaps(const std::vector<int16_t>& x, size_t from) {
    Gaps g;
    size_t run = 0;
    for (size_t i = from; i <= x.size(); ++i) {
        if (i < x.size() && std::abs(int(x[i])) < 40) { ++run; continue; }
        if (run >= 96) { ++g.count; g.ms += double(run) / 48; }
        run = 0;
    }
    return g;
}

// The player through `ms` of time in 1 ms steps: a message of 80 samples
// each `every_ms` (the microphone's 10 ms, by its own clock), a tick each 2.
// late(i): how much later than that message i comes (ms); those after it
// wait for it, as pictures do. joined: not on a device of its own but as the
// goggles run it - into the output that owns the device (Output::live()),
// which is ticked beside it and plays on what it is given; the tone is the
// loud one, and the device keeps what it got.
struct Run {
    FakeSink sink;
    sound::Output output{sink};
    const bool joined;
    sound::PcmSink& to;            // what the player writes to: its cushion
    sound::LivePlayer player;
    double t = 0, next_msg = 0, last_came = 0;
    uint32_t sample = 0, index = 0;
    std::function<double(uint32_t)> late;
    explicit Run(bool join = false) : joined(join), to(join ? static_cast<sound::PcmSink&>(output.live()) : sink), player(to) {
        sink.keep = join;
    }
    dvr::rec::AudioMsg next() {
        const auto m = joined ? loud(sample, 80) : message(sample, 80);
        sample += 80;
        return m;
    }
    void go(double ms, double every_ms, bool on = true, bool sending = true) {
        const double end = t + ms;
        for (; t < end; t += 1.0) {
            sink.play(1.0);
            if (sending) {
                while (std::max(last_came, next_msg + (late ? late(index) : 0.0)) <= t) {
                    last_came = std::max(last_came, next_msg + (late ? late(index) : 0.0));
                    player.push(next());
                    ++index;
                    next_msg += every_ms;
                }
            } else {
                next_msg = t + 1.0;
            }
            if (long(t) % 2 == 0) {
                player.tick(on, uint64_t(t * 1000.0) + 1);
                if (joined) output.tick(uint64_t(t * 1000.0) + 1);
            }
        }
    }
    long cushion_ms() {
        const auto st = player.stats();
        char b[160];
        snprintf(b, sizeof b, "cushion %ld ms of %d, trim %+.3f%%, ran out %llu, dropped %llu, muted %d", to.delay() / 48,
                 st.target_ms, st.trim * 100, (unsigned long long)st.dry, (unsigned long long)st.dropped, int(st.muted));
        state = b;
        return to.delay() * 1000 / sound::PcmSink::kRate;
    }
};

}  // namespace

int main() {
    using sound::LivePlayer;
    using sound::Resampler;
    // The resampler: a 1 kHz tone at 8 kHz comes out a 1 kHz tone at 48 kHz,
    // six samples for one, its image at 7 kHz far below it.
    {
        std::vector<int16_t> in(8000), out;
        for (size_t i = 0; i < in.size(); ++i) in[i] = int16_t(10000 * std::sin(2 * M_PI * 1000 * double(i) / 8000));
        Resampler r;
        for (size_t i = 0; i < in.size(); i += 80) r.run(in.data() + i, 80, Resampler::kStep, out);
        check(out.size() >= 47990 && out.size() <= 48010, "six samples out for one in");
        const double at1k = tone(out, 480, 1000, 48000), at7k = tone(out, 480, 7000, 48000);
        check(at1k > 9500 && at1k < 10500, "the tone comes out as loud as it went in");
        check(at7k < at1k / 200, "its image at 7 kHz is 46 dB under it");
        // Trimmed half a percent: that many fewer samples, the tone that much higher.
        std::vector<int16_t> fast;
        Resampler t;
        for (size_t i = 0; i < in.size(); i += 80) t.run(in.data() + i, 80, Resampler::kStep * 1.005, fast);
        check(std::labs(long(out.size()) - long(fast.size()) - 239) <= 2, "a trim of 0.5% gives 0.5% fewer samples");
        // Fed in pieces of any size, the same samples.
        std::vector<int16_t> pieces;
        Resampler p;
        for (size_t i = 0; i < in.size();) {
            const size_t n = std::min<size_t>(1 + i % 97, in.size() - i);
            p.run(in.data() + i, n, Resampler::kStep, pieces);
            i += n;
        }
        check(pieces == out, "the same out however the input is cut up");
    }
    const long least = LivePlayer::kMinMs, slack = LivePlayer::kSlackMs;
    // Steady sound: it starts once a whole second came, then plays on the
    // shortest cushion - nothing dropped, never out.
    {
        Run r;
        r.go(900, 10.0);
        check(r.player.stats().muted && r.player.stats().played == 0, "not played before a whole second came");
        r.go(9100, 10.0);
        const auto s = r.player.stats();
        check(r.sink.opens == 1, "the output opened once");
        check(!s.muted && s.mutes == 0, "steady sound: playing");
        check(s.dry == 0 && s.dropped == 0, "steady sound: never out, nothing dropped");
        check(s.target_ms == least && std::labs(r.cushion_ms() - least) <= 10, "steady sound: on the shortest cushion");
        check(s.played > 48 * 8700 && s.played < 48 * 9100, "steady sound: played from its second second on");
        check(r.sink.peak <= (least + slack + 12) * 48, "steady sound: the cushion never long");
    }
    // The microphone's clock 0.2% fast for two minutes: the trim takes it,
    // the cushion stays where it is and nothing is dropped.
    {
        Run r;
        r.go(120000, 10.0 / 1.002);
        const auto s = r.player.stats();
        check(s.dry == 0 && s.dropped == 0 && s.mutes == 0, "a fast microphone clock: never out, nothing dropped");
        check(s.target_ms == least && std::labs(r.cushion_ms() - least) <= 15, "a fast microphone clock: the cushion held");
        check(s.trim > 0.001 && s.trim <= LivePlayer::kMaxTrim, "a fast microphone clock: played that much faster");
    }
    // ... and 0.2% slow.
    {
        Run r;
        r.go(120000, 10.0 * 1.002);
        const auto s = r.player.stats();
        check(s.dry == 0 && s.dropped == 0 && s.mutes == 0, "a slow microphone clock: never out, nothing dropped");
        check(s.target_ms == least && std::labs(r.cushion_ms() - least) <= 15, "a slow microphone clock: the cushion held");
        check(s.trim < -0.001, "a slow microphone clock: played that much slower");
    }
    // Pictures that come unevenly - every fifth 25 ms late: the cushion runs
    // out a few times, grows until it does not, and stays there. Then they
    // come evenly again, and it shortens by itself.
    {
        Run r;
        r.late = [](uint32_t i) { return i % 5 == 4 ? 25.0 : 0.0; };
        r.go(30000, 10.0);
        const auto mid = r.player.stats();
        check(mid.dry >= 1 && mid.target_ms > least, "late pictures: the cushion grew");
        check(mid.target_ms <= LivePlayer::kMaxMs, "late pictures: not past its longest");
        r.go(30000, 10.0);
        const auto s = r.player.stats();
        check(s.dry == mid.dry, "late pictures: then it never ran out again");
        check(s.mutes == 0, "late pictures: not muted for it");
        r.late = nullptr;
        r.go(240000, 10.0);
        check(r.player.stats().target_ms < s.target_ms, "even pictures again: the cushion shortens");
        check(r.player.stats().dry == s.dry, "... without running out");
    }
    // The link stalls for 150 ms, then all of it comes at once: silence
    // under the gap, the burst's excess dropped, the cushion not left long.
    {
        Run r;
        r.go(3000, 10.0);
        const auto before = r.player.stats();
        r.go(150, 10.0, true, false);
        check(r.sink.is_open() && r.sink.delay() >= 0, "a stall: the output kept running");
        check(r.player.stats().silence > before.silence && r.player.stats().dry == before.dry + 1, "a stall: on silence");
        for (int i = 0; i < 15; ++i) r.player.push(r.next());   // the 150 ms that were held back
        r.go(30, 10.0);
        const auto after = r.player.stats();
        check(after.dropped > 0, "a burst after a stall: its excess dropped");
        check(r.cushion_ms() <= after.target_ms + slack + 12, "a burst after a stall: the cushion not left long");
        check(!after.muted, "a short stall: not muted");
        r.go(3000, 10.0);
        check(std::labs(r.cushion_ms() - r.player.stats().target_ms) <= 10, "after a stall: the cushion at its target again");
    }
    // The same as the goggles run it: the player writes into the output that
    // owns the device, and the output plays on. Even pictures first: nothing
    // to hear but the tone, on the shortest cushion.
    {
        Run r(true);
        r.go(3000, 10.0);
        const size_t from = r.sink.heard.size();
        r.go(27000, 10.0);
        const auto s = r.player.stats();
        const Gaps g = gaps(r.sink.heard, from);
        printf("live_sound_test: through the output, even pictures: ran out %llu times, cushion of %d ms, %d gaps heard\n",
               (unsigned long long)s.dry, s.target_ms, g.count);
        check(!s.muted && s.dry == 0 && s.dropped == 0 && s.target_ms == least, "through the output, steady sound: never out, the shortest cushion");
        check(std::labs(r.cushion_ms() - least) <= 10, "through the output, steady sound: the cushion at its target");
        check(g.count == 0, "through the output, steady sound: no gap heard");
        check(r.output.stats().dry == 0, "through the output, steady sound: the device never ran dry");
    }
    // Every fifth picture 25 ms late, through the output: the player must
    // see its cushion run out though the device is kept playing, grow it,
    // and then no gap is heard any more.
    {
        Run r(true);
        r.late = [](uint32_t i) { return i % 5 == 4 ? 25.0 : 0.0; };
        r.go(30000, 10.0);
        const auto mid = r.player.stats();
        const size_t from = r.sink.heard.size();
        r.go(30000, 10.0);
        const auto s = r.player.stats();
        const Gaps g = gaps(r.sink.heard, from);
        r.cushion_ms();
        printf("live_sound_test: through the output, every fifth picture 25 ms late: ran out %llu times, cushion of %d ms, then in 30 s "
               "%d gaps heard (%.0f ms)\n", (unsigned long long)s.dry, s.target_ms, g.count, g.ms);
        check(mid.dry >= 1 && mid.target_ms > least, "through the output, late pictures: the cushion grew");
        check(mid.target_ms <= LivePlayer::kMaxMs, "through the output, late pictures: not past its longest");
        check(s.dry == mid.dry && s.mutes == 0, "through the output, late pictures: then it never ran out again");
        check(g.count == 0, "through the output, late pictures: then no gap is heard");
        r.late = nullptr;
        r.sink.keep = false;
        r.go(240000, 10.0);
        check(r.player.stats().target_ms < s.target_ms, "through the output, even pictures again: the cushion shortens");
        check(r.player.stats().dry == s.dry, "... without running out");
    }
    // A resend now and then - every 20th picture 40 ms late.
    {
        Run r(true);
        r.late = [](uint32_t i) { return i % 20 == 19 ? 40.0 : 0.0; };
        r.go(30000, 10.0);
        const auto mid = r.player.stats();
        const size_t from = r.sink.heard.size();
        r.go(30000, 10.0);
        const auto s = r.player.stats();
        const Gaps g = gaps(r.sink.heard, from);
        r.cushion_ms();
        printf("live_sound_test: through the output, every 20th picture 40 ms late: ran out %llu times, cushion of %d ms, then in 30 s "
               "%d gaps heard (%.0f ms)\n", (unsigned long long)s.dry, s.target_ms, g.count, g.ms);
        check(mid.dry >= 1 && mid.target_ms > least, "through the output, a resend now and then: the cushion grew");
        check(s.dry == mid.dry && g.count == 0, "through the output, a resend now and then: then no gap is heard");
    }
    // A stall of 150 ms and its burst, through the output.
    {
        Run r(true);
        r.go(3000, 10.0);
        const auto before = r.player.stats();
        r.go(150, 10.0, true, false);
        check(r.to.is_open() && r.sink.is_open() && r.sink.delay() >= 0, "through the output, a stall: the device kept running");
        r.cushion_ms();
        check(r.player.stats().silence > before.silence && r.player.stats().dry == before.dry + 1, "through the output, a stall: on silence");
        for (int i = 0; i < 15; ++i) r.player.push(r.next());
        r.go(30, 10.0);
        const auto after = r.player.stats();
        check(after.dropped > 0, "through the output, a burst after a stall: its excess dropped");
        check(r.cushion_ms() <= after.target_ms + slack + 12, "through the output, a burst after a stall: the cushion not left long");
        check(!after.muted, "through the output, a short stall: not muted");
        r.go(3000, 10.0);
        check(std::labs(r.cushion_ms() - r.player.stats().target_ms) <= 10, "through the output, after a stall: the cushion at its target again");
    }
    // A link that carries half the sound: muted within a second and a bit,
    // nothing played while it lasts; back a second after it is whole again.
    {
        Run r;
        r.go(3000, 10.0);
        check(!r.player.stats().muted, "a good link: playing");
        for (int i = 0; i < 30; ++i) r.go(100, 10.0, true, i % 2 == 0);   // 3 s, every other 100 ms gone
        const auto bad = r.player.stats();
        check(bad.muted && bad.mutes == 1, "a link that carries half the sound: muted");
        for (int i = 0; i < 10; ++i) r.go(100, 10.0, true, i % 2 == 0);
        check(r.player.stats().played == bad.played, "muted: nothing played");
        check(r.sink.is_open() && r.sink.delay() >= 0, "muted: the output kept running on silence");
        r.go(700, 10.0);
        check(r.player.stats().muted, "whole again for less than a second: still muted");
        r.go(600, 10.0);
        check(!r.player.stats().muted && r.player.stats().played > bad.played, "a whole second: playing again");
        r.go(2000, 10.0);
        check(r.player.stats().mutes == 1, "... and it stays");
    }
    // Sound the link lost: counted, and played on from what came next.
    {
        Run r;
        r.go(2000, 10.0);
        r.sample += 800;   // 100 ms never came
        r.go(2000, 10.0);
        const auto s = r.player.stats();
        check(s.lost == 800, "lost sound counted");
        check(!s.muted && std::labs(r.cushion_ms() - s.target_ms) <= 10, "lost sound: the cushion at its target");
    }
    // Off: the output closed; on again: opened again. An output that is not
    // there is asked for again each second, not each tick.
    {
        Run r;
        r.go(2000, 10.0);
        r.go(500, 10.0, false);
        check(!r.sink.is_open(), "off: the output closed");
        r.go(1000, 10.0);
        check(r.sink.is_open() && r.sink.opens == 2, "on again: opened again");
        check(std::labs(r.cushion_ms() - r.player.stats().target_ms) <= 10, "on again: the cushion at its target");
        Run none;
        none.sink.refuse = true;
        none.go(3500, 10.0);
        check(!none.sink.is_open() && none.player.stats().played == 0, "no output: nothing played");
        none.sink.refuse = false;
        none.go(1500, 10.0);
        check(none.sink.is_open() && none.player.stats().played > 0, "an output that appears is taken within a second");
    }
    if (failures) return 1;
    printf("live_sound_test: ok\n");
    return 0;
}
