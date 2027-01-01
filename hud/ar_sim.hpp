#pragma once
// A recorded flight flown again under any AR game: while the gallery plays a DVR video, the AR
// recording made in that flight (ar/session.hpp's .kar, beside the videos) drives a session of its
// own, and what that draws goes over the video. The HUD's side is hud/osd_ar_sim.cpp; no drawing here.
//
// Which recording, and which moment of it: both files name the goggles' running clock now and then
// (the video's "clock" pairs, the .kar's "# clock" lines), so nothing is guessed from the pictures.
//
// The game is played from the take-off on, as if it had been chosen before it: after a jump, or with
// another game, the flight is run through again up to there without drawing, on a thread.
//
// Nothing of it is written anywhere, and the live session knows nothing of it.
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ar/session.hpp"

namespace hud {

// What a video's data track says of its clocks.
struct SimVideo {
    bool screen = false;                              // recorded from the screen: its HUD and AR are in the picture
    std::vector<std::pair<double, double>> goggles;   // its time, the goggles' running clock then
    // One sample of the track.
    void take(const char* json, size_t n);
};
bool read_sim_video(const std::string& path, SimVideo* out, const std::atomic<bool>& stop);

// A .kar in memory, all but the camera's IMU samples (most of it, and nothing plays them).
class SimFlight {
public:
    static constexpr size_t kMostBytes = 96u << 20;
    bool load(const std::string& path, const std::atomic<bool>& stop);
    bool parse(const char* text, size_t n);   // more of it
    void done();

    // Where in it the goggles' clock said g: the time on the recording's own clock, and the place in
    // the file its stretch of that clock begins (it starts over with the air unit). False: not in it.
    bool at(double g, double* t, size_t* from) const;
    // The place just before the first picture later than t, from there on.
    size_t before(size_t from, double t) const;
    // The last arming before a place in the file (0: none).
    size_t armed_before(size_t end) const;
    // What was known of the quad by the end of the stretch that begins there ("": nothing): the line itself.
    const char* learned(size_t from) const;
    // The camera's picture as it was then: its size, and how much of the sensor's width it shows.
    struct Shown { int w = 1920, h = 1080; double share = 1; };
    Shown shown(size_t at) const;
    double first() const { return clock_.empty() ? 0 : clock_.front().goggles; }
    double last() const { return clock_.empty() ? 0 : clock_.back().goggles; }
    bool timed() const { return !clock_.empty(); }
    bool by_picture() const { return by_picture_; }   // flown without a GPS
    bool gates() const { return gates_; }
    const std::string& text() const { return text_; }
    // The time of a line that is a picture's (its gyro; without one, the picture itself); below 0: another.
    double picture(size_t at) const;

private:
    struct Clock { double air, goggles; size_t at; };
    void line(size_t at);
    std::string text_, part_;
    std::vector<Clock> clock_;
    std::vector<size_t> armed_, learned_;
    std::vector<std::pair<size_t, Shown>> shown_;
    bool by_picture_ = false, gates_ = false, gyro_ = false;
};

// The recording of that flight among a folder's: the one whose clock runs through the video, and
// whose goggles were started when the video's were ("" : none).
std::string find_sim_flight(const std::string& ar_dir, const std::string& video_name, const SimVideo& v, const std::atomic<bool>& stop);

class ArSim {
public:
    // What is flown: another one of these, and the flight is run through again.
    struct Play {
        ar::Extras x;
        bool gates = false, signal = false, home = false;
        bool same_flight(const Play& o) const;
    };
    enum class State { Reading, Ready, None };

    // A picture recorded from the screen was captured this much before its clock says (encoded after it
    // was shown: 40 to 57 ms on three stretches of two flights, against the camera's gyro); one of the
    // stream, as it came (not measured: what the encoder and the radio take).
    static constexpr double kScreenLateS = 0.048, kStreamLateS = 0.020;

    // ready: called on its thread when there is something new to draw.
    ArSim(const std::string& video, const std::string& ar_dir, const ar::SessionConfig& c, std::function<void()> ready);
    ArSim(SimVideo v, std::shared_ptr<SimFlight> f, const ar::SessionConfig& c, std::function<void()> ready);   // tests, tools
    ~ArSim();

    State state() const { return state_; }
    std::string why() const;            // None: what is missing
    bool screen() const { return screen_; }
    bool by_picture() const { return by_picture_; }
    bool has_gates() const { return gates_; }
    int percent() const { return percent_; }   // run through, on the way to the picture

    // The scene for the picture at that time of the video, in the camera picture's own pixels (*pic). dress: what may change from picture to
    // picture (colours, the look), set just before. False: not there yet, or the recording has nothing there.
    bool frame(double video_s, const Play& p, const std::function<void(ar::Session&, const SimFlight::Shown&)>& dress, ar::Scene* out, SimFlight::Shown* pic,
               const std::function<void(ar::Session&)>& after = nullptr);   // after: once it is drawn (its sounds)
    // The recording has nothing for the last picture asked for (AR was off then).
    bool outside() const { return outside_; }
    bool armed() const { return armed_; }

    // The recording's time and place for a time of the video.
    bool when(double video_s, double* t, size_t* from) const;

private:
    void run(std::string video, std::string ar_dir);
    void work();
    void open(SimVideo v, std::shared_ptr<SimFlight> f);
    void start_over(const Play& p, size_t from, const SimFlight::Shown& pic);   // under s_mu_
    void feed(size_t end);              // under s_mu_
    double goggles_at(double v) const;

    ar::SessionConfig cfg_;
    std::function<void()> ready_;
    std::atomic<State> state_{ State::Reading };
    std::atomic<bool> stop_{ false }, screen_{ false }, by_picture_{ false }, gates_{ false }, outside_{ false }, armed_{ false };
    std::atomic<int> percent_{ 0 };
    mutable std::mutex why_mu_;
    std::string why_;
    // Set before Ready, never changed after.
    SimVideo video_;
    std::shared_ptr<SimFlight> flight_;

    std::mutex s_mu_;                   // the session: whoever has it plays
    std::unique_ptr<ar::Session> s_;
    Play play_;
    size_t pos_ = 0;                    // the recording is played up to here
    double t_ = -1e18;                  // the last picture drawn
    SimFlight::Shown pic_;
    size_t from_ = 0;                   // the stretch of the clock it is in

    // To be run through up to there, on the thread.
    std::mutex job_mu_;
    std::condition_variable job_;
    bool asked_ = false;
    double ask_v_ = 0;
    Play ask_play_;
    std::thread thread_;
};

}  // namespace hud
