#pragma once
// The AR gates' eye: the direction of travel read from the decoded pictures (ar/flow), on
// a thread of its own so that the picture and the HUD never wait for it. The HUD hands it
// a picture now and then (with its capture time and the gyro's orientation then); it
// shrinks the picture's luma, follows corners from the one before and fits the direction
// of travel; the HUD collects the readings and gives them to the pose (PoseFilter::travel).
// Another of them, given pictures more often, follows the ground (ar/ground) and reads
// printed markers (ar/marker), and finds the place itself, from the same pictures, the flight
// controller's gyro and accelerometer, and the GPS and barometer if the quad has them (ar/vio;
// Session::vio). (ar_together off: with those, only how far off their pose was; Session::correct.)
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "ar/flow.hpp"
#include "ar/session.hpp"
#include "ar/vio.hpp"
#include "hal/grey_scaler.hpp"

struct DecodedUnit;

class ArVision {
public:
    struct Reading {
        double t1, t2;
        ar::Vec3 dir;
        int used;
        double parallax90_deg;
        ar::Quat turn;               // first-from-second camera, as fitted
        double hfov;                 // the lens taken this wide
        bool swims;                  // swim says how each lens about it swims (ar::swim)
        float swim[ar::kSwimN];
    };
    ~ArVision();
    // The tracker's figures. Before the first picture.
    void configure(const ar::VioConfig& c) { flight_.configure(c); }
    // A complete picture to look at: taken only when the thread is idle (false: not taken).
    // keep holds the picture's buffer until it has been read.
    // ground: that is what is done with it, else (null) the direction of travel is read.
    struct Ground {
        ar::Quat q;                        // the pose's then, as the filter has it
        ar::Vec3 p;
        ar::Session::Epoch epoch;
        std::vector<ar::Marker> markers;   // those whose place is known
        double day_m = 1;                  // Session::markers_day_m
    };
    bool submit(const std::shared_ptr<DecodedUnit>& pic, std::shared_ptr<void> keep, double t, const ar::Quat& q,
                double hfov_deg, const Ground* ground);
    // Or the place itself (ar/vio). Given only when idle(): what it is fed is not given twice.
    bool submit(const std::shared_ptr<DecodedUnit>& pic, std::shared_ptr<void> keep, double t, double hfov_deg, ar::VioFeed&& feed,
                const Ground* markers = nullptr);   // with a GPS: the printed markers are read too
    bool idle() const;
    void drain(std::vector<Reading>* out);
    struct Found {
        ar::Correction c;
        ar::Session::Epoch epoch;
        std::vector<ar::Sighting> seen;
    };
    void drain(std::vector<Found>* out);
    struct Place { ar::VioFlight::Out at; std::vector<ar::Sighting> seen; };
    void drain(std::vector<Place>* out);
    void stop();

private:
    struct Job {
        std::shared_ptr<DecodedUnit> pic;
        std::shared_ptr<void> keep;
        double t = 0;
        ar::Quat q;
        double hfov = 134;
        enum { kTravel, kGround, kPlace } what = kTravel;
        Ground g;
        bool markers = false;        // to be looked for
        ar::VioFeed feed;
    };
    bool submit(Job&& j);
    void run();
    // full (or null): twice that size too.
    bool shrink(const Job& j, std::vector<uint8_t>* grey, int* w, int* h, std::vector<uint8_t>* full);
    void follow_ground(const Job& j, const std::vector<uint8_t>* full, const std::vector<uint8_t>& grey, int w, int h);

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::thread th_;
    bool started_ = false, quit_ = false, busy_ = false, have_job_ = false;
    Job job_;
    std::vector<Reading> out_;
    std::vector<Found> found_;
    std::vector<Place> places_;
    // the thread's own
    ar::FlowTracker tracker_;
    ar::GroundTracker ground_;
    ar::MarkerEye markers_;
    ar::VioFlight flight_;
    ar::Session::Epoch epoch_;
    double look_t_ = -1e18, marker_t_ = -1e18;   // a picture last read whole for the markers, and one last seen
    bool have_prev_ = false;
    double prev_t_ = 0;
    ar::Quat prev_q_;
    int map_fails_ = 0;
    bool off_ = false;
    // The decoder's buffers, each mapped once and kept: mapping one for every picture took
    // the process's memory lock again and again, and the HUD's thread waited on it (6
    // pictures a second drawn). Thrown away when the decoder replaces its buffers.
    struct Map { int fd; size_t len; const uint8_t* p; };
    std::vector<Map> maps_;
    uint32_t maps_epoch_ = 0;
    const uint8_t* mapped(int fd, uint32_t epoch, size_t len);
    void unmap_all();
    std::vector<uint8_t> rows_;   // some rows of the picture, copied out to be read
    hal::GreyScaler scaler_;      // or the Rockchip's scaler does it, where it can
    int scaled_ = 0, copied_ = 0; // pictures shrunk by it, and by us, since the last log line
};
