/* Fixed diagnostic reads run on a worker through NBT Manager's optional channel. */
#include "internal.h"
#include "nbt/app/diag.hpp"
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct DeckCollector {
    DeckProfile profile;
    pthread_t worker;
    pthread_mutex_t mutex;
    DeckStore store;
    int stopping, has_worker;
};
static uint64_t monotonic_ms(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000 + t.tv_nsec/1000000;
}
static int stopping(DeckCollector *c) {
    int stop;
    pthread_mutex_lock(&c->mutex);
    stop=c->stopping;
    pthread_mutex_unlock(&c->mutex);
    return stop;
}
static void pause_ms(DeckCollector *c,unsigned ms) {
    uint64_t end=monotonic_ms()+ms, now;
    while (!stopping(c) && (now=monotonic_ms())<end) {
        poll(NULL,0,end-now>30 ? 30 : (int)(end-now));
    }
}
static void link_state(DeckCollector *c,int up,uint64_t now) {
    pthread_mutex_lock(&c->mutex);
    deck_store_link(&c->store,up,now);
    pthread_mutex_unlock(&c->mutex);
}
static void publish(DeckCollector *c,int source,DeckChannel ch,double value,int valid,uint64_t now,int gap) {
    pthread_mutex_lock(&c->mutex);
    deck_store_set(&c->store,source,ch,value,valid,now,gap);
    pthread_mutex_unlock(&c->mutex);
}
void deck_telemetry_cds(DeckCollector *c,DeckChannel ch,double value,int valid,uint64_t now,int gap) {
    if (c && (ch==CH_SPEED || ch==CH_RPM || ch==CH_OIL)) publish(c,DECK_LINK_CDS,ch,value,valid,now,gap);
}

typedef struct PollState {
    uint64_t next[Q_COUNT];
    DeckReading ambient,charge,coolant;
} PollState;
static DeckQueryId due(DeckProfile profile,const PollState *s,uint64_t now) {
    uint64_t earliest=UINT64_MAX;
    DeckQueryId best=Q_COUNT;
    unsigned i;
    for (i=0;i<Q_COUNT;++i) {
        if (!deck_interval(profile,(DeckQueryId)i) || s->next[i]>now || s->next[i]>=earliest) continue;
        best=(DeckQueryId)i;
        earliest=s->next[i];
    }
    return best;
}
static void observation(DeckCollector *c,PollState *s,DeckQueryId id,double value,int valid,uint64_t now) {
    static const DeckChannel channels[Q_COUNT]={CH_SPEED,CH_RPM,CH_BOOST,CH_BOOST,CH_OIL,CH_COOLANT,CH_COOLANT,CH_TRANS};
    DeckReading reading={value,now,valid,DECK_LINK_DIAG};
    if (id==Q_AMBIENT || id==Q_CHARGE) {
        if (id==Q_AMBIENT) {
            s->ambient=reading;
            /* A new barometric value alone cannot advance the age of boost. */
            if (valid) return;
        } else s->charge=reading;
        valid=deck_boost(&s->ambient,&s->charge,now,&value);
    } else if (id==Q_COOLANT) {
        s->coolant=reading;
        if (!valid) {
            /* Let the standard PID replace a refused manufacturer DID immediately. */
            s->next[Q_OBD_COOLANT]=0;
            return;
        }
    }
    publish(c,DECK_LINK_DIAG,channels[id],value,valid,now,0);
}
static unsigned delay_for(DeckProfile profile,DeckQueryId q,int valid) {
    unsigned normal=deck_interval(profile,q);
    if (valid) return normal;
    if (q==Q_SPEED || q==Q_RPM) return 250;
    return normal<1000 ? 1000 : normal;
}
static void *collect(void *arg) {
    DeckCollector *c=(DeckCollector *)arg;
    nbt::app::Diag diag;
    if (!diag.init()) return NULL;
    PollState state = {};
    while (!stopping(c)) {
        uint64_t now = monotonic_ms();
        DeckQueryId id = due(c->profile, &state, now);
        if (id == Q_COUNT) {
            pause_ms(c, 10);
            continue;
        }
        if (id == Q_OBD_COOLANT && deck_reading_fresh(&state.coolant, now, 3500)) {
            state.next[id] = now + deck_interval(c->profile, id);
            continue;
        }
        const DeckQuery& query = deck_queries[id];
        unsigned char answer[64];
        size_t size = 0;
        double value = 0;
        auto status = diag.request(query.ecu, query.request, query.request_size,
                                   answer, sizeof answer, &size, 250);
        now = monotonic_ms();
        if (stopping(c)) break;
        if (status == nbt::app::Diag::kNoChannel || status == nbt::app::Diag::kNoRoute) {
            link_state(c, 0, now);
            state.ambient.valid = state.charge.valid = state.coolant.valid = 0;
            if (status == nbt::app::Diag::kNoChannel) break;
            pause_ms(c, 1250);
            continue;
        }
        bool valid = status == nbt::app::Diag::kOk && deck_decode(id, answer, size, &value);
        if (valid) link_state(c, 1, now);
        observation(c, &state, id, value, valid, now);
        state.next[id] = now + delay_for(c->profile, id, valid);
    }
    return NULL;
}
DeckCollector *deck_telemetry_start(DeckProfile profile) {
    DeckCollector *c;
    if ((unsigned)profile>DECK_SHIFT) return NULL;
    c=(DeckCollector *)calloc(1,sizeof *c);
    if (!c) return NULL;
    c->profile=profile;
    if (pthread_mutex_init(&c->mutex,NULL)!=0) { free(c); return NULL; }
    c->has_worker=pthread_create(&c->worker,NULL,collect,c)==0;
    return c;
}
void deck_telemetry_snapshot(DeckCollector *c,DeckTelemetry *out) {
    if (!out) return;
    if (!c) { memset(out,0,sizeof *out); return; }
    pthread_mutex_lock(&c->mutex);
    deck_store_snapshot(&c->store,monotonic_ms(),out);
    pthread_mutex_unlock(&c->mutex);
}
size_t deck_telemetry_drain(DeckCollector *c,DeckTelemetry *out,size_t capacity) {
    size_t n;
    if (!c || !out) return 0;
    pthread_mutex_lock(&c->mutex);
    n=deck_store_drain(&c->store,out,capacity);
    pthread_mutex_unlock(&c->mutex);
    return n;
}
void deck_telemetry_stop(DeckCollector *c) {
    if (!c) return;
    pthread_mutex_lock(&c->mutex);
    c->stopping=1;
    pthread_mutex_unlock(&c->mutex);
    if (c->has_worker) pthread_join(c->worker,NULL);
    pthread_mutex_destroy(&c->mutex);
    free(c);
}
