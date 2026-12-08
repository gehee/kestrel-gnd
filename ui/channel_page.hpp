#pragma once
// RADIO > Channel's page in words, as both receivers show it (the VRX Pro's
// in hud/osd_channel.cpp, the AR9311s' in ui_lvgl/view.cpp): the mode in
// force, the row's value, the headline on AUTO, and RADIO > Channel Hop.
#include "ui/backend_state.hpp"
#include <string>

namespace kestrel_ui {
// The mode in force: -1 FIXED (a channel picked, or no automatic mode offered
// here), 0 AUTO, 1 AUTO HOP.
inline int channel_mode(bool automatic,int auto_channels,int hop) {return automatic && auto_channels>0 ? (hop?1:0) : -1;}
inline const char* channel_mode_name(int mode) {return mode==1?"AUTO HOP":mode==0?"AUTO":"FIXED";}
// RADIO > Channel's value: where the link is, and how it got there.
inline std::string channel_row_text(int mhz,int mode) {
    return mhz>0?std::to_string(mhz)+" MHz  "+channel_mode_name(mode):"--";
}
// The page's headline on AUTO: the automatic mode in force (AUTO HOP is
// RADIO > Channel Hop's), what OK does from a picked channel, or why AUTO is
// not offered.
inline std::string channel_auto_text(const ChannelState& c) {
    if(c.country<0) return "AUTO   -   not available: set SYSTEM > Time Zone first";
    if(!c.auto_channels) return "AUTO   -   not available: no channel allowed in "+c.country_name;
    const std::string n=std::to_string(c.auto_channels);
    if(c.mode==1) return "AUTO HOP   -   the air unit hops by itself on "+n+" allowed in "+c.country_name;
    return "AUTO   -   "+std::string(c.mode==0?"":"OK: ")+"the quietest of "+n+" allowed in "+c.country_name+" at link-up";
}
// RADIO > Channel Hop, both receivers': ON is AUTO HOP, OFF plain AUTO (or a
// channel picked on the page, which turns it off). Offered where AUTO is;
// `usable` and `why`: whether the radio takes channel changes now, and why not.
inline void channel_hop_control(BackendState& b,bool usable,const std::string& why) {
    const ChannelState& s=b.channels;
    auto& c=b.controls["channel_hop"]; c={}; c.known=true;
    c.enabled=usable && s.auto_channels>0;
    c.value=s.mode==1?1:0;
    c.choices={{0,"OFF"},{1,"ON"}};
    c.text=c.choices[size_t(c.value)].label;
    c.reason=!usable?why:s.country<0?"Set SYSTEM > Time Zone first: the air unit hops only on channels your country allows.":
             !s.auto_channels?"No channel is allowed in "+s.country_name+".":"";
    const std::string n=std::to_string(s.auto_channels);
    c.choice_help={"The link stays on one channel: AUTO's quietest at link-up, or the one picked on RADIO > Channel.",
                   "The air unit hops by itself on the "+n+" channels allowed in "+s.country_name+
                   ". Picking a channel on RADIO > Channel turns it off."};
}
// The page's top right: where the link is now.
inline std::string channel_link_text(const ChannelState& c) {
    std::string s="LINK "+(c.current_mhz>0?std::to_string(c.current_mhz)+" MHz":std::string("--"))+"  "+channel_mode_name(c.mode);
    if(c.country>=0) s+="   "+c.country_code;
    return s;
}
} // namespace kestrel_ui
