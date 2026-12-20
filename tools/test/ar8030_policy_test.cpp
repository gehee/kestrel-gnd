#include "radio/ar8030_policy.hpp"
#include "radio/link_recovery.hpp"
#include "radio/pilot_commands.hpp"
#include <cstdio>
#include <unistd.h>

int main() {
    // Even a disconnected or failed write reserves the cooldown; spectators
    // cannot request a keyframe or consume a pilot's next request time.
    uint64_t asked=0;
    if (!radio::keyframe_request_due(10000,asked,false) || asked!=10000 ||
        radio::keyframe_request_due(10001,asked,false) ||
        radio::keyframe_request_due(11499,asked,false) ||
        !radio::keyframe_request_due(11500,asked,false) || asked!=11500 ||
        radio::keyframe_request_due(13000,asked,true) || asked!=11500 ||
        radio::keyframe_request_due(11000,asked,false) ||
        !radio::keyframe_request_due(13000,asked,false)) return 9;
    // Settings are coalesced in last-request order, so a later fixed/auto
    // channel selection cannot be overwritten by an older one on returning.
    radio::DeferredPilotCommands pending;
    if (!pending.defer(radio::cmd::Firmware{0}) ||
        !pending.defer(radio::cmd::RegionChanged{}) ||
        !pending.defer(radio::cmd::AntiFlicker{50}) ||
        !pending.defer(radio::cmd::AntiFlicker{60}) ||
        !pending.defer(radio::cmd::Firmware{1}) ||
        !pending.defer(radio::cmd::MaxBandwidth{40}) ||
        !pending.defer(radio::cmd::MaxBandwidth{20}) ||
        !pending.defer(radio::cmd::ChannelHop{1}) ||
        !pending.defer(radio::cmd::RfControl{radio::RF_CHAN,5839000,5839}) ||
        pending.defer(radio::cmd::RequestKeyframe{}) ||
        pending.defer(radio::cmd::Bind{}) ||
        pending.defer(radio::cmd::ScanScreen{true}) ||
        pending.defer(radio::cmd::CameraSetting{radio::CAM_EV,1}) ||
        pending.defer(radio::cmd::VideoMode{1}) ||
        pending.defer(radio::cmd::RfControl{radio::RF_TX_POWER,25,-1})) return 10;
    auto saved=pending.take();
    if (saved.size()!=6 || !pending.take().empty() ||
        !std::holds_alternative<radio::cmd::RegionChanged>(saved[0]) ||
        std::get<radio::cmd::AntiFlicker>(saved[1]).hz!=60 ||
        std::get<radio::cmd::Firmware>(saved[2]).firmware!=1 ||
        std::get<radio::cmd::MaxBandwidth>(saved[3]).mhz!=20 ||
        !std::holds_alternative<radio::cmd::ChannelHop>(saved[4]) ||
        !std::holds_alternative<radio::cmd::RfControl>(saved[5])) return 11;
    // A retune that stays disconnected must recover without another event;
    // short retunes and a restored link must keep the existing video path.
    if (radio::retune_grace_expired(5000, 0, 0) ||
        radio::retune_grace_expired(4000, 1000, 0) ||
        radio::retune_grace_expired(4001, 1000, 2) ||
        !radio::retune_grace_expired(4001, 1000, 0) ||
        !radio::retune_grace_expired(4001, 1000, 1) ||
        radio::retune_grace_expired(4001, 1000, -1)) return 7;   // -1: no reading yet, not down
    char path[] = "/tmp/kestrel-policy-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 1;
    close(fd);
    {
        Settings saved;
        saved.load(path);
        saved.set(radio::setting::ar8030_max_bw_mhz, 20);
        saved.set(radio::setting::ar8030_max_mcs, 8);
        saved.set(radio::setting::ar8030_steady, 1);
        saved.set(radio::setting::ar8030_chan_mhz, 5839);
        saved.set(radio::setting::ar8030_frame_mode, 0);
        saved.set(radio::setting::spectator_mode, 1);
        saved.set(radio::setting::spectator_frequency, 5839);
        saved.set(radio::setting::spectator_stream_id, 246);
        saved.flush();
    }
    Settings reloaded;
    reloaded.load(path);
    unlink(path);
    Ar8030Config cfg;
    ar8030_load_policy(cfg, reloaded);
    if (cfg.max_bw_mhz != 20 || cfg.max_mcs != 8 || cfg.steady != 1 ||
        cfg.chan_fixed_mhz != 5839 || cfg.chan_hop != 0 || cfg.frame_mode != 0) return 2;
    if (cfg.spectator.mode!=1 || cfg.spectator.frequency_mhz!=5839 ||
        cfg.spectator.stream_id!=246 || !gnd::valid(cfg.spectator)) return 8;
    Settings defaults;
    ar8030_load_policy(cfg, defaults, 20);
    if (cfg.max_bw_mhz != 20 || cfg.spectator.mode!=0) return 5;
    ar8030_load_policy(cfg, defaults);
    if (cfg.max_bw_mhz != 40) return 6;
    Settings automatic;
    automatic.set(radio::setting::ar8030_max_bw_mhz, 0);
    ar8030_load_policy(cfg, automatic);
    if (cfg.max_bw_mhz != 0 || cfg.max_mcs != -1 || cfg.steady != 0 ||
        cfg.chan_fixed_mhz != 0 || cfg.frame_mode != 2) return 3;
    automatic.set(radio::setting::ar8030_max_bw_mhz, -10);
    automatic.set(radio::setting::ar8030_max_mcs, 99);
    automatic.set(radio::setting::ar8030_chan_mhz, 100);
    ar8030_load_policy(cfg, automatic);
    if (cfg.max_bw_mhz != 40 || cfg.max_mcs != -1 || cfg.chan_fixed_mhz != 0) return 4;
    // Channels are judged against the band at 20 MHz, or a narrower cap.
    if (radio::region_bw_mhz(0) != 20 || radio::region_bw_mhz(40) != 20 || radio::region_bw_mhz(20) != 20 ||
        radio::region_bw_mhz(10) != 10 || radio::region_bw_mhz(5) != 5) return 5;
    automatic.set(radio::setting::spectator_mode, 1);
    automatic.set(radio::setting::spectator_frequency, 100);
    ar8030_load_policy(cfg, automatic);
    if (!cfg.spectator.mode || gnd::valid(cfg.spectator)) return 9;
    std::puts("Persisted radio policy restored and validated");
}
