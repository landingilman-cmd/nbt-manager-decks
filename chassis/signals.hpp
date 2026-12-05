#pragma once
#include <stdint.h>

namespace chassis {
// Values keep the producer's sign. Zero is a measurement only when valid is true.
struct Reading {
    double value;
    uint64_t observed_ms;
    bool valid;
};

struct Signals {
    Reading steering_deg, lateral_g;
    Reading front_mm, rear_mm;
};
}
