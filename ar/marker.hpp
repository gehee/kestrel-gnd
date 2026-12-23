#pragma once
// A printed marker (ar/tag) standing by the course, e.g. at the start gate.
//
// The GPS is off by a metre or so, and by another metre an hour later; the corners followed in
// the picture (ar/ground) hold the gates still but cannot tell. A marker can: where it stands is
// worked out as the course is recorded, from where the pose had it, and kept with the course.
// Seen again, on any later lap or day, how far it seems from there is how far off the pose is.
// It needs no measuring but its size, and may stand, lean or lie anywhere.
#include <vector>

#include "ar/geom.hpp"
#include "ar/ground.hpp"
#include "ar/lens.hpp"
#include "ar/tag.hpp"

namespace ar {

struct Marker {
    int id = 0;
    double size = 0;       // the black square's side, m
    Vec3 c;                // its middle, NED
    Quat q;                // world from marker: x to its right, y down it, z into it
    // Its corners, clockwise from its own top left.
    Vec3 corner(int i) const {
        const double h = size / 2;
        return c + rotate(q, { i == 1 || i == 2 ? h : -h, i >= 2 ? h : -h, 0 });
    }
};

// A marker seen: the directions of its four corners, camera axes, unit.
struct Sighting {
    double t = 0;
    int id = 0;
    Vec3 ray[4];
};

// Where a marker is, from some sightings of it and the camera's pose at each. False: they do not
// agree, or are too far away to say.
struct SeenFrom { Quat q; Vec3 p; Sighting s; };
bool place_marker(const std::vector<SeenFrom>& from, double size, Marker* out);

// Reads them in a picture (full: the same, twice the size, or null), lens the picture's: every
// one seen, and the corners of those whose place is known.
class MarkerEye {
public:
    void look(const TagReader::Pic& im, const TagReader::Pic* full, const Lens& lens, double t, const std::vector<Marker>& known,
              std::vector<Sighting>* seen, std::vector<Known>* corners);
private:
    TagReader reader_;
    std::vector<Tag> tags_;
};

// How large it looks: the angle between its corners, radians, the longest side.
double marker_angle(const Sighting& s);

}  // namespace ar
