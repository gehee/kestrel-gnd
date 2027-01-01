#pragma once
// The HUD's settings (see Setting, base/settings.hpp).

#include "base/settings.hpp"
#include "ui/settings.hpp"   // the UI's own: the style, theme, clock, scale

namespace hud::setting {

// HUD Style while the receiver is ANALOG, apart from HD's (the UI's
// hud_overlay): 0 OFF, 1 CANOPY (the signal and the channel in panels at the
// bottom), 2 WINGS (at the sides, in the bars beside a 4:3 picture).
inline constexpr Setting<int> hud_analog{"hud_analog", 1};
// AR panel > AR Gates: race gates drawn into the picture, anchored to the flight controller's GPS
// (ar/, hud/osd_ar.cpp). ar_fov_deg: the lens's horizontal field of view, degrees, for the
// whole width of the sensor; 0: learned from the picture as the quad flies (ar/calib).
// AR on at all (Up and Down on the live picture, ui/ar_launcher.hpp): off, what is chosen below stays
// chosen, and comes back with it.
inline constexpr Setting<bool> ar_on{"ar_on", true};
inline constexpr Setting<bool> ar_gates{"ar_gates", false};
// AR panel > Signal Map: the video link's strength over the field, as dots in the air
// (ar/signal_map). ar_signal_dir: the maps kept, a file for each place a quad was flown
// from (where the pilot stood is in it); delete one to have it made again.
inline constexpr Setting<bool> ar_signal{"ar_signal", false};
inline constexpr Setting<std::string> ar_signal_dir{"ar_signal_dir", "/etc/kestrel/ar_signal"};
// AR panel > Home Point: where Betaflight has home, marked in the picture (ar/home).
inline constexpr Setting<bool> ar_home{"ar_home", false};
// AR panel > Ghost Quad and Pace Rabbit: the best lap of the course out flown again beside you, as it
// was and that many percent faster (0: none) (ar/race's mate_at).
inline constexpr Setting<bool> ar_ghost{"ar_ghost", false};
inline constexpr Setting<int> ar_rabbit{"ar_rabbit", 0};
// AR Gates > Ghost Lines: the way the last flights went, so many of them (0: none, 3 at most) (ar/ghost_lines).
inline constexpr Setting<int> ar_lines{"ar_lines", 0};
// AR panel > Pop-up Gates, Coin Run, Freestyle Playground (its key is still ar_tower), Air Race, Bando, Snake, Floating Island, Lockdown, Sky Canyon (ar/games): one of them or AR Gates at a
// time. ar_area_m: how far from the take-off they put anything, where no play area has been flown
// round (AR panel > Play Area, ar/area). ar_areas_dir: those, a file for each field, ar_coins_dir: the coins and the
// best times kept, a file for each place (where the pilot stood is in it).
inline constexpr Setting<bool> ar_popup{"ar_popup", false};
// It and Lockdown by the picture (ar::Room): gates a whoop flies through and machines to shoot at, close by.
// ar_room_m: the room's side in metres, the quad taking off in the middle of one with its nose to the
// other, and nothing is put outside it; 0, a room whose size is not known; -1, outdoors: all of it larger and farther off.
// For quads without a GPS: one with it is outdoors by itself (ar::RoomSize).
inline constexpr Setting<int> ar_room_m{"ar_room_m", 0};
inline constexpr Setting<bool> ar_coins{"ar_coins", false};
inline constexpr Setting<bool> ar_tower{"ar_tower", false};
inline constexpr Setting<bool> ar_air_race{"ar_air_race", false};
inline constexpr Setting<int> ar_air_race_level{"ar_air_race_level", 0};   // 0 easy, 1 medium, 2 hard (ar::AirRace::Level)
inline constexpr Setting<int> ar_race_gap_pct{"ar_race_gap_pct", 100};   // how far apart its gates are, % of the level's own
inline constexpr Setting<bool> ar_bando{"ar_bando", false};
inline constexpr Setting<bool> ar_snake{"ar_snake", false};
inline constexpr Setting<bool> ar_sky_rock{"ar_sky_rock", false};   // Worlds (which one: its option World), under the name its first world had
inline constexpr Setting<bool> ar_lockdown{"ar_lockdown", false};
// A game of its own before Worlds: read once, and then Worlds is on with that world (OSD::ar_load).
inline constexpr Setting<bool> ar_canyon{"ar_canyon", false};
// How loud the games are, over HDMI (sound/game_sound): 0 off, 1 low, 2 medium, 3 high.
inline constexpr Setting<int> ar_sounds{"ar_sounds", 2};
// Mods (fpvOS ModKit, armod/): the AR game that is on, of those the pilot put on, by its id ("": none of them;
// the ones that came with the goggles are the settings above). The pilot's mods, of every kind, are kept in the
// folder fpvos/mods on the SD card, which an update of fpvOS does not touch; mods_dir is the goggles' own
// memory, where one is put only while there is no card to write on, and from where it is moved to the card
// when there is. What a game's options are set to: a file for each in fpvos/mod-settings there, and
// "mod_<its id>_<the option's id>" here.
// Before fpvOS ModKit the two places were ar-mods on the card and /etc/kestrel/ar_mods: what is found there is
// taken over, once (armod::adopt_mods).
inline constexpr Setting<std::string> ar_mod{"ar_mod", ""};
inline constexpr Setting<std::string> mods_dir{"mods_dir", "/etc/kestrel/mods"};
inline constexpr const char* kModsOnCard = "fpvos/mods";
inline constexpr const char* kModSettingsOnCard = "fpvos/mod-settings";   // what is chosen for each game, a file each (hud/ar_game_options.hpp)
inline constexpr const char* kModContentOnCard = "fpvos/mod-content";     // the pilot's maps for them (hud/ar_maps.hpp)
inline constexpr const char* kModSavesOnCard = "fpvos/mod-saves", *kModSavesDir = "/etc/kestrel/mod-saves";   // what the mods keep from one flight to the next (armod/saves.hpp)
inline constexpr const char* kPlacesFile = "/etc/kestrel/ar_places.txt";   // the fields flown at, by number (ar/places.hpp)
inline constexpr const char* kModsOnCardBefore = "ar-mods";
inline constexpr const char* kModsDirBefore = "/etc/kestrel/ar_mods";
inline constexpr Setting<int> ar_canyon_no{"ar_canyon_no", 0};   // the canyon's number in Worlds, 1 to 999 (ar::Canyon::ask); 0, another each flight
inline constexpr Setting<int> ar_area_m{"ar_area_m", 120};
inline constexpr Setting<std::string> ar_areas_dir{"ar_areas_dir", "/etc/kestrel/ar_areas"};
inline constexpr Setting<std::string> ar_coins_dir{"ar_coins_dir", "/etc/kestrel/ar_coins"};
// AR panel > Ceiling (ar/ceiling), and its height, m above the take-off: 0 the country's
// (region/height_limits.cpp).
inline constexpr Setting<bool> ar_ceiling{"ar_ceiling", false};
inline constexpr Setting<int> ar_ceiling_m{"ar_ceiling_m", 0};
// AR panel > Mini-map (ar/minimap).
inline constexpr Setting<bool> ar_map{"ar_map", false};
// The place found from the picture and Betaflight's gyro and accelerometer (ar/vio) instead of
// GPS and barometer, for Lockdown and Pop-up Gates: 0 never, 1 unless it has them (ar::PlaceBy), 2 always
// (to try it on a quad that has them).
inline constexpr Setting<int> ar_no_gps{"ar_no_gps", 1};
// Which gyro turns the AR view: 0 the camera's, or the flight controller's where it has none;
// 1 the camera's; 2 the flight controller's (ar::GyroFrom).
inline constexpr Setting<int> ar_gyro{"ar_gyro", 0};
inline constexpr Setting<int> ar_fov_deg{"ar_fov_deg", 0};
// What was learned of each quad, a file for each air unit: delete one to have it learned again.
inline constexpr Setting<std::string> ar_quads_dir{"ar_quads_dir", "/etc/kestrel/ar_quads"};
// The courses, each a file in ar_courses_dir (ar/library); ar_course is the older single
// course file, brought in as a course of its own once. ar_course_id: the one last raced.
inline constexpr Setting<std::string> ar_course{"ar_course", "/etc/kestrel/ar_course.txt"};
inline constexpr Setting<std::string> ar_courses_dir{"ar_courses_dir", "/etc/kestrel/ar_courses"};
inline constexpr Setting<std::string> ar_course_id{"ar_course_id", ""};
// Each AR session recorded to the card (DVR folder, ar/<date>-<time>.kar): what the gates
// were drawn from, in metres from the first fix, for tools/ar_replay.
inline constexpr Setting<bool> ar_record{"ar_record", true};
// The AR gates' place and heading from the Kalman filter (ar/pose_ekf.cpp) instead of the
// trackers; and that filter moved by an accelerometer (Betaflight's, ar::PoseConfig::ekf_fc_accel)
// instead of its model of how a multirotor flies. Both on: the steadiest against the 12-07
// flights' picture-only reference (as PoseConfig's own defaults).
inline constexpr Setting<bool> ar_ekf{"ar_ekf", true};
inline constexpr Setting<bool> ar_ekf_accel{"ar_ekf_accel", true};
// North from the picture (hud/ar_vision, ar/flow): the direction of travel seen in the
// decoded pictures against the GPS velocity. ar_vision_hz: how many pictures a second it
// looks at (each with the one it looked at before).
// On the VRX Pro (quad on the bench): 10 pairs a second, about 80 ms each on one of the
// two middle processors at low priority, the HUD and the video at their full rates.
inline constexpr Setting<bool> ar_vision{"ar_vision", true};
inline constexpr Setting<int> ar_vision_hz{"ar_vision_hz", 10};
// One tracker of the place from the picture, Betaflight's gyro and accelerometer, the GPS and the
// barometer together (ar/vio). False: GPS and barometer first, the picture correcting them
// (ar/ground), as before.
inline constexpr Setting<bool> ar_together{"ar_together", true};
// That tracker finds the ground as one plane too, outdoors with a GPS (ar/vio): it holds the height and
// the level better, and what stands on the ground is put there (Session::seat_all). False: the ground
// is as high as the take-off everywhere, as before.
inline constexpr Setting<bool> ar_ground_plane{"ar_ground_plane", true};
// Heights from Betaflight's barometer. False: from the GPS alone, to see what the barometer is good
// for; from the next arming.
inline constexpr Setting<bool> ar_baro{"ar_baro", true};
// The place found with the picture (ar/vio), and set right by printed markers
// (ar/marker): how many pictures a second, 0 to leave it off. ar_marker_mm: the side of the
// markers' black square (670: on an A0 sheet).
// On the VRX Pro's processor, 30 a second: about 7 ms each the way before, and what
// reading the picture takes.
inline constexpr Setting<int> ar_ground_hz{"ar_ground_hz", 30};
inline constexpr Setting<int> ar_marker_mm{"ar_marker_mm", 670};
// Every sample of the camera's IMU recorded too (.kar I lines, 1000 a second): for
// looking into its accelerometer. Betaflight's (B lines) is recorded whenever it comes.
inline constexpr Setting<bool> ar_record_imu{"ar_record_imu", true};
// The AR's glows, how much they cover as well as add light, percent: 0 is light added alone
// (alpha 0, premultiplied), which the VRX Pro's display dropped though its DVR showed it - the
// racing line, the gates' inner rings, the pass's streaks were not seen in the goggles.
inline constexpr Setting<int> ar_glow_alpha{"ar_glow_alpha", 50};
// How much of the picture the walls of Bando, Floating Island and Sky Canyon cover, % of what they do by themselves (SceneState::cover).
inline constexpr Setting<int> ar_walls_pct{"ar_walls_pct", 100};
// Four patches over the picture to see which of them the screen shows: 1 light added alone,
// 2 light with half its alpha, 3 covering, 4 the racing line's colour added alone.
inline constexpr Setting<bool> ar_test_patches{"ar_test_patches", false};
// How far up the air unit's camera is tilted on the airframe, degrees: found
// at each arming, saved for the next flight.
inline constexpr Setting<int> imu_cam_tilt_deg{"imu_cam_tilt_deg", 0};
// DISPLAY > Picture Scale (percent); UI Scale is the UI's (ui/settings.hpp).
inline constexpr Setting<int> picture_scale{"picture_scale", 100};
// The menu's background clip, the canopy's antialiased edges, 4x MSAA.
inline constexpr Setting<bool> bg_video_enabled{"bg_video_enabled", true};
inline constexpr Setting<bool> hud_feather{"hud_feather", true};
inline constexpr Setting<bool> hud_msaa{"hud_msaa", false};
// The OSD at all, its plane's z-position, its stats period (ms), and the
// stats on the console.
inline constexpr Setting<int> enable_osd{"enable_osd", 1};
inline constexpr Setting<int> osd_zpos{"osd_zpos", 2};
inline constexpr Setting<int> osd_refresh{"osd_refresh", 1000};
inline constexpr Setting<bool> stats{"stats", false};

}  // namespace hud::setting
