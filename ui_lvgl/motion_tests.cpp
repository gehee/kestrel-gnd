#include "display.hpp"
#include "view.hpp"
#include "ui/controller.hpp"
#include <cstdio>
#include <stdexcept>

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        if(argc!=3) throw std::runtime_error("Usage: motion-tests ASSETS HEIGHT");
        const int height=std::stoi(argv[2]),width=height*16/9;
        check(height==720 || height==1080,"Unsupported test resolution");
        lv_init();
        {
            kestrel_ui::Display display(width,height,"");
            kestrel_ui::Model model;
            kestrel_ui::Controller controller(model);
            kestrel_ui::View view(controller,width,height,argv[1]);
            model.clock=0;model.debug=false;model.bf_osd=false;model.link_edge_warning=false;
            model.dynamic=2;model.show_hud=true;
            model.backend.vrx.connected=true;model.backend.vrx.mcs=5;
            model.backend.vrx.voltage_mv=12000;
            uint64_t now=1000000;
            model.assume_live_video(now);
            auto draw=[&] {view.update(now);lv_refr_now(display.lv_display());};
            auto settle=[&] {
                for(int i=0;i<120;++i) {
                    now+=16667;model.backend.vrx.stamp_us=now;
                    controller.tick(now);draw();
                }
            };
            auto full_matches=[&] {
                const auto incremental=display.pixels();
                lv_obj_invalidate(lv_screen_active());lv_refr_now(display.lv_display());
                check(std::equal(incremental.begin(),incremental.end(),display.pixels().begin(),
                    [](uint32_t a,uint32_t b){return a==b || ((a|b)>>24)==0;}),
                    "Translation left stale pixels compared with full redraw");
            };
            settle();
            for(bool replay:{false,true}) {
                if(replay) {
                    model.backend.playback_hud=std::make_shared<kestrel_ui::HudData>(controller.hud_data(now,true));
                    model.playback_hud_enabled=true;model.backend.playback_paused=true;
                    controller.set_scene(kestrel_ui::SceneMode::GalleryPlayback);
                    settle();
                }
                auto& dx=replay?model.backend.playback_dx:model.backend.hud_dx;
                auto& dy=replay?model.backend.playback_dy:model.backend.hud_dy;
                auto& bank=replay?model.backend.playback_bank:model.backend.hud_bank;
                dx=dy=bank=0;model.dynamic=2;draw();
                const auto centered=display.pixels();
                dx=.12f;dy=.06f;draw();
                check(display.pixels()!=centered,"HUD offsets did not move visible pixels");
                full_matches();
                const auto moved=display.pixels();
                const auto presentations=display.presentations;
                for(float value:{.5f,-.5f,0.f}) {
                    bank=value;draw();
                    check(display.pixels()==moved,"Bank telemetry rotated the software HUD");
                    check(display.presentations==presentations,"Bank-only updates caused redundant redraws");
                }
                // A held replay pose / unchanged live pose does not consume redraws.
                for(int i=0;i<10;++i)draw();
                check(display.presentations==presentations,"Held pose caused redundant redraws");
                dx=-.08f;dy=-.04f;draw();full_matches();
                model.dynamic=0;draw();
                check(display.pixels()==centered,"Dynamic HUD OFF did not center the panels");
                full_matches();
                // Hidden HUD and scene changes also need to erase translated pixels.
                model.dynamic=2;dx=.1f;dy=.02f;draw();
                model.show_hud=false;draw();full_matches();
                model.show_hud=true;draw();full_matches();
            }
            model.backend.playback_duration_us=30000000;
            model.backend.playback_position_us=0;draw();
            const auto empty_timeline=display.pixels();
            for(uint64_t position:{5000000,15000000,1000000,30000000,0}) {
                model.backend.playback_position_us=position;
                model.backend.playback_seeking=position==15000000;
                draw();full_matches();
                if(position==5000000)check(display.pixels()!=empty_timeline,"Playback timeline did not advance");
            }
            const auto timeline_presentations=display.presentations;draw();
            check(display.presentations==timeline_presentations,"Paused timeline caused redundant redraws");
            controller.key(kestrel_ui::Key::Down);draw();full_matches();
            const auto hidden_controls=display.pixels();
            check(hidden_controls!=empty_timeline,"Down did not erase playback controls");
            const auto hidden_presentations=display.presentations;
            model.backend.playback_position_us=5000000;draw();
            check(display.presentations==hidden_presentations,"Hidden timeline updates triggered a redraw");
            controller.key(kestrel_ui::Key::Down);draw();full_matches();
            check(display.pixels()!=hidden_controls,"Down did not restore playback controls");
            controller.set_scene(kestrel_ui::SceneMode::GalleryBrowse);
            model.backend.recordings={{"recording_test.mp4",1234567}};draw();full_matches();
            const auto gallery=display.pixels();
            controller.key(kestrel_ui::Key::Record);draw();full_matches();
            check(display.pixels()!=gallery,"Recording actions did not appear");
            const auto actions=display.pixels();
            model.backend.controls["recording_export"].known=true;
            model.backend.controls["recording_export"].enabled=true;draw();full_matches();
            check(display.pixels()!=actions,"Export capability change did not redraw actions");
            controller.key(kestrel_ui::Key::Down);draw();full_matches();
            const auto delete_action=display.pixels();
            controller.key(kestrel_ui::Key::Enter);draw();full_matches();
            check(display.pixels()!=delete_action,"Delete action did not open confirmation");
            controller.key(kestrel_ui::Key::Right);draw();full_matches();
            controller.key(kestrel_ui::Key::Back);draw();full_matches();
            check(display.pixels()==delete_action,"Cancel did not restore recording actions");
            controller.key(kestrel_ui::Key::Back);draw();full_matches();
            check(display.pixels()==gallery,"Closing actions left stale dialog pixels");
            model.backend.export_busy=true;model.backend.export_file="recording_test.mp4";
            model.backend.export_message="Exporting with HUD";model.backend.export_percent=12;draw();full_matches();
            const auto progress=display.pixels();
            model.backend.export_percent=75;draw();full_matches();
            check(display.pixels()!=progress,"Export progress did not redraw");
            model.backend.export_busy=false;draw();full_matches();
            check(display.pixels()==gallery,"Completed export left stale progress pixels");
        }
        {
            // Picking a side over live video: the wings lift and fall each
            // frame. Every frame is the same as the screen drawn from scratch.
            kestrel_ui::Display display(width,height,"",0,2);
            kestrel_ui::Model model;
            kestrel_ui::Controller controller(model);
            kestrel_ui::View view(controller,width,height,argv[1]);
            model.clock=0;model.debug=false;model.bf_osd=false;model.link_edge_warning=false;
            model.dynamic=2;model.show_hud=true;
            model.backend.vrx.connected=true;model.backend.vrx.mcs=5;model.backend.vrx.voltage_mv=12000;
            model.backend.vrx.cpu_temperature_x100=4100;
            uint64_t now=1000000;
            model.assume_live_video(now);
            auto frame=[&] {
                now+=16667;model.backend.vrx.stamp_us=model.backend.vrx.local_stamp_us=now;
                controller.tick(now);view.update(now);lv_refr_now(display.lv_display());
            };
            for(int i=0;i<60;++i) frame();
            controller.key(kestrel_ui::Key::Menu);
            for(auto key:{kestrel_ui::Key::Right,kestrel_ui::Key::Left,kestrel_ui::Key::Right}) {
                controller.key(key);
                for(int i=0;i<20;++i) {
                    // New readings redraw a wing's image while it moves.
                    if(i==7) model.backend.vrx.cpu_temperature_x100+=700;
                    if(i==12) model.backend.vrx.voltage_mv-=1500;
                    const auto before=display.pixels();
                    frame();
                    if(i==19) {
                        // Settled: only the new reading changes the screen.
                        model.backend.vrx.cpu_temperature_x100+=1100;frame();
                        check(display.pixels()!=before,"A new reading did not change the picked screen");
                    }
                    const auto incremental=display.pixels();
                    lv_obj_invalidate(lv_screen_active());lv_refr_now(display.lv_display());
                    check(incremental==display.pixels(),"Picking a side left stale pixels");
                }
            }
        }
        {
            // A link coming up: the idle artwork through it and over the
            // first pictures, then the zoom into the picture. Every frame is
            // the same as the screen drawn from scratch.
            kestrel_ui::Display display(width,height,"",0,2);
            kestrel_ui::Model model;
            kestrel_ui::Controller controller(model);
            kestrel_ui::View view(controller,width,height,argv[1]);
            model.clock=0;model.debug=false;model.bf_osd=false;model.link_edge_warning=false;model.show_hud=true;
            model.backend.vrx.connected=true;model.backend.vrx.mcs=5;
            uint64_t now=1000000;
            int idle=0,zooming=0;
            std::vector<uint32_t> previous;
            bool zoom_moved=true;
            for(int i=0;i<90;++i) {
                now+=16667;model.backend.vrx.stamp_us=now;
                if(i>=5) {
                    // A slow link at first, then the rate the zoom waits for.
                    model.reveal.picture(now,true,i<40?1.0f:8.0f,0);
                }
                model.reveal.tick(now,true);
                controller.tick(now);view.update(now);lv_refr_now(display.lv_display());
                const auto incremental=display.pixels();
                lv_obj_invalidate(lv_screen_active());lv_refr_now(display.lv_display());
                check(incremental==display.pixels(),"The idle screen giving way to the picture left stale pixels");
                const auto state=model.reveal.state();
                if(state==kestrel_ui::VideoReveal::State::Background) ++idle;
                else if(state==kestrel_ui::VideoReveal::State::Transition) {
                    // Its first frame is the artwork as it was (no jump), then
                    // each one moves.
                    // (Past t = 0.86 it has faded out: nothing left to move.)
                    const bool shown=kestrel_ui::VideoReveal::alpha(model.reveal.progress(now))>0;
                    if(zooming++&&shown&&previous==incremental) zoom_moved=false;
                }
                previous=incremental;
            }
            check(idle>=35,"The artwork through the link coming up and over the slow first pictures");
            if(zooming<20||!zoom_moved) std::fprintf(stderr,"zoom: %d frames, moved %d\n",zooming,int(zoom_moved));
            check(zooming>=20&&zoom_moved,"The zoom into the picture moves every frame");
            check(model.reveal.state()==kestrel_ui::VideoReveal::State::Live,"Live after the zoom");
        }
        lv_deinit();
        std::printf("PASS: %dp live/replay translation, bank ignored, held pose and damage, picking a side, zoom into the picture\n",height);
        return 0;
    } catch(const std::exception& e) {
        std::fprintf(stderr,"motion tests: %s\n",e.what());return 1;
    }
}
