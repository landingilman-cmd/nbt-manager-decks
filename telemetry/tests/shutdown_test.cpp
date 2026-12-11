// Exercise collector policy using the SDK completion implementation.
#include <cassert>
#include <cstdio>
#include <pthread.h>
#include <time.h>
#include "../collector.cpp"

static bool cancelled;
namespace nbt { namespace app {
Diag::Diag() {}
Diag::~Diag() {}
bool Diag::init() { return false; }
void Diag::cancel() { cancelled = true; }
Diag::Status Diag::request(uint8_t, const uint8_t*, size_t, uint8_t*, size_t, size_t*, unsigned) { return kNoChannel; }
void log_info(const char*, ...) {}
} }

static void *finish_worker(void *arg) {
    DeckCollector *c = static_cast<DeckCollector *>(arg);
    while (!stopping(c)) poll(NULL, 0, 1);
    c->finished.complete();
    return NULL;
}
int main() {
    assert(deck_telemetry_stop(NULL) == 1);
    DeckCollector *c = deck_telemetry_start(DECK_DRIVE);
    assert(c && deck_telemetry_stop(c) == 1 && cancelled);

    c = deck_telemetry_start(DECK_SHIFT);
    assert(c);
    const uint64_t now = monotonic_ms();
    deck_store_set(&c->store, DECK_LINK_DIAG, CH_RPM, 3500, 1, now - 800, 0);
    deck_store_set(&c->store, DECK_LINK_CDS, CH_RPM, 3200, 1, now - 150, 0);
    DeckTelemetry read[3];
    assert(deck_telemetry_read(c, read, 2) == 2);
    assert(read[0].rpm.source == DECK_LINK_DIAG && read[1].rpm.source == DECK_LINK_DIAG);
    assert(deck_telemetry_read(c, read, 3) == 1);
    assert(read[0].rpm.source == DECK_LINK_CDS && read[0].rpm.sampled_ms == now - 150);
    deck_store_set(&c->store, DECK_LINK_DIAG, CH_SPEED, 30, 1, now - 800, 0);
    deck_store_set(&c->store, DECK_LINK_CDS, CH_SPEED, 0, 1, now - 150, 0);
    assert(deck_telemetry_read(c, read, 3) == 3 && read[2].speed_kph.source == DECK_LINK_CDS);
    deck_store_set(&c->store, DECK_LINK_CDS, CH_SPEED, 7, 1, now, 0);
    assert(deck_telemetry_read(c, read, 3) == 2 && !read[0].discontinuity);
    deck_store_set(&c->store, DECK_LINK_CDS, CH_SPEED, 10, 1, now + 1, 1);
    assert(deck_telemetry_read(c, read, 1) == 1 && read[0].discontinuity);
    assert(deck_telemetry_stop(c) == 1);

    c = deck_telemetry_start(DECK_DRIVE);
    assert(c && pthread_create(&c->worker, NULL, finish_worker, c) == 0);
    c->has_worker = 1;
    cancelled = false;
    assert(deck_telemetry_stop(c) == 1 && cancelled);

    c = deck_telemetry_start(DECK_DRIVE);
    assert(c);
    c->has_worker = 1; // No worker: simulate failure to acknowledge shutdown.
    timespec before, after;
    clock_gettime(CLOCK_MONOTONIC, &before);
    cancelled = false;
    assert(deck_telemetry_stop(c) == 0 && cancelled);
    clock_gettime(CLOCK_MONOTONIC, &after);
    double elapsed = after.tv_sec - before.tv_sec + (after.tv_nsec - before.tv_nsec) / 1e9;
    assert(elapsed >= 1.0 && elapsed < 2.8);
    DeckTelemetry snapshot;
    deck_telemetry_snapshot(c, &snapshot); // Timeout must retain shared state.
    c->has_worker = 0;
    assert(deck_telemetry_stop(c) == 1);
    std::puts("collector shutdown: cancellation, join and retained timeout state passed");
}
