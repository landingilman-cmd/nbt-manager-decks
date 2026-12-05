// Test the same software framebuffer and controller API used by the head unit.
// Host input below is synthetic. The replay screen uses the embedded recording.
#include "../screen.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

namespace {
using namespace chassis;
const uint32_t guard = 0x1155ee77;
uint32_t storage[Width * Height + 2];
uint32_t* const pixels = storage + 1;

uint64_t region(int x, int y, int w, int h) {
    uint64_t hash = 14695981039346656037ull;
    for (int row = y; row < y + h; ++row)
        for (int col = x; col < x + w; ++col) {
            hash ^= pixels[row * Width + col];
            hash *= 1099511628211ull;
        }
    return hash;
}

void capture(const char* path) {
    FILE* f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6\n%d %d\n255\n", Width, Height);
    unsigned char line[Width * 3];
    for (int row = 0; row < Height; ++row) {
        for (int col = 0; col < Width; ++col) {
            const uint32_t pixel = pixels[row * Width + col];
            assert((pixel >> 24) == 255);
            line[col * 3] = static_cast<unsigned char>(pixel);
            line[col * 3 + 1] = static_cast<unsigned char>(pixel >> 8);
            line[col * 3 + 2] = static_cast<unsigned char>(pixel >> 16);
        }
        assert(fwrite(line, 1, sizeof(line), f) == sizeof(line));
    }
    assert(fclose(f) == 0);
}

void draw(Screen& s, const Signals& input, uint64_t now, bool permission = true) {
    assert(s.paint(pixels, input, permission, now));
    assert(storage[0] == guard && storage[Width * Height + 1] == guard);
}
}

int main(int argc, char** argv) {
    using namespace chassis;
    assert(argc == 3);
    storage[0] = storage[Width * Height + 1] = guard;
    Signals live = {};
    Screen view;
    assert(!view.replaying() && !view.paint(nullptr, live, true, 0));
    draw(view, live, 0, false);
    const uint64_t denied = region(0, 415, Width, 65);
    draw(view, live, 1);
    assert(region(0, 415, Width, 65) != denied);
    const uint64_t idle = region(0, 0, Width, Height);
    const uint64_t idleWheel = region(0, 138, 430, 260);
    const uint64_t idleMeter = region(850, 138, 430, 260);
    const uint64_t idleTravel = region(432, 138, 416, 260);
    capture(argv[1]);
    assert(!view.paint(pixels, live, true, 2));

    live.steering_deg = {0, 100, true};
    live.lateral_g = {0, 100, true};
    draw(view, live, 100);
    assert(region(0, 138, 430, 260) != idleWheel);
    assert(region(850, 138, 430, 260) != idleMeter);
    assert(region(432, 138, 416, 260) == idleTravel);
    const uint64_t zeroWheel = region(0, 138, 430, 260);
    const uint64_t zeroMeter = region(850, 138, 430, 260);
    live.steering_deg = {-40, 120, true};
    live.lateral_g = {.63, 120, true};
    draw(view, live, 120);
    assert(region(0, 138, 430, 260) != zeroWheel);
    assert(region(850, 138, 430, 260) != zeroMeter);
    // The CarFeed expiry contract preserves payload/time and clears validity.
    live.steering_deg.valid = false;
    draw(view, live, 870);
    assert(region(0, 138, 430, 260) == idleWheel);
    assert(region(850, 138, 430, 260) != idleMeter);
    live.lateral_g.valid = false;
    draw(view, live, 871);
    assert(region(0, 0, Width, Height) == idle);

    assert(!view.input(Key::Select, 1000) && view.replaying());
    draw(view, live, 1000);
    const uint64_t first = region(0, 0, Width, 415);
    const uint64_t playFooter = region(0, 415, Width, 65);
    assert(region(432, 138, 416, 260) != idleTravel);
    assert(!view.input(Key::Select, 1000)); // Pause.
    draw(view, live, 1000);
    assert(region(0, 0, Width, 415) == first);
    assert(region(0, 415, Width, 65) != playFooter);
    live.steering_deg = {83, 1520, true};
    live.lateral_g = {-.71, 1520, true};
    assert(!view.paint(pixels, live, true, 1520)); // Live changes cannot bleed into replay.
    assert(!view.input(Key::Next, 1520));
    draw(view, live, 1520);
    const uint64_t next = region(0, 0, Width, 415);
    assert(next != first && !view.paint(pixels, live, true, 2800));
    capture(argv[2]);
    assert(!view.input(Key::Previous, 2800));
    draw(view, live, 2800);
    assert(region(0, 0, Width, 415) == first);
    assert(!view.input(Key::Select, 3000));
    draw(view, live, 3000);
    draw(view, live, 4000);
    assert(region(0, 0, Width, 415) == next); // One knob step equals one elapsed second.
    draw(view, live, 25000);
    assert(!view.paint(pixels, live, true, 26000));
    assert(!view.input(Key::Select, 26000)); // Replay starts over from the final frame.
    draw(view, live, 26000);
    assert(region(0, 0, Width, 415) == first);
    assert(!view.input(Key::Back, 26001) && !view.replaying());
    live = {};
    draw(view, live, 26001);
    assert(region(0, 0, Width, Height) == idle);
    assert(view.input(Key::Back, 26002));
    puts("Native screen, live dropout, recorded playback, controller and framebuffer checks passed.");
}
