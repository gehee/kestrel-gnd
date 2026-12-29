#pragma once
// The courses kept on the goggles: one file each in a folder, in the course file's
// format (ar/course.hpp) with its name and when it was recorded on comment lines first:
//     # name COURSE 3
//     # recorded 1796441912
//     # best 13.690
// (best: its best lap, seconds, once one has been flown.) Other comment lines, such as the fpvOS
// Companion's "# takeoff lat lon" and "# class wing", stay as they are.
// Listed by where they are, so the AR page offers the ones near you.
#include <cstdint>
#include <string>
#include <vector>

#include "ar/course.hpp"

namespace ar {

struct CourseInfo {
    std::string id;            // its file's name, without .txt
    std::string name;          // "COURSE 3"
    int gates = 0;
    double lat = 0, lon = 0;   // its middle (the gates' average)
    double length_m = 0;       // round the gates, back to the first
    int64_t recorded = 0;      // unix seconds (0: not known)
    double best_s = 0;         // its best lap, seconds (0: none yet)
    double dist_m = -1;        // from where nearby() was asked (-1: not asked)
};

// Metres between two places (degrees), over the ground: haversine.
double distance_m(double lat0, double lon0, double lat1, double lon1);

class Library {
public:
    explicit Library(std::string dir) : dir_(std::move(dir)) {}
    const std::string& dir() const { return dir_; }

    std::vector<CourseInfo> list() const;
    // Within radius_m of (lat, lon), nearest first, each with its distance.
    std::vector<CourseInfo> nearby(double lat, double lon, double radius_m) const;
    bool find(const std::string& id, CourseInfo* info) const;
    bool load(const std::string& id, std::vector<Gate>* gates, std::vector<MarkerGeo>* markers = nullptr) const;
    // A new course, named after the last one's number plus one ("COURSE 4"); its id, ""
    // if it could not be written.
    std::string add(const std::vector<Gate>& gates, int64_t now_s, const std::vector<MarkerGeo>& markers = {});
    bool remove(const std::string& id);
    // Its best lap, kept in its file (written whole to a new file, then renamed over it).
    bool set_best(const std::string& id, double best_s);
    // For the fpvOS Companion (hud/ar_courses_page): a course's file as it is, "" if there is none
    // (or it is no file a course has), and a mark of what is in it, another when anything changes.
    std::string file(const std::string& id) const;
    static std::string mark(const std::string& text);
    // A course made elsewhere, from its file's text; id: put in that one's place, "": a new one, its
    // id then in `made`. Every line is checked, and one that is wrong refuses all of it; why is short
    // (63 characters: what the updater passes on). Only a name, numbers and the comment lines above are
    // kept. A best lap in it is not taken: it was not flown here. The one flown here stays with its
    // course while the gates are the same ones.
    std::string put(const std::string& id, const std::string& text, int64_t now_s, std::string* made = nullptr);
    static bool id_ok(const std::string& id);   // letters, numbers, - and _: 48 at most
    static constexpr int kMost = 200;           // courses put() goes up to
    // The older single course file, brought in as a course of its own, once: when the
    // folder has none and that file has gates. True if it was.
    bool import(const std::string& old_file, int64_t now_s);

private:
    std::string path(const std::string& id) const { return dir_ + "/" + id + ".txt"; }
    std::string dir_;
};

// A course's middle and length, from its gates.
CourseInfo describe(const std::vector<Gate>& gates);

}  // namespace ar
