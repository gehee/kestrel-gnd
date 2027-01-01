// Deterministic offscreen states for comparison with tools/test/hud_shot.cpp.
#include "display.hpp"
#include "view.hpp"
#include "ui/hud_theme.hpp"
#include "ui/gallery_stats.hpp"
#include <cmath>
#include <filesystem>
#include <cstdio>

int main(int argc, char** argv) {
    using namespace kestrel_ui;
    if (argc < 3 || argc > 5) { std::fprintf(stderr, "usage: %s ASSETS OUTDIR [720|1080] [UI_SCALE 5..20]\n", argv[0]); return 2; }
    try {
        const int h=argc>=4?std::stoi(argv[3]):1080,w=h==720?1280:1920;
        const int scale=argc==5?std::stoi(argv[4]):10;
        if(scale<5 || scale>20)throw std::runtime_error("Unsupported UI scale");
        if(h!=720 && h!=1080)throw std::runtime_error("Unsupported UI profile");
        std::filesystem::create_directories(argv[2]); lv_init();
        {
            Display display(w, h, ""); Model model; model.ui_scale=scale; Controller controller(model);
            View view(controller, w, h, argv[1]); uint64_t now = monotonic_us();
            auto frame = [&] {
                now += 40000;
                if (model.backend.vrx.connected) model.backend.vrx.stamp_us = now;
                if (model.backend.video.height) model.backend.video.stamp_us=now;
                if (model.backend.media.video_stamp_us) model.backend.media.video_stamp_us=now;
                controller.tick(now); view.update(now); lv_tick_inc(40); lv_refr_now(display.lv_display());
            };
            auto shot = [&](const std::string& name) {
                for (int i = 0; i < 16; ++i) frame();
                display.dump(std::string(argv[2]) + "/" + name + ".pam");
            };
            for(int theme=0;theme<hud_theme_count();++theme) {
                model.theme=theme; shot("idle_theme_"+std::to_string(theme));
            }
            model.theme=0;
            model.menu.beeper=true;   // ALERTS' SOUNDS, as on a box with a beeper
            shot("idle");
            // RADIO > Receiver ANALOG: the same screen says so, on the way there too.
            model.backend.analog.mode=gnd::ANALOG_ENTERING; shot("idle_analog_starting");
            model.backend.analog.mode=gnd::ANALOG_ON; shot("idle_analog");
            model.backend.analog.mode=gnd::ANALOG_OFF;
            model.backend.media.recording=true; model.backend.media.recording_id="idle-fixture"; shot("idle_recording");
            model.backend.media.recording=false; model.backend.media.recording_id.clear();
            model.backend.media.recording_failure="CARD FULL"; model.backend.media.recording_failure_us=now+16*40000; shot("idle_rec_failed");
            model.backend.media.recording_failure.clear();
            controller.open_menu(); shot("picker");
            controller.key(Key::Enter); shot("ground_hud");
            controller.key(Key::Right); shot("ground_display");
            controller.key(Key::Enter); controller.key(Key::Down); shot("theme_edit");
            controller.key(Key::Up); controller.key(Key::Enter);
            controller.key(Key::Right); shot("ground_dvr"); controller.key(Key::Right); shot("ground_alerts");
            controller.key(Key::Right); shot("ground_system");
            controller.key(Key::Back); controller.key(Key::Right); controller.key(Key::Enter); shot("air_unlinked");
            model.backend.vrx.connected = true; model.backend.vrx.mcs = 8;
            model.backend.media.video_monitored = false;
            model.menu_open=false;
            model.backend.link={1234,4,101,4.4f,9.7f,false,true,88};
            model.backend.video={now+10000000,1920,1080,60,42};
            model.assume_live_video(now);
            model.backend.media.recording=true;
            model.backend.media.recording_id="render-fixture";
            model.backend.vrx.frequency_mhz=5839;
            model.backend.vrx.mcs=5;
            shot("canopy_amber_recording");
            {
                // REC on the ARM line: disarmed, armed with the flight timer, and a failure.
                auto& fl = model.backend.flight;
                fl.stamp_us = now; fl.have_cell_v = fl.have_amps = fl.have_timer = true;
                fl.cell_v = 3.92f; fl.amps = 12.4f; fl.arm = 0; fl.timer_s = 75;
                model.backend.vrx.mcs = 8; fl.stamp_us = now; shot("canopy_rec_disarmed");
                fl.arm = 1; for (int i = 0; i < 60; ++i) { fl.stamp_us = now; frame(); } // The dot's phase from a fresh recording: lit 1.04 s in, dark 0.64 s in.
                model.backend.media.recording_id = "dot-lit"; for (int i = 0; i < 10; ++i) { fl.stamp_us = now; frame(); }
                fl.stamp_us = now; shot("canopy_rec_armed");
                model.backend.media.recording_id = "dot-dark"; fl.stamp_us = now; shot("canopy_rec_armed_dark");
                model.backend.media.recording = false;
                model.backend.media.recording_failure = "CARD FULL"; model.backend.media.recording_failure_us = now + 16 * 40000;
                fl.stamp_us = now; shot("canopy_rec_failed");
                // The status group: WiFi and Debug icons outboard of REC.
                model.backend.media.recording_failure.clear();
                model.backend.wifi_ap = true; model.debug = true; model.menu.hud.card_logs = true;
                model.backend.media.recording = true; model.backend.media.recording_id = "status";
                for (int i = 0; i < 4; ++i) { fl.stamp_us = now; frame(); } fl.stamp_us = now; shot("canopy_status_icons");
                model.backend.media.recording = false; for (int i = 0; i < 4; ++i) { fl.stamp_us = now; frame(); }
                fl.stamp_us = now; shot("canopy_status_no_rec");
                model.backend.wifi_ap = false; model.debug = false; model.menu.hud.card_logs = false;
                // The arm wipe: ARMED takes DISARMED over behind the front, then
                // back from the tip on disarm (the timer showing by then).
                // (snap: this frame, not shot's 16 more.)
                auto snap = [&](const std::string& name) { display.dump(std::string(argv[2]) + "/" + name + ".pam"); };
                model.backend.media.recording = true; model.backend.media.recording_id = "wipe";
                model.backend.media.recording_failure.clear();
                fl.arm = 0; for (int i = 0; i < 30; ++i) { fl.stamp_us = now; frame(); }
                snap("canopy_wipe_disarmed");
                fl.arm = 1;
                for (int i = 1; i <= 17; ++i) {
                    fl.stamp_us = now; frame();
                    if (i == 6) snap("canopy_wipe_arm_25");
                    if (i == 11) snap("canopy_wipe_arm_50");
                    if (i == 17) snap("canopy_wipe_arm_75");
                }
                for (int i = 0; i < 60; ++i) { fl.stamp_us = now; frame(); }
                snap("canopy_wipe_timer");
                fl.arm = 0;
                for (int i = 1; i <= 11; ++i) { fl.stamp_us = now; frame(); if (i == 11) snap("canopy_wipe_disarm_50"); }
                for (int i = 0; i < 30; ++i) { fl.stamp_us = now; frame(); }
                model.backend.media.recording = false; model.backend.media.recording_id.clear();
                model.backend.media.recording_failure.clear(); model.backend.media.recording = true;
                fl = {}; model.backend.vrx.mcs = 5;
            }
            model.backend.vrx.mcs=2; shot("canopy_red_recording");
            model.backend.vrx.mcs=8; model.backend.media.recording=false; shot("canopy_details");
            // The analog receiver's HUD, on the readings hud_shot's analog_canopy
            // and analog_wings draw.
            {
                const auto vrx=model.backend.vrx; const auto media=model.backend.media;
                model.backend.vrx.cpu_temperature_x100=5500; model.backend.vrx.voltage_mv=12100;
                auto shot=[&](const std::string& name) { model.backend.vrx.local_stamp_us=now; for(int i=0;i<16;++i) frame(); display.dump(std::string(argv[2])+"/"+name+".pam"); };
                auto& a=model.backend.analog;
                for(const int style:{1,2}) {
                    const std::string name=style==1?"analog_canopy":"analog_wings";
                    a={true,true,style,true,true,5658,0,52,78,92,21};
                    shot(name);
                    a.bars=false; shot(name+"_wide");
                    a.quality=17; a.steady_pct=33; a.cn_db=9; a.antenna=1; a.ant_a_pct=7; a.freq_mhz=5701; shot(name+"_weak");
                    a.locked=false; a.quality=a.steady_pct=0; a.ant_a_pct=-1; shot(name+"_lost");
                }
                a={}; model.backend.vrx=vrx; model.backend.media=media;
            }
            // HUD Style ARENA and ARENA FULL: the radio's own readings of the link.
            {
                auto& l=model.backend.link;
                l.radio_valid=true; l.snr_db=24.5f; l.fec_error=0.04f; l.gains_cur=3; l.gains_max=7; l.air_live_dbm=27; model.backend.video.air_ms=24.4f;
                model.hud_overlay=2; shot("arena");
                model.hud_overlay=3; shot("arena_full");
                model.backend.media.recording=true; model.backend.link.standby=true; shot("arena_full_recording_standby");
                model.backend.media.recording=false; model.backend.link.standby=false;
                model.theme=1; shot("arena_full_ember"); model.theme=0;
                // No link and no video: grey, and only what is known.
                model.backend.vrx.connected=false; model.backend.video={}; l.radio_valid=false;
                shot("arena_full_unlinked");
                model.backend.vrx.connected=true; model.backend.video={now+10000000,1920,1080,60,42}; l.radio_valid=true;
                model.hud_overlay=1;
            }
            // The channel band and the gallery, which UI Scaling resizes too.
            model.channel_open=true; model.channel_mhz=5800;
            model.backend.channels.fresh=true; model.backend.channels.current_mhz=5800; ++model.backend.channels.revision;
            for(int i=0;i<16;++i) model.backend.channels.readings.push_back({5650+i*20,-95+(i*7)%40,-90+(i*7)%40,true,"FCC"});
            ++model.menu_version; shot("channel_band");
            model.channel_open=false; ++model.menu_version;
            {
                // The gallery's strip: five recordings (newest first, as the
                // card lists them), their previews and the live picture made
                // up - a sky over a horizon, a hue each.
                auto scene_picture=[](int w,int h,int hue) {
                    auto p=std::make_shared<media::Thumbnail>();p->width=w;p->height=h;p->argb.resize(size_t(w)*h);
                    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                        const bool sky=y<h*(45+(x*10/w))/100;
                        const int r=sky?60+hue:40+hue/2,g=sky?110+y*80/h:90+hue/3,b=sky?190:50;
                        p->argb[size_t(y)*w+x]=0xff000000u|uint32_t(std::min(r,255))<<16|uint32_t(std::min(g,255))<<8|uint32_t(b);
                    }
                    return std::shared_ptr<const media::Thumbnail>(p);
                };
                for(int i=0;i<5;++i)
                    model.backend.recordings.push_back({"fpvOS_2026120"+std::to_string(8-i)+"_14300"+std::to_string(i)+".mp4",uint64_t(40+i*7)<<20,
                                                        scene_picture(320,180,30*i),61.0+i*45});
                model.backend.recordings[3].thumbnail=nullptr;   // one not made yet
                model.backend.live_picture=scene_picture(480*h/1080,270*h/1080,160);
                model.backend.media.video_stamp_us=now;
                controller.set_scene(SceneMode::GalleryBrowse); shot("gallery");
                controller.key(Key::Left); shot("gallery_newest");
                for(int i=0;i<4;++i) controller.key(Key::Left);
                shot("gallery_oldest");
                controller.key(Key::Right); shot("gallery_no_preview");
                for(int i=0;i<5;++i) controller.key(Key::Right);
                shot("gallery_stats");
                controller.key(Key::Left); controller.key(Key::Left); controller.key(Key::Down); shot("gallery_delete");
                controller.key(Key::Right); shot("gallery_delete_lit"); controller.key(Key::Left);
                controller.key(Key::Back); controller.key(Key::Right);
                model.backend.media.video_stamp_us=0; shot("gallery_last_frame");
                model.backend.live_picture=nullptr; shot("gallery_no_video");
                model.backend.live_picture=scene_picture(480*h/1080,270*h/1080,160); model.backend.media.video_stamp_us=now;
                controller.key(Key::Back); shot("gallery_closed");
                model.backend.recordings.clear(); controller.set_scene(SceneMode::GalleryBrowse); shot("gallery_empty");
                controller.set_scene(SceneMode::Live);
            }
            model.show_hud=false; shot("recording_hud_hidden");
            model.show_hud=true; model.backend.media.recording=false;
            model.backend.vrx.mcs=8; model.menu_open=true;
            for (int tab : {0, 1, 7, 6}) {
                model.tab = tab; model.selected = model.first_row(now); ++model.menu_version;
                shot(std::string("air_") + Model::tab_name(tab));
            }
            // HUD > Betaflight OSD: text and icons as the flight controller sends them
            // (a run's single spaces kept, as MspOsd::draw_region leaves them).
            if(view.betaflight_available()) {
                model.menu_open=false; ++model.menu_version;
                model.bf_osd=true; model.backend.serial.stamp_us=now; model.backend.bf_grid.fill(0);
                auto put=[&](int row,int col,std::initializer_list<uint16_t> codes){for(uint16_t c:codes) model.backend.bf_grid[row*53+col++]=c;};
                auto text=[&](int row,int col,const char* t){while(*t) model.backend.bf_grid[row*53+col++]=uint16_t(*t++);};
                put(1,1,{0x01}); text(1,2,"99");             // RSSI
                text(1,24,"ACRO");
                text(1,46,"16.4"); put(1,50,{0x06});           // pack volts
                put(2,1,{0x04}); text(2,2,"42");             // throttle
                text(2,46,"1234"); put(2,50,{0x07});           // mAh
                text(9,21,"LOW BATTERY");
                text(17,1,"WWW MMM 0123456789");
                text(18,22,"DISARMED");
                text(18,46,"02:37");
                shot("betaflight_osd");
                model.bf_osd=false; model.backend.bf_grid.fill(0);
            }
            // HUD > Trick Score (view_tricks.cpp): a trick of each tier, a combo banking, the
            // flight's card on its own and over Betaflight's STATS page. Its clock is set here.
            model.menu_open=false; model.show_hud=false; ++model.menu_version;
            auto& ts=model.backend.tricks;
            int64_t t0=1000000;   // each moment its own time: an area repaints when its time moves
            auto trick=[&](const char* name,int points,int64_t age,int combo_n,int combo_points,const char* file) {
                t0+=10000; ts={}; ts.on=ts.flying=ts.have_last=true; ts.now_ms=t0;
                ts.last_name=name; ts.last_points=points; ts.last_ms=t0-age;
                ts.tricks=combo_n; ts.combo_n=combo_n; ts.combo_points=combo_points; ts.combo_until_ms=ts.last_ms+2500;
                ts.score=ts.score_before=0;
                shot(file);
            };
            trick("BACKFLIP",100,620,1,100,"tricks_backflip");
            trick("DOUBLE ROLL",300,620,2,400,"tricks_double_roll");
            trick("DOUBLE TRIPPY SPIN",900,700,4,1500,"tricks_trippy_stamp");
            trick("POWER LOOP",200,1900,3,600,"tricks_combo_ring");
            t0+=10000; ts={}; ts.on=ts.flying=true; ts.now_ms=t0; ts.tricks=4;
            ts.banked_n=4; ts.banked_mult=4; ts.banked_points=6000; ts.banked_ms=t0-700; ts.score=6000; ts.score_before=0;
            shot("tricks_bank");
            t0+=10000; ts={}; ts.on=ts.summary=ts.new_best=true; ts.now_ms=t0; ts.summary_ms=t0-2200;
            ts.ended_score=1980; ts.ended_tricks=5; ts.ended_best_combo=1560; ts.best_trick="DOUBLE TRIPPY SPIN";
            shot("tricks_card");
            t0+=10000; ts.now_ms=t0; ts.summary_ms=t0-2200; ts.stats_page=true; shot("tricks_card_over_stats");
            ts={}; shot("tricks_off");
            // HUD > Trick Library, with a library made here (the app's comes from motion/trick_moves):
            // a backflip flown as poses, a couple of tricks landed.
            {
                auto lib=std::make_shared<std::vector<TrickLibraryMove>>();
                const char* names[]={"BACKFLIP","FRONT FLIP","ROLL","YAW SPIN","INVERTED YAW SPIN","POWER LOOP","BARREL ROLL",
                                     "TRIPPY SPIN","SPLIT-S","HALF MATTY","IMMELMANN","ORBIT","SIDEWAYS FLIP"};
                const int pts[]={100,100,100,60,150,200,150,300,120,150,150,50,150};
                const int lvl[]={0,0,0,0,1,1,0,2,0,1,1,0,1};
                for(int k=0;k<13;k++) {
                    TrickLibraryMove e; e.name=names[k]; e.points[0]=pts[k]; e.points[1]=pts[k]*3; e.points[2]=pts[k]*6;
                    e.multi=k!=6 && k!=8 && k!=9 && k!=10; e.level=lvl[k];
                    e.how="From a hover, punch up a little, then pull the right stick fully back: a quick turn over the top, nose up. Catch it level with throttle.";
                    e.reads="a quick turn about pitch, nose up, faster than 120 deg/s";
                    for(int f=0;f<120;f++) {
                        // Nose up through a full turn in the middle second, a small hop.
                        const float th=f<30?0.0f:f>90?6.2831853f:(f-30)/60.0f*6.2831853f, c=std::cos(th), sn=std::sin(th);
                        const float R[9]={1,0,0, 0,c,sn, 0,-sn,c};
                        e.poses.insert(e.poses.end(),R,R+9);
                        e.poses.insert(e.poses.end(),{0.0f,0.4f*std::sin(f/120.0f*3.14159f),0.0f, f>30&&f<90?800.0f:0.0f,0.0f,0.0f,1.0f});
                    }
                    lib->push_back(e);
                }
                model.backend.trick_library=lib;
                model.backend.trick_library_stats.assign(13,TrickLibraryStat{});
                model.backend.trick_library_stats[0]={23,25,10,"TRIPLE BACKFLIP"};
                model.backend.trick_library_stats[2]={4,5,1,""};
                model.menu_open=true; model.library_open=true; model.library_selected=0;
                model.library_since_us=now-900000; ++model.menu_version;
                shot("library_backflip");
                model.library_selected=5; model.library_since_us=now; ++model.menu_version;
                shot("library_power_loop");
                model.library_open=false; model.menu_open=false; ++model.menu_version;
            }
            {
                // HUD > Stats: ten seconds of made-up pictures at 60 fps (a picture
                // overtaken now and then, a keyframe a second, one slow one).
                std::vector<StatsFrame> frames;
                const uint64_t t0 = now - 10000000;
                uint32_t seed = 7;
                auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.0f; };
                for (int i = 0; i < 600; i++) {
                    StatsFrame f;
                    const bool skip = i % 97 == 50;
                    if (skip) continue;
                    f.cap_us = t0 + uint64_t(i) * 16667;
                    f.stage[0] = 13 + rnd(); f.stage[1] = 8 + 2 * rnd() + (i == 333 ? 40 : 0); f.stage[2] = 4 + rnd();
                    f.stage[3] = 6 + 3 * rnd(); f.wait[3] = f.stage[3] - 1;
                    const float total = f.stage[0] + f.stage[1] + f.stage[2] + f.stage[3];
                    // up at the first vblank 2 ms after it is decoded (a 60 Hz grid)
                    const uint64_t ready = f.cap_us + uint64_t((total - f.stage[3] + 2) * 1000);
                    f.shown_us = t0 + ((ready - t0) / 16667 + 1) * 16667;
                    f.stage[3] = float(f.shown_us - f.cap_us) / 1000 - (total - f.stage[3]);
                    f.t_us = f.shown_us;
                    f.video_mbps = 11 + 2 * rnd(); f.link_mbps = 23.7f; f.snr = 18; f.mcs = 10; f.bw = 4; f.freq_mhz = 5839; f.air_dbm = 14; f.dist_m = int16_t(30 + i / 20); f.exp_ms = 4.0f; f.read_ms = 6.5f + rnd();
                    f.key = i % 60 == 0; f.skipped = (i % 97 == 51) ? 1 : 0;
                    frames.push_back(f);
                }
                auto v = std::make_shared<StatsView>();
                build_stats(frames.data(), frames.size(), nullptr, 0, now, 10, true, *v, 16666.7);
                v->freq_mhz = 5839; v->bw_idx = 4; v->vtx_temp_c = 54; v->vrx_temp_c = 49; v->screen_hz = 59.991f;
                v->screen_w = 1920; v->screen_h = 1080; v->screen_mode_hz = 60;
                v->sync_mode = 2; v->sync_name = "FOLLOW"; v->sync_holding = true;
                model.backend.stats = v; ++model.backend.stats_revision;
                model.stats_open = true; ++model.menu_version;
                shot("stats");
                // ...and timed slice by slice (the radio's clock): four slices, the
                // whole picture lit at one vblank, so each later one is shorter.
                for (auto& f : frames) {
                    f.nslices = 4;
                    for (int k = 0; k < 4; k++) {
                        SliceStages q;
                        q.off = 2.1f * k; q.exp = f.exp_ms; q.enc = 5.0f; q.enc_read = 2.1f; q.rf = 6.5f;
                        q.dec = f.stage[2] + 2.1f * (3 - k); q.dec_wait = 2.1f * (3 - k);
                        q.disp = f.stage[3] + 0.5f * k; q.disp_wait = f.wait[3];
                        f.slices.set(k, q.enc + q.rf + q.dec + q.disp, q);
                    }
                }
                v = std::make_shared<StatsView>();
                build_stats(frames.data(), frames.size(), nullptr, 0, now, 10, true, *v, 16666.7);
                v->freq_mhz = 5839; v->bw_idx = 4; v->vtx_temp_c = 54; v->vrx_temp_c = 49; v->screen_hz = 59.991f;
                v->screen_w = 1920; v->screen_h = 1080; v->screen_mode_hz = 60;
                v->sync_mode = 3; v->sync_name = "LEAD"; v->sync_holding = false; v->sync_why = "measuring the screen's refresh";
                model.backend.stats = v; ++model.backend.stats_revision;
                shot("stats_slices");
                // The same page from the gallery's STATS tile, and Back to the strip.
                // The tile holds a still of the page (the app's one view as the
                // strip opens), the live picture in its slot.
                model.stats_open = false; ++model.menu_version;
                controller.set_scene(SceneMode::GalleryBrowse); controller.key(Key::Right);
                shot("gallery_on_stats_waiting");   // before the still comes: STATS
                model.backend.stats_still = v; ++model.backend.stats_still_revision; shot("gallery_on_stats");
                controller.key(Key::Left); shot("gallery_stats_neighbour");
                controller.key(Key::Right);
                controller.key(Key::Enter); model.backend.stats_still.reset(); shot("gallery_stats_open");
                controller.key(Key::Back); model.backend.stats_still = v; ++model.backend.stats_still_revision; shot("gallery_stats_back");
                model.backend.stats_still.reset();
                controller.set_scene(SceneMode::Live);
                model.stats_open = false; model.backend.stats.reset(); ++model.menu_version;
            }
            // The panel in the middle of the screen (ui/prompt.hpp): a mode on
            // trial, and Calibrate Screen's intro and a step, as the VRX Pro asks.
            model.show_hud=true; model.prompt={"KEEP THIS SCREEN MODE?","1920x1080 @ 100 Hz",
                {"Nothing to do if the picture is wrong: it goes back by itself."},{{"ENTER","Keep"},{"BACK","Go back"}},"12 s",""};
            shot("prompt_mode_trial");
            using PI=PromptItem;
            const char* modes[]={"1920x1080 @ 100 Hz, standard","1920x1080 @ 100 Hz, FAST from 120 Hz","1920x1080 @ 120 Hz, listed",
                                 "1920x1080 @ 120 Hz, standard","1920x1080 @ 60 Hz, listed","1920x1080 @ 60 Hz, FAST from 120 Hz",
                                 "1920x1080 @ 120 Hz, FOLLOW 100 fps"};
            auto list=[&](std::vector<std::pair<const char*,PI::Tone>> marks){
                std::vector<PI> v; for(size_t i=0;i<7;i++) v.push_back({modes[i],i<marks.size()?marks[i].first:"",i<marks.size()?marks[i].second:PI::Waiting});
                return v; };
            model.prompt={"CALIBRATE SCREEN  -  NEW SCREEN","",
                {"Each mode below is tried in turn, with a beep.",
                 "The screen can go black for a few seconds while it switches.",
                 "Then: ENTER if the bar keeps moving, BACK if not, an arrow stops."},{{"ENTER","Start"},{"BACK","Not now"}},"18 s","Then it closes by itself",list({}),3};
            shot("prompt_calibrate_intro");
            model.prompt={"CALIBRATE SCREEN  -  TEST 3 OF 6","",{"Does the bar keep moving, with no black or blinking?","Small stutters are fine. A new mode can take a few seconds to show."},
                {{"ENTER","Yes"},{"BACK","No"},{"ARROW","Stop"}},"11 s","No answer counts as no",
                list({{"FAIL",PI::Bad},{"PASS",PI::Good},{"TESTING",PI::Now}}),3};
            shot("prompt_calibrate_step");
            model.prompt={"SCREEN CALIBRATED","",{"4 of 6 modes shown.","Screen Mode: 1920x1080 @ 120 Hz, standard","Refresh Sync: AUTO, running LEAD"},
                {{"ENTER","Close"}},"","",list({{"FAIL",PI::Bad},{"PASS",PI::Good},{"PASS",PI::Good},{"PASS",PI::Good},{"PASS",PI::Good},{"FAIL",PI::Bad},{"FAIL",PI::Bad}}),3};
            shot("prompt_calibrate_done");
            {
                // The AR9311's FOLLOW step (screen/calibration_panel.hpp, clock).
                std::vector<PI> v={{"1920x1080 @ 60 Hz, listed","PASS",PI::Good},{"1920x1080 @ 50 Hz, listed","PASS",PI::Good},
                    {"1280x720 @ 120 Hz, standard","FAIL",PI::Bad},{"1280x720 @ 100 Hz, standard","PASS",PI::Good},
                    {"1280x720 @ 60 Hz, listed","PASS",PI::Good},{"1280x720 @ 50 Hz, listed","PASS",PI::Good},
                    {"1920x1080 @ 60 Hz, FOLLOW","TESTING",PI::Now}};
                model.prompt={"CALIBRATE SCREEN  -  REFRESH SYNC FOLLOW","",
                    {"FOLLOW now moves the screen's clock, as it does for a camera.",
                     "Does the bar keep moving, with no blinking and no black frames?"},
                    {{"ENTER","Steady"},{"BACK","Blinked"},{"ARROW","Stop"}},"12 s","No answer counts as blinked",v,3};
                shot("prompt_calibrate_follow_clock");
            }
            model.prompt={};
            {
                // DISPLAY > Refresh Sync as an AR9311 offers it on 720p100 with a
                // 100 fps camera (screen/refresh_sync_menu.hpp's words).
                model.menu.display.refresh_sync=true;
                auto& rs=model.backend.controls["refresh_sync"];
                rs={}; rs.known=rs.enabled=true; rs.value=4; rs.text="AUTO";
                rs.choices={{0,"OFF"},{4,"AUTO"},{2,"FOLLOW"},{3,"LEAD"}};
                rs.choice_help={"The screen keeps its own timing: the pictures land wherever its refresh is.",
                    "Runs LEAD. The camera is held to this screen's 100.00 Hz, which is left alone. Holding now.",
                    "The screen's clock follows the camera's 100.00 fps, by a fraction of a percent.",
                    "The camera is held to this screen's 100.00 Hz, which is left alone."};
                controller.open_menu(); model.focus_row("refresh_sync",now); model.stage=MenuStage::Browse;
                shot("refresh_sync_row");
                controller.key(Key::Enter); shot("refresh_sync_edit");
                controller.key(Key::Down); controller.key(Key::Down); shot("refresh_sync_lead");
                controller.key(Key::Back);
                model.menu_open=false; ++model.menu_version;
            }
        }
        lv_deinit(); return 0;
    } catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
