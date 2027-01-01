#pragma once
// What an AR session keeps, in files, and reads again: what was learned of each quad, and for each place flown at its
// signal map, its coins, its play area and its number for the mods. Shared by the receivers that have AR: the VRX Pro
// (hud/osd_ar.cpp) and the DJI Goggles 3 (app/goggles_ar.cpp). Read and written by a thread of its own (hud/ar_files).
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "ar/places.hpp"
#include "ar/session.hpp"
#include "hud/ar_files.hpp"
#include "system/gnd/radio.hpp"

struct ArFollow {
    ar::Session s;
    // The quad: whose file (the air unit's address), and where they are.
    std::string quads_dir, quad_id, model;
    bool nameless = false;           // its address is not for the log
    bool lens_set = false;           // the lens as set (this quad's own, or ar_fov_deg)
    int fov = 0;                     // ar_fov_deg (0: not set)
    ar::QuadOwn own;                 // what is set for this quad alone (the Companion's AR page)
    ar::Learned kept;                // its file as it was read: the lens learned, while its own is used instead
    bool quad_again = false;         // its files were changed from outside: to be read again, on the ground
    double lens_known = 0;           // or as the air unit's camera has it (0: learned)
    double lens_else = 0;            // one whose lens is not known has this, where it cannot be learned (no eye); 0: it is
    // The signal map: a file's, on its way from the files' thread; the link last heard.
    struct Loaded { std::atomic<bool> done{false}; bool found = false; ar::SignalMap::Kept map; };
    std::shared_ptr<Loaded> loading;
    std::string signal_dir;
    uint64_t link_us = 0;
    bool link_gone = false;
    // The coins of Coin Run, likewise.
    struct LoadedCoins { std::atomic<bool> done{false}; bool found = false; ar::CoinRun::Kept coins; };
    std::shared_ptr<LoadedCoins> loading_coins;
    std::string coins_dir;
    struct LoadedPlace { std::atomic<bool> done{false}; ar::Places::Place place; };
    std::shared_ptr<LoadedPlace> loading_place;
    std::shared_ptr<std::atomic<bool>> saving = std::make_shared<std::atomic<bool>>(false);
    // The play area, likewise.
    struct LoadedArea { std::atomic<bool> done{false}; bool found = false; ar::AreaFiles::Kept area; };
    std::shared_ptr<LoadedArea> loading_area;
    std::string areas_dir;
    std::string places_file;          // the fields flown at, by number (ar/places.hpp)
    ArFiles files;
};

// The air unit's address as a file's name ("" for none, or all zeros).
std::string quad_file(const char* mac);
// The quad linked now, each picture.
void follow_quad(ArFollow& a, const char* mac, const std::string& model, const std::string& sensor, double t);
void follow_signal(ArFollow& a, const gnd::LinkStats& link, int air_live_dbm, int warn, double t, bool stale, uint64_t now);
void keep_saves(ArFollow& a);
void follow_mod(ArFollow& a);
void follow_coins(ArFollow& a);
void follow_area(ArFollow& a);
void keep_area(ArFollow& a);
int area_state(const ArFollow& a);
