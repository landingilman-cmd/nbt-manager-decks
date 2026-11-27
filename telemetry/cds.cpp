#include "cds.hpp"
extern "C" {
#include "internal.h"
}

namespace {
const char *const names[]={"engine.RPMSpeed","driving.speedActual","engine.temperature"};
const DeckChannel signals[]={CH_RPM,CH_SPEED,CH_OIL};
bool enabled(DeckProfile profile,int i) {
    return profile==DECK_DRIVE || (profile==DECK_SHIFT && i<2) ||
           (profile==DECK_SPRINT && i==1) || (profile==DECK_WARMUP && i==2);
}
}
DeckCarData::DeckCarData(DeckProfile profile) : profile_(profile), seq_{}, last_poll_ms_(0), seen_{}, active_{}, ready_(car_.init()) {
    /* A cached value that predates launch has no usable monotonic age. Require
     * the next sequence for that topic. Newly created values can be used immediately. */
    if (ready_) {
        char value[201];
        for (int i=0;i<3;++i)
            if (enabled(profile_,i)) seen_[i]=car_.read(names[i],value,sizeof value,&seq_[i]);
    }
}
void DeckCarData::update(DeckCollector *c,uint64_t now) {
    if (!c || !ready_) return;
    for (int i=0;i<3;++i) {
        if (!enabled(profile_,i)) continue;
        char value[201];
        uint64_t seq;
        if (!car_.read(names[i],value,sizeof value,&seq)) {
            if (active_[i]) deck_telemetry_cds(c,signals[i],0,0,now,0);
            active_[i]=false;
            continue;
        }
        if (seen_[i] && seq_[i]==seq) continue;
        /* A restarted sequence or skipped speed events break Sprint interpolation.
         * Signal the discontinuity before accepting the newest observation. */
        const bool gap=seen_[i] && (seq<seq_[i] || seq-seq_[i]>1);
        seen_[i]=true;
        seq_[i]=seq;
        /* The file carries a sequence but no acquisition timestamp. A value
         * first seen after a suspended main loop cannot be certified fresh. */
        if (last_poll_ms_ && (now<last_poll_ms_ || now-last_poll_ms_>=deck_max_age(signals[i]))) {
            deck_telemetry_cds(c,signals[i],0,0,now,1);
            active_[i]=false;
            continue;
        }
        double reading=0;
        const int valid=deck_cds_decode(signals[i],value,&reading);
        deck_telemetry_cds(c,signals[i],reading,valid,now,gap);
        active_[i]=valid!=0;
    }
    last_poll_ms_=now;
}
