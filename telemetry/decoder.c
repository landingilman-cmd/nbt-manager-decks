/* Fixed subset of ID6Apps v0.7.6 gauge_core and BoostDeck/ShiftDeck workers.
 * Exact source revision and license are recorded alongside this file. */
#include "internal.h"
#include <string.h>

const DeckQuery deck_queries[Q_COUNT] = {
    /* Target, query length, exact positive response length, prefix length, query, prefix. */
    {0x12,2,3,2,{0x01,0x0d},{0x41,0x0d}},
    {0x12,2,4,2,{0x01,0x0c},{0x41,0x0c}},
    {0x12,3,5,3,{0x22,0x42,0x01},{0x62,0x42,0x01}},
    {0x12,3,5,3,{0x22,0x42,0x05},{0x62,0x42,0x05}},
    {0x12,2,3,2,{0x01,0x5c},{0x41,0x5c}},
    {0x12,3,5,3,{0x22,0x43,0x00},{0x62,0x43,0x00}},
    {0x12,2,3,2,{0x01,0x05},{0x41,0x05}},
    {0x18,3,5,3,{0x22,0xda,0x12},{0x62,0xda,0x12}}
};
unsigned deck_interval(DeckProfile profile, DeckQueryId q) {
    static const unsigned periods[4][Q_COUNT] = {
        {125,125,1000,125,2000,0,0,0},
        {20,0,0,0,0,0,0,0},
        {0,0,0,0,2000,2000,2000,2000},
        {65,20,0,0,0,0,0,0}
    };
    return (unsigned)profile < 4 && (unsigned)q < Q_COUNT ? periods[profile][q] : 0;
}
unsigned deck_max_age(DeckChannel ch) {
    static const unsigned ages[CH_COUNT] = {750,750,2500,6500,3500,3500,3500};
    return (unsigned)ch < CH_COUNT ? ages[ch] : 0;
}
int deck_reading_fresh(const DeckReading *r, uint64_t now, unsigned age) {
    return r && r->valid && now >= r->sampled_ms && now - r->sampled_ms < age;
}
int deck_decode(DeckQueryId id, const unsigned char *reply, size_t size, double *value) {
    const DeckQuery *q;
    const unsigned char *p;
    unsigned word;
    double x, lo, hi;
    if ((unsigned)id >= Q_COUNT || !reply || !value) return 0;
    q = &deck_queries[id];
    if (size != q->response_size || memcmp(reply,q->prefix,q->prefix_size)) return 0;
    p = reply + q->prefix_size;
    word = size - q->prefix_size >= 2 ? ((unsigned)p[0] << 8) | p[1] : 0;
    switch (id) {
    case Q_SPEED:
        /* Target DME reports PID 0D as FF when speed is unavailable with the engine off. */
        x=p[0]; lo=0; hi=254; break;
    case Q_RPM: x=word * .25; lo=0; hi=16383.75; break;
    case Q_AMBIENT: x=word / 256.; lo=40; hi=115; break;
    case Q_CHARGE: x=word / 128.; lo=20; hi=450; break;
    case Q_OIL: x=(int)p[0]-40; lo=-40; hi=170; break;
    case Q_COOLANT: x=word / 10. - 273.15; lo=-48; hi=150; break;
    case Q_OBD_COOLANT: x=(int)p[0]-40; lo=-40; hi=215; break;
    case Q_TRANS: x=(double)word - 48; lo=-48; hi=180; break;
    default: return 0;
    }
    if (x < lo || x > hi) return 0;
    *value=x;
    return 1;
}
int deck_boost(const DeckReading *ambient, const DeckReading *charge, uint64_t now, double *psi) {
    if (!psi || !deck_reading_fresh(ambient,now,1801) || !deck_reading_fresh(charge,now,1801)) return 0;
    *psi=(charge->value - ambient->value) * .145037738;
    return 1;
}

/* Typed subset of the canonical NBTFoundry nf-gauges CDS shapes. Reject unknown
 * shapes instead of guessing the meaning of arbitrary nested fields. */
typedef struct Cursor { const char *p; } Cursor;
static void whitespace(Cursor *c) {
    while (*c->p==' ' || *c->p=='\t' || *c->p=='\n' || *c->p=='\r') ++c->p;
}
static int token(Cursor *c,const char *lit) {
    size_t n=strlen(lit);
    whitespace(c);
    if (strncmp(c->p,lit,n)) return 0;
    c->p+=n;
    return 1;
}
static int integer(Cursor *c,int *out) {
    int n=0, sign=1, count=0;
    whitespace(c);
    if (*c->p=='-') { sign=-1; ++c->p; }
    if (*c->p=='0' && c->p[1]>='0' && c->p[1]<='9') return 0;
    while (*c->p>='0' && *c->p<='9') {
        if (++count>6) return 0;
        n=10*n+(*c->p++ - '0');
    }
    *out=n*sign;
    return count>0;
}
int deck_cds_decode(DeckChannel ch,const char *json,double *value) {
    Cursor c;
    int n, engine, oil_seen=0, engine_seen=0;
    if (!json || !value) return 0;
    c.p=json;
    if (!token(&c,"{")) return 0;
    if (ch==CH_RPM || ch==CH_SPEED) {
        if (!token(&c,ch==CH_RPM ? "\"RPMSpeed\"" : "\"speedActual\"") ||
            !token(&c,":") || !integer(&c,&n) || n<0 || n>(ch==CH_RPM ? 16383 : 255)) return 0;
    } else if (ch==CH_OIL) {
        if (!token(&c,"\"temperature\"") || !token(&c,":") || !token(&c,"{")) return 0;
        do {
            if (!oil_seen && token(&c,"\"oil\"")) {
                oil_seen=1;
                if (!token(&c,":") || !integer(&c,&n) || n < -40 || n>170) return 0;
            } else if (!engine_seen && token(&c,"\"engine\"")) {
                engine_seen=1;
                if (!token(&c,":") || !integer(&c,&engine)) return 0;
            } else return 0;
        } while (token(&c,","));
        if (!oil_seen || !token(&c,"}")) return 0;
    } else return 0;
    if (!token(&c,"}")) return 0;
    whitespace(&c);
    if (*c.p) return 0;
    *value=n;
    return 1;
}
