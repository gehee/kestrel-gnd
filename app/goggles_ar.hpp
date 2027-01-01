#pragma once
// AR on the DJI Goggles 3: the VRX Pro's engine, games and panel (ar/, armod/, hud/ar_*, ui/ar_launcher), drawn by the
// processor (render/soft_mesh) as the goggles' chip has no graphics for us. Made when HUD > AR Games is turned on and gone
// when it is turned off: off, nothing of it is in memory.
//
// It has a thread of its own. A picture of the AR is drawn for a picture of the video still on its way to the screen, and
// put up with it: when that is, is known from the ones before. While it draws, the screen's layer is its own, the HUD in
// it; else the HUD has it (present()).
//
// What the VRX Pro has and this has not: the eye (hud/ar_vision), so a place by GPS and barometer only and no games
// indoors; a page for the courses (the row goes from one to the next); recordings of the flight; the games' sounds.
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/goggles.h"
#include "ar/quad_check.hpp"
#include "base/fc_answers.hpp"
#include "hud/ar_game_options.hpp"
#include "hud/ar_maps.hpp"
#include "hud/ar_view.hpp"
#include "msp/msp_osd.hpp"
#include "system/air/unit.hpp"
#include "system/gnd/radio.hpp"
#include "ui/ar_launcher.hpp"

// HUD > AR Games.
inline constexpr Setting<bool> goggles_ar_setting{"goggles_ar", false};

class GogglesAr {
public:
    // dir: where its files go, made when one is written.
    GogglesAr(const kg_goggles_config& c, Settings& settings, MspOsd& fc, const std::string& assets, const std::string& dir);
    ~GogglesAr();

    // All of this from the UI's thread.
    struct Now {
        bool linked = false;
        uint32_t peer = 0;
        gnd::LinkStats link;
        int live_dbm = 0, warning = 0, share = 0;      // share: of the sensor's width in this mode's picture, percent; 0: not said
        int arm = -1;
        float ui_scale = 1;
        bool may_draw = false;                         // the live picture is all there is on the screen, and whole
        bool stats_page = false, tricks_card = false;
        const air::UnitState* unit = nullptr;
    };
    void tick(const Now& n, uint64_t now);
    void shown(const kg_goggles_shown& s);
    // What changed of the HUD: to the screen, or into the AR's next picture. whole: it stays as it is until the next call.
    void present(const uint32_t* px, const kg_rect* changed, int n);

    bool apply(const std::string& id, int value);      // false: not one of the AR's
    bool take_leave() { return std::exchange(leave_, false); }   // the panel is to be closed: a play area is made from the live picture
    void fill(kestrel_ui::ArLauncher* out, uint64_t now);
    bool making() const { return power_ && area_ == 2; }
    std::shared_ptr<const armod::Library> mods() const;
    bool wanted() const;                               // the air unit is to poll the flight controller for it
    void corner(bool undo) { command(undo ? "area undo" : "area corner"); }

private:
    struct State;
    struct Words;
    struct Shot { uint64_t shown, capture; };
    bool command(const std::string& cmd);              // takes mu_
    void load();
    void options_take();
    void play(int which);
    void play_mod(const std::string& id);
    void stop(int which);
    bool option(const std::string& id, int value);
    void next_course();
    ArChoice choice() const;
    void run();
    void picture(uint64_t target, uint64_t up, bool draw);
    void feed(uint64_t now, double t, const air::UnitState& u);
    void compose(const ArView* v, float scale, bool stats, bool tricks);
    void release();

    const kg_goggles_config c_;
    Settings& settings_;
    MspOsd& fc_;
    const std::string assets_, dir_;

    mutable std::mutex mu_;                            // the session, and what is chosen
    std::unique_ptr<State> s_;
    std::shared_ptr<const armod::Library> mods_;
    ArGameOptions options_;
    ArMaps maps_;
    ArGameOptions::Values values_;
    ar::RoomSize room_;
    bool gates_ = false, signal_ = false, home_ = false, map_ = false, ceiling_ = false;
    std::atomic<bool> power_{false};
    int game_ = 0, ceiling_m_ = 0, gyro_ = 0, style_ = 0;
    std::string mod_, reply_;
    std::atomic<int> area_{0};
    Now now_;
    air::UnitState unit_;
    std::vector<Shot> shots_;                          // the last ones shown, by the air unit's clock and ours
    int64_t air_minus_ground_ = 0;
    ar::PictureClock pclock_;
    std::atomic<uint64_t> sei_us_{0};                  // an answer of the flight controller's last came in the video
    ar::AnswerRate answers_;                           // and how often its gyro comes so (the drawing thread's)
    std::atomic<double> answers_hz_{-1};
    void answer(const base::FcAnswer& q, uint64_t now);

    // The panel's, the UI's thread alone.
    bool leave_ = false;
    uint64_t link_us_ = 0, open_us_ = 0, area_ask_us_ = 0, said_us_ = 0;
    std::string said_;
    kestrel_ui::ArStrip strip_;

    std::mutex layer_;                                 // the screen's layer, and the HUD's picture
    bool owns_ = false, whole_ = false;
    const uint32_t* px_ = nullptr;
    std::vector<kg_rect> dirty_;
    std::unique_ptr<Words> words_;

    std::mutex wake_mu_;
    std::condition_variable wake_;
    std::atomic<bool> quit_{false};
    std::thread thread_;
};
