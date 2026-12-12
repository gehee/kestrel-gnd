#include "ui/controller.hpp"
#include "ui/canopy.hpp"
#include <cmath>
#include <stdexcept>

namespace kestrel_ui {
void Controller::tick(uint64_t now) {
    auto& m = model_;
    // Pending edits belong to the connected unit. Drop them when its control
    // disappears or loses capability, including while the menu is closed.
    for (auto i = m.receiver_preview_.begin(); i != m.receiver_preview_.end();) {
        const auto control = m.backend.controls.find(i->first);
        if (control == m.backend.controls.end() || !control->second.enabled) {
            m.pending_.erase(i->first);
            i = m.receiver_preview_.erase(i);
        } else ++i;
    }
    const auto& media = m.backend.media;
    const gnd::LinkRange range_now = m.link_range(now);
    {
        const int was = warning_.level();
        warning_.update(now, m.backend.vrx.link_valid(now), range_now.blocks < 0 ? -1 : range_now.warning(),
                        media.video_monitored, media.video_stamp_us, m.backend.playback_busy);
        if (warning_.level() != was)
            printf("[UI] screen edge %s (range blocks %d, last picture %lld ms ago)\n",
                   warning_.level() == 2 ? "red" : warning_.level() == 1 ? "amber" : "clear", range_now.blocks,
                   media.video_stamp_us && now >= media.video_stamp_us ? (long long)((now - media.video_stamp_us) / 1000) : -1LL);
    }
    if (media.recording && (!was_recording_ || media.recording_id != recording_id_)) recording_since_ = now;
    was_recording_ = media.recording; recording_id_ = media.recording_id;
    const int arm = arm_state(now);
    const bool armed = arm == 1;
    if (armed && !was_armed_) armed_since_ = now;
    was_armed_ = armed;
    if (arm != wipe_arm_) {
        wipe_since_ = wipe_arm_ == -2 ? 0 : now;
        wipe_arm_ = arm;
        state_old_ = state_shown_;
    }
    if (!wipe_since_ || now < wipe_since_ || now - wipe_since_ >= uint64_t(canopy::kArmWipeUs)) state_shown_ = left_state(now);
    // Armed: the menu gets out of the way, wherever it is - a row, a value
    // being changed. Only on the arming itself, so it can still be opened
    // while armed (on the bench).
    if (arm >= 0) {
        if (arm == 1 && arm_seen_ == 0) {
            armed_edge_ = true;
            // The channel page sits over the video and takes the keys (OK
            // retunes): it goes with the menu it was opened from.
            if (m.channel_open) { m.channel_open = false; m.feedback.clear(); ++m.menu_version; }
            if (m.library_open) { m.library_open = false; ++m.menu_version; }
            if (m.stats_open) { m.stats_open = false; ++m.menu_version; }
            // The gallery too: a recording playing holds the screen in place
            // of the live video.
            if (m.scene == SceneMode::GalleryBrowse || m.scene == SceneMode::GalleryPlayback) {
                if (m.scene == SceneMode::GalleryPlayback && apply_receiver) {
                    try { apply_receiver("playback_stop", 0); } catch (const std::exception&) {}
                }
                set_scene(SceneMode::Live);
            }
            if (m.menu_open || m.scene == SceneMode::Menu) {
                if (m.stage == MenuStage::Edit) cancel_edit();
                m.menu_open = false;
                if (m.scene == SceneMode::Menu) m.scene = SceneMode::Live;
                m.stage = MenuStage::Pick;
                m.feedback.clear();
                ++m.menu_version;
            }
        }
        arm_seen_ = arm;
    }
    {
        // As the VRX Pro (measure_link): each tick, while linked.
        const bool linked = m.backend.vrx.link_valid(now) && m.backend.link.radio_valid;
        const auto& link = m.backend.link;
        link_quality_ = quality_average_.update(linked,
            linked ? arena::link_quality(arena::rung(m.backend.vrx.mcs), link.snr_db, link.fec_error) : 0.0f);
    }
    m.visual = canopy::link_visual(m.backend.vrx.link_valid(now), now, previous_, up_, down_);
    const auto& f = m.backend.flight;
    sag_.update(now, m.backend.vrx.link_valid(now),
                f.stamp_us && now >= f.stamp_us && now - f.stamp_us < 2000000 && f.have_cell_v, f.cell_v);
    if (m.menu_open) {
        if (m.side == 1 && m.tab == 0 && !m.backend.vrx.link_valid(now)) {
            if (m.stage == MenuStage::Edit) cancel_edit();
            m.tab = m.remembered_tab_[1] = 1; m.selected = 0; ++m.menu_version;
        }
        const auto menu = m.rows(now);
        if (m.stage == MenuStage::Edit && !m.edit_intact()) cancel_edit();
        m.selected = std::clamp(m.selected, 0, std::max(0, int(menu.size()) - 1));
    }
}
int Controller::arm_state(uint64_t now) const {
    const auto& f = model_.backend.flight;
    if (!f.stamp_us || now < f.stamp_us || now - f.stamp_us >= 2000000) return -1;
    return f.arm == 1 ? 1 : f.arm == 0 ? 0 : -1;
}
void Controller::open_menu() { model_.gallery_action_name.clear(); model_.gallery_delete_name.clear(); model_.menu_open = true; model_.stage = MenuStage::Pick; model_.scene = SceneMode::Live; model_.feedback.clear(); ++model_.menu_version; }
void Controller::set_scene(SceneMode scene) {
    model_.gallery_action_name.clear();model_.gallery_action=RecordingAction::Export;
    model_.gallery_delete_name.clear();model_.gallery_delete_chosen=false;
    if (model_.stage == MenuStage::Edit) cancel_edit();
    if(scene==SceneMode::GalleryPlayback) {
        model_.playback_hud_enabled=model_.show_hud;
        model_.playback_controls_visible=true;
    }
    model_.scene = scene;
    model_.menu_open = scene == SceneMode::Menu;
    model_.stage = MenuStage::Pick;
    model_.feedback.clear(); ++model_.menu_version;
}
bool Controller::live_row(const MenuRow& row) const {
    return row.live || (model_.menu.live_preferences && !model_.backend.controls.count(row.id));
}
void Controller::apply_live() {
    auto& m = model_;
    try {
        if (m.backend.controls.count(m.edit_id_)) {
            if (!apply_receiver) throw std::runtime_error("Receiver controls are not connected");
            const auto& choices = m.backend.controls.at(m.edit_id_).choices;
            const int index = m.setting(m.edit_id_);
            if (index < 0 || index >= int(choices.size())) throw std::runtime_error("Control choices changed");
            m.feedback = apply_receiver(m.edit_id_, choices[index].value);
        } else if (save_preferences) {
            save_preferences(m.preferences());
            m.feedback.clear();
        }
    } catch (const std::exception& error) {
        m.feedback = std::string("Not applied: ") + std::string(error.what()).substr(0, 80);
    }
}
void Controller::cancel_edit() {
    auto& m = model_;
    // A row applied as it was stepped stays where it was put.
    const auto menu = m.rows(monotonic_us());
    for (const auto& row : menu)
        if (row.id == m.edit_id_ && !row.heading && live_row(row)) {
            m.receiver_preview_.erase(m.edit_id_);
            m.edit_id_.clear(); m.stage = MenuStage::Browse; ++m.menu_version;
            return;
        }
    if (m.backend.controls.count(m.edit_id_)) m.receiver_preview_.erase(m.edit_id_);
    else if (!m.edit_id_.empty()) m.set_setting(m.edit_id_, m.edit_original_);
    m.pending_.erase(m.edit_id_);
    m.edit_id_.clear(); m.stage = MenuStage::Browse; m.feedback = "Change cancelled"; ++m.menu_version;
}
void Controller::key(Key key, bool repeat) {
    auto& m = model_;
    const bool arrow = key == Key::Up || key == Key::Down || key == Key::Left || key == Key::Right;
    if (repeat && (!m.key_repeat || !arrow)) return;
    ++m.key_count; m.last_key = key_name(key); ++m.menu_version;
    if (key == Key::Quit) { if (m.stage == MenuStage::Edit) cancel_edit(); m.quit = true; return; }
    if (!m.prompt.empty()) {
        // Enter and Back answer it; an arrow too (Calibrate Screen: it stops).
        if (key != Key::Menu && key != Key::Record) { m.prompt_answered = true; m.prompt_answer = key; }
        return;
    }
    if(m.backend.export_busy) {
        if(key==Key::Back && !repeat && apply_receiver) {
            try{m.feedback=apply_receiver("export_cancel",0);}catch(const std::exception& e){m.feedback=e.what();}
        }
        return;
    }
    if(m.scene==SceneMode::GalleryBrowse || m.scene==SceneMode::GalleryPlayback) {
        if(m.scene==SceneMode::GalleryBrowse && !m.gallery_delete_name.empty()) {
            if(key==Key::Back || key==Key::Menu || key==Key::Record) {
                m.gallery_delete_name.clear();m.gallery_delete_chosen=false;
                if(key!=Key::Back)m.gallery_action_name.clear();
            } else if(key==Key::Left) m.gallery_delete_chosen=false;
            else if(key==Key::Right) m.gallery_delete_chosen=true;
            else if(key==Key::Enter) {
                const auto name=m.gallery_delete_name;
                const bool remove=m.gallery_delete_chosen;
                m.gallery_delete_name.clear();m.gallery_delete_chosen=false;
                if(remove)m.gallery_action_name.clear();
                if(remove)try {
                    if(!apply_receiver)throw std::runtime_error("Recording storage is not connected");
                    m.feedback=apply_receiver("delete:"+name,0);
                }catch(const std::exception& e){m.feedback=e.what();}
            }
            return;
        }
        if(m.scene==SceneMode::GalleryBrowse && !m.gallery_action_name.empty()) {
            if(key==Key::Back || key==Key::Menu || key==Key::Record) {
                m.gallery_action_name.clear();m.feedback.clear();
            } else if(key==Key::Up || key==Key::Left) {
                m.gallery_action=RecordingAction::Export;m.feedback.clear();
            } else if(key==Key::Down || key==Key::Right) {
                m.gallery_action=RecordingAction::Delete;m.feedback.clear();
            } else if(key==Key::Enter) {
                if(m.gallery_action==RecordingAction::Delete) {
                    m.gallery_delete_name=m.gallery_action_name;
                    m.gallery_delete_chosen=false;m.feedback.clear();
                } else if(!m.recording_export_available()) {
                    m.feedback="HUD export unavailable";
                } else try {
                    if(!apply_receiver)throw std::runtime_error("Recording export is not connected");
                    m.feedback=apply_receiver("export:"+m.gallery_action_name,0);
                    m.gallery_action_name.clear();
                } catch(const std::exception& e) {m.feedback=e.what();}
            }
            return;
        }
        if(key==Key::Back || key==Key::Menu) {
            try {if(m.scene==SceneMode::GalleryPlayback && apply_receiver) apply_receiver("playback_stop",0);}
            catch(const std::exception& e) {m.feedback=e.what();return;}
            set_scene(key==Key::Back && m.scene==SceneMode::GalleryPlayback?SceneMode::GalleryBrowse:SceneMode::Live);
        } else if(m.scene==SceneMode::GalleryPlayback && key==Key::Enter) {
            try {if(apply_receiver) apply_receiver("playback_pause",0);}
            catch(const std::exception& e) {m.feedback=e.what();}
        } else if(m.scene==SceneMode::GalleryPlayback && key==Key::Up) {
            m.playback_hud_enabled=!m.playback_hud_enabled;
        } else if(m.scene==SceneMode::GalleryPlayback && key==Key::Down) {
            if(!repeat)m.playback_controls_visible=!m.playback_controls_visible;
        } else if(m.scene==SceneMode::GalleryPlayback && (key==Key::Left || key==Key::Right)) {
            try {if(apply_receiver)apply_receiver("playback_seek",key==Key::Left?-5:5);}
            catch(const std::exception& e) {m.feedback=e.what();}
        } else if(m.scene==SceneMode::GalleryBrowse) {
            const auto& clips=m.backend.recordings;
            const int last=std::max(0,int(clips.size())-1);
            if(key==Key::Up || key==Key::Left) m.gallery_selected=std::clamp(m.gallery_selected-1,0,last);
            if(key==Key::Down || key==Key::Right) m.gallery_selected=std::clamp(m.gallery_selected+1,0,last);
            if(key==Key::Record && !clips.empty()) {
                m.gallery_selected=std::clamp(m.gallery_selected,0,last);
                m.gallery_action_name=clips[m.gallery_selected].name;
                m.gallery_action=RecordingAction::Export;m.feedback.clear();
            }
            if(key==Key::Enter && !clips.empty()) {
                m.gallery_selected=std::clamp(m.gallery_selected,0,last);
                try {
                    if(!apply_receiver)throw std::runtime_error("Playback is not connected");
                    apply_receiver("play:"+clips[m.gallery_selected].name,0);
                    set_scene(SceneMode::GalleryPlayback);
                } catch(const std::exception& e) {m.feedback=e.what();}
            }
        }
        return;
    }
    if (m.stats_open) {
        // The stats page: up closer in, down further back (the VRX Pro's), back or left close it.
        if (key == Key::Back || key == Key::Menu || key == Key::Left) { m.stats_open = false; ++m.menu_version; return; }
        if (key == Key::Up) m.stats_window = std::max(0, m.stats_window - 1);
        else if (key == Key::Down) m.stats_window = std::min(4, m.stats_window + 1);
        return;
    }
    if (m.library_open) {
        // The trick library: up and down choose, OK flies it again, back or left close it.
        const int n = m.backend.trick_library ? int(m.backend.trick_library->size()) : 0;
        if (key == Key::Back || key == Key::Menu || key == Key::Left || n == 0) { m.library_open = false; ++m.menu_version; return; }
        if (key == Key::Up) m.library_selected = (m.library_selected + n - 1) % n;
        else if (key == Key::Down) m.library_selected = (m.library_selected + 1) % n;
        else if (key != Key::Enter) return;
        m.library_since_us = monotonic_us();
        return;
    }
    if (m.channel_open) {
        // RADIO > Channel's page, as the VRX Pro's always took its keys: the
        // cursor walks AUTO, then the channels by frequency; Up
        // goes to the quietest the pilot may use (any, without rules),
        // Down to the link's; OK acts at once, and on what is already in
        // force does nothing.
        const auto& scan=m.backend.channels;
        if(key==Key::Back || key==Key::Menu) {m.channel_open=false; m.feedback.clear(); return;}
        std::vector<int> choices{Model::kChannelAuto};
        for(const auto& c:scan.readings) choices.push_back(c.mhz);
        auto at=std::find(choices.begin(),choices.end(),m.channel_mhz);
        int index=at==choices.end()?0:int(at-choices.begin());
        if(key==Key::Left || key==Key::Right) {
            index=std::clamp(index+(key==Key::Left?-1:1),0,int(choices.size())-1);
            m.channel_mhz=choices[index]; m.feedback.clear();
        } else if(key==Key::Down) {
            for(const auto& c:scan.readings) if(c.mhz==scan.current_mhz) m.channel_mhz=c.mhz;
            m.feedback.clear();
        } else if(key==Key::Up) {
            const ChannelReading* best=nullptr;
            for(int pass=0;pass<2 && !best;++pass) for(const auto& c:scan.readings)
                if(c.peak_dbm!=0 && (pass || c.permitted) && (!best || c.peak_dbm<best->peak_dbm)) best=&c;
            if(best) m.channel_mhz=best->mhz;
            m.feedback.clear();
        } else if(key==Key::Enter) {
            if(m.channel_mhz<=0) {
                // Not offered (no country, or nothing allowed there): said on
                // the page, in the danger colour, for 3 s.
                if(!scan.auto_channels) {m.channel_refused_us=monotonic_us(); m.feedback.clear(); return;}
                if(scan.mode>=0) return;   // AUTO, or AUTO HOP (RADIO > Channel Hop), already
            } else if(m.channel_mhz==scan.current_mhz && scan.mode<0) return;   // already fixed there
            try {
                if(!apply_receiver) throw std::runtime_error("Receiver controls are not connected");
                m.feedback=apply_receiver("channel",m.channel_mhz);
            } catch(const std::exception& e) {m.feedback=e.what();}
        }
        return;
    }
    if (!m.hud_visible()) {
        if (key == Key::Back) set_scene(SceneMode::Live);
        else if (key == Key::Menu) open_menu();
        return;
    }
    if (key == Key::Menu) {
        if (m.menu_open) { m.edit_id_.clear(); m.menu_open = false; m.stage = MenuStage::Pick; m.scene = SceneMode::Live; }
        else open_menu();
        return;
    }
    if (!m.menu_open) {
        if(key==Key::Enter)open_menu();
        else if(key==Key::Back) {
            const auto gallery=m.backend.controls.find("gallery");
            if(gallery!=m.backend.controls.end() && gallery->second.enabled)set_scene(SceneMode::GalleryBrowse);
        }
        return;
    }
    if (m.stage == MenuStage::Edit) {
        if (!m.edit_intact()) { cancel_edit(); return; }
        const auto menu = m.rows(monotonic_us());
        if (key == Key::Back || key == Key::Left) {
            if (live_row(menu[m.selected])) m.receiver_preview_.erase(m.edit_id_);
            m.edit_id_.clear(); m.stage = MenuStage::Browse; return;
        }
        if (key == Key::Up || key == Key::Down) {
            const int n = int(menu[m.selected].options.size());
            if (n) {
                m.set_setting(m.edit_id_, (m.setting(m.edit_id_) + (key == Key::Down ? 1 : n - 1)) % n);
                if (live_row(menu[m.selected])) apply_live();
                else if (m.setting(m.edit_id_) == m.edit_original_) m.pending_.erase(m.edit_id_);
                else m.pending_[m.edit_id_] = m.edit_original_;
            }
        } else if (key == Key::Enter && live_row(menu[m.selected])) {
            // Applied as it was stepped: OK only closes it.
            m.receiver_preview_.erase(m.edit_id_);
            m.edit_id_.clear(); m.stage = MenuStage::Browse;
        } else if (key == Key::Enter) {
            try {
                if (m.backend.controls.count(m.edit_id_)) {
                    if (!apply_receiver) throw std::runtime_error("Receiver controls are not connected");
                    const auto& choices=m.backend.controls.at(m.edit_id_).choices;
                    const int index=m.setting(m.edit_id_);
                    if (index<0 || index>=int(choices.size())) throw std::runtime_error("Control choices changed");
                    m.feedback=apply_receiver(m.edit_id_,choices[index].value);
                    m.receiver_preview_.erase(m.edit_id_);
                } else if (save_preferences) {
                    Model committed = m;
                    for (const auto& pending : m.pending_)
                        if (pending.first != m.edit_id_) committed.set_setting(pending.first, pending.second);
                    save_preferences(committed.preferences()); m.feedback.clear();
                }
                else m.feedback.clear();
            } catch (const std::exception& error) {
                if (m.backend.controls.count(m.edit_id_)) m.receiver_preview_.erase(m.edit_id_);
                else m.set_setting(m.edit_id_, m.edit_original_);
                m.feedback = std::string("Save failed; cancelled: ") + std::string(error.what()).substr(0, 80);
            }
            m.pending_.erase(m.edit_id_);
            m.edit_id_.clear(); m.stage = MenuStage::Browse;
        }
        return;
    }
    if (key == Key::Back) {
        if (m.stage == MenuStage::Browse) m.stage = MenuStage::Pick;
        else { m.menu_open = false; m.scene = SceneMode::Live; }
        m.feedback.clear(); return;
    }
    if (m.stage == MenuStage::Pick) {
        if (key == Key::Left) m.side = 0;
        else if (key == Key::Right) m.side = 1;

        else if (key == Key::Enter) {
            m.tab = m.remembered_section(); m.selected = m.first_row(monotonic_us()); m.stage = MenuStage::Browse;
        }
        return;
    }
    m.feedback.clear();
    const auto menu = m.rows(monotonic_us());
    if (menu.empty()) return;
    m.selected = std::clamp(m.selected, 0, int(menu.size()) - 1);
    if (key == Key::Up || key == Key::Down) {
        const int step = key == Key::Down ? 1 : int(menu.size()) - 1;
        for (size_t i = 0; i < menu.size(); ++i) {
            m.selected = (m.selected + step) % int(menu.size());
            if (!menu[m.selected].heading) break;
        }
    }
    else if (key == Key::Left || key == Key::Right) {
        const auto tabs = m.side_tabs();
        const auto found = std::find(tabs.begin(), tabs.end(), m.tab);
        int index = found == tabs.end() ? 0 : int(found - tabs.begin());
        index = std::clamp(index + (key == Key::Right ? 1 : -1), 0, int(tabs.size()) - 1);
        m.remembered_tab_[m.side] = m.tab = tabs[index]; m.selected = m.first_row(monotonic_us());
    } else if (key == Key::Enter && menu[m.selected].action) {
        if(menu[m.selected].id=="gallery") {set_scene(SceneMode::GalleryBrowse);return;}
        if(menu[m.selected].id=="stats") {m.stats_open=true; return;}
        if(menu[m.selected].id=="trick_library") {
            m.library_open=true; m.library_since_us=monotonic_us();
            if(m.library_selected<0) m.library_selected=0;
            return;
        }
        if(menu[m.selected].id=="channel") {
            // On the link's channel, as the VRX Pro opens it (AUTO when it is not listed).
            m.channel_open=true; m.channel_refused_us=0; m.channel_mhz=Model::kChannelAuto;
            for(const auto& c:m.backend.channels.readings) if(c.mhz==m.backend.channels.current_mhz) m.channel_mhz=c.mhz;
            return;
        }
        try {
            if (!apply_receiver) throw std::runtime_error("Receiver controls are not connected");
            m.feedback=apply_receiver(menu[m.selected].id,0);
        } catch (const std::exception& e) { m.feedback=e.what(); }
    } else if (key == Key::Enter && menu[m.selected].editable) {
        m.edit_tab_ = m.tab; m.edit_id_ = menu[m.selected].id;
        m.edit_original_ = m.pending(m.edit_id_) ? m.pending_.at(m.edit_id_) : m.setting(m.edit_id_); m.stage = MenuStage::Edit;
    }
}
} // namespace kestrel_ui
