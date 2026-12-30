#include "app/wiring.hpp"
#include "app/overlay_recording.hpp"
#include "app/recording_header.hpp"

#include "analog/receiver.hpp"
#include "base/audio_wind.hpp"
#include "dvr/dvr_sink.hpp"
#include "dvr/dvr.hpp"
#include "hud/osd.hpp"
#include "motion/imu_reader.hpp"
#include "radio/ar8030_link.hpp"
#include "radio/bb_watchdog.hpp"
#include "radio/model.hpp"
#include "sound/live_sound.hpp"
#include "sound/settings.hpp"

#include <chrono>
#include <thread>
#include <unistd.h>

namespace {

// One HD session: the AR8030 link until stop, or until analog is asked for.
// The link watches a stop of its own, set from either.
void run_hd(radio::Model& model, const Ar8030Config& cfg, Settings& settings,
            const VideoCodec& codec, std::shared_ptr<Vdec> vdec,
            std::shared_ptr<OSD> osd, std::atomic<bool>* stop, int slot, int port,
            const radio::StripVideo::MakeDecoder& strip_decoder,
            const std::function<std::unique_ptr<hal::StripJoiner>()>& strip_joiner,
            analog::Receiver* analog) {
    std::atomic<bool> hd_stop{false};
    std::thread watch([&] {
        while (!hd_stop) {
            if (*stop || (analog && analog->wants_analog())) hd_stop = true;
            else usleep(50000);
        }
    });
    {
        // The radio: the AR8030, reporting to its model, writing its streams.
        auto link = std::make_shared<Ar8030Link>(model, cfg, settings, codec, vdec, &hd_stop, "127.0.0.1", 50000,
                                                 slot, port);
        if (strip_decoder && strip_joiner) link->set_strips(strip_decoder, strip_joiner);
        // Seen on the VRX Pro (2026-12-22, 10 minutes, no decode error). The
        // AR9311 receivers (app/ascent_main.cpp) do not ask for it: their
        // decoder at 12% more than 1080p100, and a picture whose chroma rows
        // are not a multiple of 64 bytes, are untried.
        link->set_shows_1080p120(true);
        // What reads it besides the HUD (which watched its parts when it was
        // made): the air unit's IMU samples, and the recording, a video sink -
        // each on a thread of its own.
        auto imu = std::make_unique<motion::ImuReader>(model.imu());
        DvrSink dvr_sink(codec, DvrRecorder::instance(), [osd] { return osd && osd->is_dvr_screen_enabled(); });
        link->add_video_sink(&dvr_sink);
        // DISPLAY > HDMI Sound: the air unit's microphone, live on the HDMI
        // screen while this link runs (sound/live_sound.hpp).
        sound::LiveSound& live_sound = sound::LiveSound::instance();
        live_sound.set_on(settings.get(sound::setting::hdmi_sound));
        link->add_video_sink(&live_sound);
        live_sound.start();
        // The unified recording (dvr/camera_track.hpp): each camera file's JSON
        // header, the same call as the AR9311s' (app/ascent_main.cpp).
        app::set_recording_header(DvrRecorder::instance().inbox(), settings, model, "vrx_pro", *link);
        // (The FC's raw MSP: the OSD's own tap, hud/osd.cpp.)
        // The HUD overlay track (app/overlay_recording.hpp), the same as the
        // AR9311s': the OSD's layers into each camera file. Its OSD takes a new
        // encoder from any thread, so a thread of its own looks for REC; the
        // queue holds a 1080p sync sample's pixels twice over (rec-overlay's
        // measure: 7.4 MB at worst).
        std::unique_ptr<app::OverlayRecording<OSD>> overlay;
        std::atomic<bool> overlay_quit{false};
        std::thread overlay_thread;
        if (osd) {
            overlay::Encoder::Options opt;
            opt.queue_bytes = 8u << 20;
            overlay = std::make_unique<app::OverlayRecording<OSD>>(DvrRecorder::instance().inbox(), *osd, opt);
            overlay_thread = std::thread([&] {
                while (!overlay_quit && !hd_stop) {
                    overlay->tick();
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            });
        }
        // DVR > Audio Record, DISPLAY > HDMI Sound and DVR > Wind Filter: while a recording
        // takes the air unit's sound, or it is played live, the air unit is
        // asked to put it in the video (one that can says audio=1; the link
        // asks again by itself after a lost link).
        std::atomic<bool> sound_quit{false};
        std::thread sound_thread([&] {
            bool asked = false;
            bool wind = g_audio_wind.load();
            while (!sound_quit && !hd_stop) {
                const bool want = DvrRecorder::instance().records_sound() || live_sound.wants_sound();
                if (want != asked) {
                    asked = want;
                    link->set_audio_send(want, false);
                    printf("audio: the air unit's sound in the video %s\n", want ? "asked for" : "no longer asked for");
                }
                // DVR > Wind Filter changed: said to the air unit now.
                if (g_audio_wind.load() != wind) {
                    wind = !wind;
                    link->audio_wind_changed();
                }
                usleep(50000);
            }
        });
        link->run();
        sound_quit = true;
        sound_thread.join();
        live_sound.stop();
        overlay_quit = true;
        if (overlay_thread.joinable()) overlay_thread.join();
        overlay.reset();
        app::clear_recording_header(DvrRecorder::instance().inbox());   // before the link goes
        // Stopped: its threads joined (the destructor), then its readers here let go.
        link.reset();
        imu.reset();
    }
    hd_stop = true;
    watch.join();
}

}  // namespace

void run_radio(radio::Model& model, const Ar8030Config& cfg, Settings& settings,
               const VideoCodec& codec, std::shared_ptr<Vdec> vdec,
               std::shared_ptr<OSD> osd, std::atomic<bool>* stop, int slot, int port,
               radio::StripVideo::MakeDecoder strip_decoder,
               std::function<std::unique_ptr<hal::StripJoiner>()> strip_joiner,
               analog::Receiver* analog) {
    while (!*stop) {
        if (analog && analog->wants_analog()) {
            // The HD link has closed the radio: the analog session reloads it
            // with the analog image, and with its own firmware on the way back.
            // The bring-up watchdog watches the HD link only: not meanwhile.
            bb_watchdog_suspend(true);
            analog->run(*stop);
            bb_watchdog_suspend(false);
            continue;
        }
        run_hd(model, cfg, settings, codec, vdec, osd, stop, slot, port, strip_decoder, strip_joiner, analog);
    }
}
