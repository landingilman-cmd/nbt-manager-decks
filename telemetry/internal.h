#ifndef DECK_TELEMETRY_INTERNAL_H
#define DECK_TELEMETRY_INTERNAL_H
#include "telemetry.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum DeckChannel { CH_RPM, CH_SPEED, CH_BOOST, CH_ETHANOL, CH_OIL, CH_COOLANT, CH_TRANS, CH_COUNT } DeckChannel;
typedef enum DeckQueryId { Q_SPEED, Q_RPM, Q_AMBIENT, Q_CHARGE, Q_OIL, Q_COOLANT, Q_OBD_COOLANT, Q_TRANS, Q_COUNT } DeckQueryId;
typedef struct DeckQuery {
    unsigned char ecu, request_size, response_size, prefix_size;
    unsigned char request[3], prefix[3];
} DeckQuery;
extern const DeckQuery deck_queries[Q_COUNT];
int deck_decode(DeckQueryId query, const unsigned char *reply, size_t size, double *value);
int deck_cds_decode(DeckChannel signal, const char *json, double *value);
int deck_boost(const DeckReading *ambient, const DeckReading *charge, uint64_t now, double *psi);
unsigned deck_interval(DeckProfile profile, DeckQueryId query);
unsigned deck_max_age(DeckChannel ch);

/* Access with the collector lock held; pure state is also used in the host tests. */
enum { DECK_RING = 64 };
typedef struct DeckStore {
    DeckReading hsfz[CH_COUNT], cds[CH_COUNT];
    DeckTelemetry ring[DECK_RING];
    unsigned head, count;
    int online, last_speed_source, overflow;
    uint64_t updated;
} DeckStore;
void deck_store_set(DeckStore *s, int source, DeckChannel ch, double value, int valid, uint64_t now, int gap);
void deck_store_link(DeckStore *s, int online, uint64_t now);
void deck_store_snapshot(const DeckStore *s, uint64_t now, DeckTelemetry *out);
size_t deck_store_drain(DeckStore *s, DeckTelemetry *out, size_t capacity);
/* main-thread SDK feed; fields originate in the Manager capability. */
void deck_telemetry_cds(DeckCollector *c, DeckChannel ch, double value, int valid, uint64_t now, int gap);
#ifdef __cplusplus
}
#endif
#endif
