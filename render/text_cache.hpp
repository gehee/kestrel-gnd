#pragma once
// Strings rendered once with cairo into a GL texture each, kept for reuse:
// the HUD draws the same few hundred strings every frame.

#include <GLES2/gl2.h>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>

namespace render {

class TextCache {
public:
    struct Entry {
        GLuint tex;
        int w, h;
        float text_w;
        std::string text;
        // Touched on every hit so eviction can pick the genuinely coldest
        // entry. The old code evicted text_cache.begin() - the alphabetically
        // first key - which threw away hot short strings ("0", "1", ...) and
        // re-rendered them through cairo on the very next frame.
        uint64_t last_used = 0;
    };

    // Renders `text` into the cache if it is not there yet. True: it was not.
    bool ensure(const char* text, bool large = false);
    // The entry for `text`, rendered first if need be; null if it can't be.
    const Entry* get(const char* text, bool large = false);
    // Rendered width of `text` at `scale`, in the units text drawing uses for
    // right-alignment. Measured, not rendered, for a string not cached.
    float width(const char* text, float scale);

    // A figure that is another every picture (a lap's clock) is set from letters rendered once, all in
    // one texture: a texture of its own for each new string takes the RK3568 1.5 ms. Letter by letter it
    // is the same picture, to the byte (whole advances, no kerning).
    static constexpr int kSheetW = 1024, kSheetH = 256;
    struct Letter { short x = 0, y = 0, w = 0, off = 0; float advance = 0; };   // in the sheet; off: from where the pen is
    struct Set {
        GLuint tex = 0;
        float text_w = 0;
        int n = 0;
        const Letter* letter[64];
        float at[64];                     // where the pen is for each
    };
    // The letters of `text`: false when it has no digit, when not all of it is in the sheet, or when it is
    // a string rendered whole already.
    bool letters(const char* text, Set* out);

private:
    static int index(const char*& s);     // of the next letter in the sheet, -1: not in it
    bool sheet();
    static constexpr int kLetters = 98;   // ' ' to '~', the middle dot, the minus, the degree sign
    Letter letter_[kLetters];
    GLuint sheet_ = 0;
    bool no_sheet_ = false;
    std::map<std::string, Entry> text_cache;
    uint64_t text_cache_clock = 0;
    // Advances of strings measured and not rendered: a page that wraps its words asks for the same
    // hundred every frame, and cairo shapes each anew.
    static constexpr size_t kMostWidths = 4000;
    std::unordered_map<std::string, float> widths_;
};

}  // namespace render
