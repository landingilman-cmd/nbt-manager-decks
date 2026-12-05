#pragma once
#include "signals.hpp"

namespace chassis {
constexpr int Width = 1280, Height = 480;
enum class Key { Back, Select, Options, Previous, Next };

class Screen {
public:
    Screen();
    bool input(Key key, uint64_t now);
    bool paint(uint32_t* pixels, const Signals& live, bool carData, uint64_t now);
    bool replaying() const { return replay_; }
private:
    bool replay_, playing_, dirty_, prevGrant_;
    int index_, startIndex_, paintedIndex_;
    uint64_t started_;
    Signals previous_;
    void seek(int index, uint64_t now);
};
}
