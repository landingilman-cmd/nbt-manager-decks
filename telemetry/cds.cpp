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
DeckCarData::DeckCarData(DeckProfile profile) : profile_(profile), topics_{}, last_poll_ms_(0), ready_(car_.init()) {
    /* A cached value that predates launch has no usable monotonic age. Require
     * the next sequence for that topic. Newly created values can be used immediately. */
    if (ready_) {
        char value[201];
        for (int i=0;i<3;++i)
            if (enabled(profile_,i) && car_.read(names[i],value,sizeof value,&topics_[i].seq))
                topics_[i].state=Topic::Waiting;
    }
}
void DeckCarData::update(DeckCollector *c,uint64_t now) {
    if (!c || !ready_) return;
    for (int i=0;i<3;++i) {
        if (!enabled(profile_,i)) continue;
        Topic& topic=topics_[i];
        char value[201];
        uint64_t seq;
        if (!car_.read(names[i],value,sizeof value,&seq)) {
            if (topic.state==Topic::Active) deck_telemetry_cds(c,signals[i],0,0,now,0);
            if (topic.state!=Topic::Unseen) topic.state=Topic::Missing;
            continue;
        }
        /* A restored file can contain a cached standstill. It was invalidated
         * on disappearance. Use this sequence only as the new baseline. */
        if (topic.state==Topic::Missing) {
            topic.seq=seq;
            topic.state=Topic::Waiting;
            continue;
        }
        const bool seen=topic.state!=Topic::Unseen;
        if (seen && topic.seq==seq) continue;
        const bool restarted=seen && seq<topic.seq;
        const bool gap=seen && seq>topic.seq && seq-topic.seq>1;
        topic.seq=seq;
        /* A rollback or polling pause also leaves the sample age unknown.
         * Invalidate any previous reading and require a subsequent change. */
        if (restarted || (last_poll_ms_ && (now<last_poll_ms_ || now-last_poll_ms_>=deck_max_age(signals[i])))) {
            deck_telemetry_cds(c,signals[i],0,0,now,1);
            topic.state=Topic::Waiting;
            continue;
        }
        double reading=0;
        const int valid=deck_cds_decode(signals[i],value,&reading);
        deck_telemetry_cds(c,signals[i],reading,valid,now,gap);
        topic.state=valid ? Topic::Active : Topic::Waiting;
    }
    last_poll_ms_=now;
}
