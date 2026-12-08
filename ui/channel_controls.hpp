#pragma once
// RADIO > Channel: the radio's scan as the channel page shows it, each
// channel judged by the region's rules, and what OK on a channel does.
#include "ui/backend_state.hpp"
#include "region/rule_label.hpp"
#include "region/zones.hpp"
#include "system/gnd/radio.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <stdexcept>

namespace kestrel_ui {
class ChannelControls {
public:
    explicit ChannelControls(gnd::Radio& radio) : radio_(radio) {}
    void update(BackendState& state,uint64_t now,bool open) {
        if(open!=open_) {radio_.scan_screen(open); open_=open;}
        gnd::ScanSample sample;
        while(radio_.take_scan(sample)) {
            scan_=sample;
            for(int i=0;i<std::clamp(sample.chan_num,0,64);++i) {
                const int freq=sample.freq_mhz[i], power=sample.power_dbm[i];
                auto& peak=peaks_[freq];
                gnd::hold_scan_peak(peak.first,peak.second,power,now);
            }
        }
        const auto radio=radio_.state();
        auto& control=state.controls["channel"]; control={}; control.known=true; control.action=true;
        const bool fresh=scan_.last_update_ms && now/1000>=scan_.last_update_ms && now/1000-scan_.last_update_ms<6000;
        control.enabled=state.service.connected && state.vrx.link_valid(now) && fresh && (radio.rf_caps&gnd::RF_CAP_CHAN);
        control.text=radio.chan_auto?"AUTO":"MANUAL";
        control.reason=fresh?"OK opens the live channel scan.":"Waiting for a channel scan from the radio.";
        if(!state.service.connected || !state.vrx.link_valid(now)) control.reason="Connect an air unit.";
        else if(!(radio.rf_caps&gnd::RF_CAP_CHAN)) control.reason="This radio does not expose channel selection.";
        // Scan bars update at 14 Hz, numeric labels at a bounded rate in View.
        auto& result=state.channels;
        const int bw=std::max(1,int(std::lround(std::atof(gnd::bw_step_label(radio.link.bw_step)))));
        const int country=zones::selected_country();
        if(scan_.last_update_ms!=last_scan_ || result.fresh!=fresh || result.current_mhz!=radio.link.tx_freq ||
           result.automatic!=radio.chan_auto || generation_!=zones::generation() || licensed_!=zones::licensed() || bw_!=bw) {
            result.fresh=fresh; result.current_mhz=radio.link.tx_freq; result.automatic=radio.chan_auto;
            result.readings.clear(); ++result.revision;
            for(int i=0;i<std::clamp(scan_.chan_num,0,64);++i) {
                const int freq=scan_.freq_mhz[i], power=scan_.power_dbm[i];
                if(freq<4000 || freq>7000 || power>0 || power< -160) continue;
                const auto v=zones::judge(country,freq,bw,zones::licensed());
                // The VRX Pro channel page's words (region/rule_label.hpp).
                result.readings.push_back({freq,power,peaks_[freq].first,v.state==zones::kAllowed || v.state==zones::kNoRules,
                                           zones::rule_label(v)});
            }
            std::sort(result.readings.begin(),result.readings.end(),[](const auto& a,const auto& b){return a.mhz<b.mhz;});
            last_scan_=scan_.last_update_ms; generation_=zones::generation(); licensed_=zones::licensed(); bw_=bw;
        }
    }
    std::string apply(int mhz,const BackendState& state) {
        const auto at=state.controls.find("channel");
        if(at==state.controls.end() || !at->second.enabled) throw std::runtime_error("Channel scan is unavailable");
        // AUTO: no longer FIXED (the saved channel forgotten, AUTO's pick made
        // now), then the ground searches again - as the VRX Pro page does.
        if(!mhz) {radio_.set_channel_auto(false); radio_.search_channels();}
        else {
            const auto& readings=state.channels.readings;
            if(std::none_of(readings.begin(),readings.end(),[&](const auto& c){return c.mhz==mhz;}))
                throw std::runtime_error("Channel is no longer in the radio's scan");
            radio_.set_channel(mhz);
        }
        return mhz?"Channel change requested":"Automatic channel search requested";
    }
private:
    gnd::Radio& radio_; gnd::ScanSample scan_{};
    std::map<int,std::pair<int,uint64_t>> peaks_;
    uint64_t last_scan_=0;
    uint32_t generation_=0;
    bool open_=false,licensed_=false;
    int bw_=0;
};
} // namespace kestrel_ui
