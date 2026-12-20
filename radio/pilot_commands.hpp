#pragma once
#include "radio/radio.hpp"
#include <algorithm>
#include <deque>

namespace radio {
// Settings saved while listening must reach the pilot after listener teardown.
// Keep the latest of each setting in request order; never replay one-shot actions.
class DeferredPilotCommands {
public:
    bool defer(const Command& c) {
        if (std::holds_alternative<cmd::Spectator>(c) ||
            std::holds_alternative<cmd::RequestKeyframe>(c) ||
            std::holds_alternative<cmd::Bind>(c) ||
            std::holds_alternative<cmd::ScanScreen>(c) ||
            std::holds_alternative<cmd::CameraSetting>(c) ||
            std::holds_alternative<cmd::AirLogs>(c) ||
            std::holds_alternative<cmd::VideoMode>(c)) return false;
        // Only a fixed-channel RF command is persisted by Model::save.
        if (const auto* rf = std::get_if<cmd::RfControl>(&c))
            if (rf->fixed_mhz < 0) return false;
        const auto old = std::find_if(pending_.begin(), pending_.end(),
                                     [&](const Command& p) { return p.index() == c.index(); });
        if (old != pending_.end()) pending_.erase(old);
        pending_.push_back(c);
        return true;
    }
    std::deque<Command> take() {
        std::deque<Command> result;
        result.swap(pending_);
        return result;
    }
private:
    std::deque<Command> pending_;
};
}
