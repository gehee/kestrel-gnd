#pragma once
// A mod's own look (assets.shader): two small functions in the language of the graphics chip. What may be in them, so
// that none can run for long, look at what is not its own, or get in the way of the goggles' program around it; and
// the trial they have in a process of their own before the goggles build them (app/shader_trial).
#include <memory>
#include <string>
#include <vector>

#include "base/scene3d.hpp"

namespace armod {

// Its text looked at: every loop has a number of turns that is written there, no function calls itself, nothing is
// looked up beyond its end, and no name is the goggles'. pixel: a color(), else a shape(). cost: how much is worked
// out for one place, in steps (one of four figures at once counts as one). False: why, with the line.
bool check_shader(const std::string& text, bool pixel, int* cost, std::string* why);
// "glow:1,wind:3" (or "-") as its figures; the names are looked at as well.
bool read_shader_values(const std::string& s, std::vector<scene3d::Shader::Value>* out, std::string* why);

constexpr double kStepNs = 0.125;                  // what a step takes for a place on the VRX Pro (from the trial of 12-30: 17 of them, 2.1 ns)
constexpr int kMostShapeSteps = 150, kMostColorSteps = 400;
constexpr double kMostNs = 12;                     // for one place of the picture; all of it is 2 million

std::string pack_shaders(const std::vector<scene3d::ShaderRef>& all);
bool unpack_shaders(const std::string& s, std::vector<std::shared_ptr<scene3d::Shader>>* all);

// The program that tries them ("" : there is none, and they are taken as they are: tests), and the word it is started with.
extern std::string shader_trial_program;
constexpr const char* kShaderTrialWord = "--try-shaders";

// It runs beside the goggles' program, which looks now and then: nothing waits for it.
class ShaderTrial {
public:
    ~ShaderTrial();
    enum State { kNone, kRunning, kPassed, kFailed };
    void start(const std::vector<scene3d::ShaderRef>& all);
    State poll();
    const std::string& why() const { return why_; }
    int which() const { return which_; }               // the shader that failed, from 1; 0: none in particular
    const std::vector<double>& ns() const { return ns_; }   // of each, for one place of the picture
private:
    void end(State s, const std::string& why = "");
    State state_ = kNone;
    int pid_ = -1, fd_ = -1, which_ = 0;
    size_t many_ = 0;
    double till_ = 0;
    std::string said_, why_;
    std::vector<double> ns_;
};

}  // namespace armod
