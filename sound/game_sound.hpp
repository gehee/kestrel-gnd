#pragma once
// The AR games' sound on this receiver: the sounds of the mod that is on, made on a thread of their own
// before they are wanted, and played over HDMI (sound/output). The beeper has no part in it.
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "sound/output.hpp"
#include "sound/pcm_out.hpp"
#include "sound/screen_sound.hpp"
#include "synth/sound_set.hpp"

namespace sound {

class GameSound {
public:
    static constexpr uint32_t kBedId = 0xffffffffu;
    static GameSound& instance();
    ~GameSound();

    // The sounds for the names a mod has none for. Before anything else.
    void defaults(std::shared_ptr<const SoundSet> s);

    // ---- the HUD's thread: once for each picture with a game in it
    // set: the game's sounds. game: which one it is (another one of the same begins with silence).
    // flying: its "bed", if it has one, is heard.
    void picture(const std::shared_ptr<const SoundSet>& set, uint32_t game, bool flying, const base::SoundList& l);

    // ---- any thread
    void loud(int level);           // SOUNDS: 0 off, 1 low, 2 medium, 3 high
    void sample();                  // one sound at that level
    void warm();                    // the menu with SOUNDS in it is open: made and awake before it is asked for
    bool made() const { return made_; }   // the goggles' own are there
    void hush(int ms);              // an alarm is sounding
    // Why nothing will be heard, for the menu ("SCREEN TAKES NO SOUND"); "": nothing known against it.
    const char* trouble();
    // The stream the air unit's microphone is played through (sound/live_sound): one device, one owner.
    // Nothing of it is heard before run().
    Output::Input& live() { return out_.live(); }
    void run() { start(); }

    static float level(int loud);

private:
    GameSound() : out_(dev_) {}
    void start();
    void play();
    void load();

    HdmiPcm dev_;
    Output out_;
    std::once_flag once_;
    std::thread player_, loader_;
    std::atomic<bool> quit_{ false }, made_{ false };
    std::atomic<uint32_t> want_gen_{ 0 };
    std::atomic<uint32_t> dry_{ 0 };
    std::atomic<int> ahead_ms_{ 0 };
    std::mutex mu_;
    std::condition_variable wake_;
    std::shared_ptr<const SoundSet> want_, defaults_;
    // The HUD's thread's.
    std::string key_;
    uint32_t game_ = 0;
    bool bed_ = false, have_ = false;
    // trouble()'s.
    std::mutex look_mu_;
    uint64_t look_us_ = 0;
    const char* trouble_ = "";
};

}  // namespace sound
