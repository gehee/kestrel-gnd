#pragma once
// What a script asks of the shapes it brought: is something in a line of fire, how far is it, was it flown through or
// flown into. In the mod's own process, from its own files: the goggles take no part in it.
#include <cstdint>
#include <vector>

namespace modhost {

// Triangles in a model's own axes, in a tree of boxes.
class Tris {
public:
    void add(const float* a, const float* b, const float* c);
    void build();                                      // once, after the last add
    bool empty() const { return v_.empty(); }
    size_t count() const { return v_.size() / 9; }
    // The first that the line o + d * t meets, t from 0 to most. n: across the triangle (not of length 1).
    bool ray(const double* o, const double* d, double most, double* t, double* n = nullptr) const;
    // How near p comes to any of them; most: farther is not looked at (and is what comes back).
    double dist(const double* p, double most) const;
    // The way a flat opening faces, of length 1 (centre: its middle). False: it is not flat, its sides face all ways.
    bool across(double* n) const { for (int k = 0; k < 3; k++) n[k] = normal_[k]; return flat_; }
    double centre[3] = { 0, 0, 0 };
    double middle[3] = { 0, 0, 0 }, radius = 0;        // of the ball they fit into

private:
    struct Box { float lo[3], hi[3]; uint32_t first = 0, many = 0, left = 0; };   // many 0: two more, at left and left + 1
    void split(uint32_t box);
    std::vector<float> v_;
    std::vector<uint32_t> order_;
    std::vector<Box> box_;
    double normal_[3] = { 0, 0, 0 };
    bool flat_ = false;
};

}  // namespace modhost
