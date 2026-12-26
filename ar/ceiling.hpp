#pragma once
// The ceiling (AR panel > Ceiling): the height a drone may be flown to in the country set, or the
// one the pilot has set, as a soft net of light that fades in overhead when the quad comes near.
//
// It lies level, that far above the take-off - not above the ground under the quad, which the
// goggles do not know: over a hill the real limit is higher, over a valley lower. It is an aid:
// it is not legal advice, knows no zones, and stops no quad.
#include "ar/draw.hpp"
#include "ar/pose.hpp"

namespace ar {

struct CeilingText;
struct SceneState;

struct Ceiling {
    double metres = 0;       // above the take-off; 0: none known and none set
    char from[64] = "";      // whose it is: "FRANCE", "SET"; none known: why, "NO ONE LIMIT IN CHINA"
};

constexpr double kCeilingSeenM = 25.0;   // it fades in from this far under it,
constexpr double kCeilingNearM = 10.0;   // and is amber from here
constexpr double kNoCeilingM = 30.0;     // none known: said again above this

// The net, if it is near, onto out; and the words.
void draw_ceiling(const Pen& pen, const Ceiling& c, const SceneState& st);
// height: the quad's, above the take-off; flying: it is in the air.
void ceiling_text(const Ceiling& c, bool flying, double height, CeilingText* out);

}  // namespace ar
