#pragma once
// What AR asks of the quad, one line for each: as it is, and what puts it right. Nothing here changes a
// setting of the flight controller: it is all read.
#include <string>
#include <vector>

#include "ar/status.hpp"

namespace ar {

// What is known besides what need_of goes by.
struct QuadFacts {
    Facts f;
    bool linked = true;
    bool asking = false;           // just linked: the flight controller is only now being asked
    double answers_hz = -1;        // how often its gyro comes, a second (under 0: not measured yet)
    bool gps_measured = false;     // f.gps_period_s is this quad's (0 then: as often as it is asked)
    bool have_modes = false;       // the list of its modes came
    bool user1 = false;            // USER1 is in it
    bool user1_on = false;         // and on, now
    int user1_switch = -1;         // and on a switch: 1, 0; -1 not said (asked while disarmed)
};

struct QuadItem {
    enum State { kOk, kWait, kFix } state = kOk;   // kWait: not known yet, or only said (a quad without a GPS)
    std::string name, value;
    std::string help;              // what it is for, and what to do
    std::string command;           // a line for Betaflight's CLI, "save" after it; empty: none
};

// Below this the view turns in steps (an F405 at Betaflight's own serial rate gives 17 of 50).
constexpr double kSlowestAnswersHz = 30;

std::vector<QuadItem> quad_check(const QuadFacts& q);
int quad_to_fix(const std::vector<QuadItem>& items);

// How often answers of one kind come, by the air unit's stamps on them. From the time between two, not
// counted: with a picture lost on the way the answers in it are too, and that is not the flight controller's doing.
class AnswerRate {
public:
    void add(double t);            // seconds
    double hz() const { return hz_; }   // under 0: not known yet
private:
    static constexpr int kGaps = 32;
    double last_ = -1e9, hz_ = -1;
    double gaps_[kGaps] = {};
    int n_ = 0;
};

}  // namespace ar
