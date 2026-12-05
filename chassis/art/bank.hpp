#pragma once

#include <stdint.h>

namespace chassis {
namespace art {

// Pixel indices are row-major. Each palette holds 256 RGBA entries, red in the
// least significant byte. Entry zero is transparent.
struct Sprite {
    int w;
    int h;
    const unsigned char* pixels;
    const uint32_t* palette;
};

extern const Sprite wheel;
extern const Sprite wells;
extern const Sprite wheels;
extern const Sprite body;
extern const Sprite meter;
extern const Sprite carriage;

// All glyphs share a 70-pixel line box, with the baseline 54 pixels from its top.
struct Glyph {
    int w;
    int h;
    int advance;
    const unsigned char* alpha;
};

const Glyph& glyph(unsigned char character);

}  // namespace art
}  // namespace chassis
