#pragma once
// Best Settings' facts that every receiver has from the same parts: the air
// unit's camera modes and name, and the radio's link profile and caps
// (screen/best_settings.hpp). The screen's are the receiver's own to add.
#include <vector>

#include "screen/best_flow.hpp"
#include "system/air/camera.hpp"
#include "system/air/encoder.hpp"
#include "system/air/power.hpp"
#include "system/air/unit.hpp"
#include "system/gnd/radio.hpp"

namespace screen::best {

inline void air_facts(Facts& f, const std::vector<air::VideoMode>& list, const air::CameraState& c, const air::UnitState& u,
                      const air::EncoderState& e, const gnd::RadioState& g, bool linked) {
    f.cameras.clear();
    f.camera_now = -1;
    f.unit = u.info.get("model");
    f.unit_id = g.peer;
    const bool known = linked && c.mode_n && c.video_mode >= 0 && c.video_mode < int(list.size());
    if (known) {
        f.camera_now = c.video_mode;
        for (int i = 0; i < int(list.size()); i++) {
            const air::VideoMode& m = list[size_t(i)];
            // The one it runs too, whatever its features say (they come after it).
            if (i != c.video_mode && !air::video_mode_offered(u.modes_said, u.video_modes, u.features, i, m.need)) continue;
            f.cameras.push_back({i, m.size == "1080p" ? 1080 : m.size == "864p" ? 864 : 720, m.fps, i < 32 ? int(u.mode_fov[i]) : 0,
                                 !m.is_4x3()});
        }
    }
    const bool open8030 = g.radio_fw == 1;
    f.link_now = open8030 ? g.link_profile : kLeave;
    f.max_mcs = open8030 ? g.max_mcs : -1;
    f.max_bw_mhz = g.max_bw_mhz;
    f.kbps_now = u.info.kestrel ? e.max_kbps : kLeave;
}

inline void air_live(Live& l, const Facts& f, const gnd::RadioState& g, bool linked) {
    l.linked = linked;
    l.camera = f.camera_now;
    l.link = f.link_now;
    l.kbps = f.kbps_now;
    l.link_weak = linked && ar_mcs_label(g.link.rx_mcs_val) < 4;
}

}  // namespace screen::best
