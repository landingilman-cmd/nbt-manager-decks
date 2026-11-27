#ifndef ORIGINAL_DECK_TELEMETRY_H
#define ORIGINAL_DECK_TELEMETRY_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum DeckProfile { DECK_DRIVE, DECK_SPRINT, DECK_WARMUP, DECK_SHIFT } DeckProfile;
enum DeckTransport { DECK_LINK_UNKNOWN, DECK_LINK_SEARCHING, DECK_LINK_HSFZ, DECK_LINK_CDS, DECK_LINK_MOST, DECK_LINK_MIXED };
typedef struct DeckReading {
    double value;
    uint64_t sampled_ms;
    int valid;
    int source;
} DeckReading;
typedef struct DeckTelemetry {
    DeckReading rpm, speed_kph, boost_psi, ethanol_pct, oil_c, coolant_c, trans_c;
    uint64_t updated_ms;
    int connected, transport;
    /* Reset interpolation/arming before consuming this sample. */
    int discontinuity;
} DeckTelemetry;
typedef struct DeckCollector DeckCollector;
int deck_reading_fresh(const DeckReading *r, uint64_t now_ms, unsigned max_age_ms);
DeckCollector *deck_telemetry_start(DeckProfile profile, const char *files_dir);
void deck_telemetry_snapshot(DeckCollector *collector, DeckTelemetry *out);
size_t deck_telemetry_drain(DeckCollector *collector, DeckTelemetry *out, size_t capacity);
void deck_telemetry_stop(DeckCollector *collector);
#ifdef __cplusplus
}
#endif
#endif
