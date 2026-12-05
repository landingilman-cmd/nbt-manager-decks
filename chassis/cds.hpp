#pragma once

#include "signals.hpp"
#include <nbt/app/car_data.hpp>

namespace chassis {

class CarFeed {
public:
    CarFeed();
    // The capability can be granted before either property is supplied.
    bool ready() const { return ready_; }
    void poll(uint64_t now_ms, Signals& signals);

private:
    struct Topic {
        uint64_t sequence;
        bool seen;
        bool reappearing;
    };
    nbt::app::CarData car_;
    Topic topics_[2];
    uint64_t last_poll_ms_;
    bool polled_;
    bool ready_;
};

} // namespace chassis
