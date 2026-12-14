#ifndef ORIGINAL_DECK_CDS_HPP
#define ORIGINAL_DECK_CDS_HPP
#include "telemetry.h"
#include <nbt/app/car_data.hpp>
class DeckCarData {
public:
    explicit DeckCarData(DeckProfile profile);
    void update(DeckCollector *collector, uint64_t now_ms);
private:
    DeckProfile profile_;
    nbt::app::CarData car_;
    struct Topic {
        uint64_t seq;
        enum State { Unseen, Waiting, Active, Missing } state;
    } topics_[3];
    uint64_t last_poll_ms_;
    bool ready_;
};
#endif
