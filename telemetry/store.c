#include "internal.h"
#include <string.h>

static DeckReading choose(const DeckStore *s, DeckChannel ch,uint64_t now) {
    const DeckReading *primary=&s->hsfz[ch], *cds=&s->cds[ch];
    if (deck_reading_fresh(primary,now,deck_max_age(ch))) return *primary;
    if (deck_reading_fresh(cds,now,deck_max_age(ch))) return *cds;
    return primary->sampled_ms >= cds->sampled_ms ? *primary : *cds;
}
void deck_store_snapshot(const DeckStore *s,uint64_t now,DeckTelemetry *out) {
    const DeckReading *chosen[CH_COUNT];
    int cds=0, hsfz=0, i;
    memset(out,0,sizeof *out);
    out->rpm=choose(s,CH_RPM,now);
    out->speed_kph=choose(s,CH_SPEED,now);
    out->boost_psi=choose(s,CH_BOOST,now);
    out->ethanol_pct=choose(s,CH_ETHANOL,now);
    out->oil_c=choose(s,CH_OIL,now);
    out->coolant_c=choose(s,CH_COOLANT,now);
    out->trans_c=choose(s,CH_TRANS,now);
    out->updated_ms=s->updated;
    chosen[CH_RPM]=&out->rpm; chosen[CH_SPEED]=&out->speed_kph;
    chosen[CH_BOOST]=&out->boost_psi; chosen[CH_ETHANOL]=&out->ethanol_pct;
    chosen[CH_OIL]=&out->oil_c; chosen[CH_COOLANT]=&out->coolant_c; chosen[CH_TRANS]=&out->trans_c;
    for (i=0;i<CH_COUNT;++i) if (deck_reading_fresh(chosen[i],now,deck_max_age((DeckChannel)i))) {
        if (chosen[i]->source==DECK_LINK_CDS) cds=1;
        if (chosen[i]->source==DECK_LINK_DIAG) hsfz=1;
    }
    if (cds && hsfz) out->transport=DECK_LINK_MIXED;
    else if (cds) out->transport=DECK_LINK_CDS;
    else out->transport=s->online ? DECK_LINK_DIAG : DECK_LINK_SEARCHING;
    out->connected=out->transport!=DECK_LINK_SEARCHING;
}
static void enqueue(DeckStore *s,uint64_t now,int gap_source) {
    DeckTelemetry *frame;
    if (s->count==DECK_RING) {
        s->head=(s->head+1)%DECK_RING;
        --s->count;
        s->overflow=1;
    }
    frame=&s->ring[(s->head+s->count)%DECK_RING];
    ++s->count;
    deck_store_snapshot(s,now,frame);
    /* The view also sees time-based source fallbacks between queued events.
     * Only that consumer can identify the actual handoff exactly once. */
    frame->discontinuity = gap_source && frame->speed_kph.source == gap_source;
}
void deck_store_set(DeckStore *s,int source,DeckChannel ch,double value,int valid,uint64_t now,int gap) {
    DeckReading *r;
    if ((unsigned)ch>=CH_COUNT || (source!=DECK_LINK_DIAG && source!=DECK_LINK_CDS)) return;
    r=source==DECK_LINK_DIAG ? &s->hsfz[ch] : &s->cds[ch];
    if (now<r->sampled_ms) return;
    r->valid=valid;
    r->value=valid ? value : 0;
    r->source=source;
    r->sampled_ms=now;
    if (now > s->updated) s->updated=now;
    enqueue(s,s->updated,gap && ch==CH_SPEED ? source : 0);
}
void deck_store_link(DeckStore *s,int online,uint64_t now) {
    if (s->online==online) return;
    s->online=online;
    if (!online) {
        unsigned i;
        for (i=0;i<CH_COUNT;i++) {
            /* Preserve channels that were never actually sampled. */
            if (s->hsfz[i].source) {
                s->hsfz[i].valid=0;
                s->hsfz[i].sampled_ms=now;
            }
        }
    }
    if (now>s->updated) s->updated=now;
    enqueue(s,s->updated,0);
}
size_t deck_store_drain(DeckStore *s,DeckTelemetry *out,size_t cap) {
    size_t n=0;
    while (n<cap && s->count) {
        out[n]=s->ring[s->head];
        if (s->overflow) {
            out[n].discontinuity=1;
            s->overflow=0;
        }
        s->head=(s->head+1)%DECK_RING;
        --s->count;
        ++n;
    }
    return n;
}
