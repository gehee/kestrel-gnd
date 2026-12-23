#pragma once
// Printed markers (AprilTag 36h11, numbers 0 to 99) read in a grey picture.
//
// From fr0gOS Live AR (github.com/fr0gzero/fr0gzero-Goggle, src/ar/ar_tags.c), MIT:
//   Copyright (c) 2022 The HDZero Goggle Project
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software
//   and associated documentation files (the "Software"), to deal in the Software without
//   restriction, including without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
//   Software is furnished to do so, subject to the following conditions:
//   The above copyright notice and this permission notice shall be included in all copies or
//   substantial portions of the Software.
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
//   BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
//   NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
//   DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// Changed here: any size of picture, no static memory, any number read, the search only.
#include <cstdint>
#include <vector>

namespace ar {

struct Tag {
    int id = 0;
    float u[4] = {}, v[4] = {};   // the black square's corners, clockwise from its own top left (pixel centres whole)
    float rough = 0;              // how far its sides are from straight, pixels
};

class TagReader {
public:
    static constexpr int kIds = 100;
    struct Pic { const uint8_t* px; int w, h; };
    // The markers in `im`. full (or null): the same picture twice the size, which the corners and
    // the cells are read from; the corners are in its pixels then.
    void read(const Pic& im, const Pic* full, std::vector<Tag>* out);

private:
    struct Run { int16_t y, a, b; int32_t c; };
    struct Blob { int16_t x0, y0, x1, y1; int n; };
    int find(int i);
    std::vector<uint8_t> lo_, hi_, mn_, mx_, thr_, dark_;
    std::vector<Run> run_;
    std::vector<int32_t> par_;
    std::vector<Blob> blob_;
};

// The 36 cells of marker id, row by row from the top left, the first the highest bit, 1 white.
uint64_t tag_code(int id);

}  // namespace ar
