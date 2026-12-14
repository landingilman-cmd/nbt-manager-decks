// Use the SDK's CarData declaration with a simulated latest-value feed. The
// reader, decoder, source selection and event queue are the shipping code.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../cds.hpp"
#include "../internal.h"
#include <assert.h>
#include <string.h>

namespace {
struct Topic { const char* json; uint64_t seq; };
Topic speed = {}, rpm = {}, oil = {};
const char* const stopped = "{\"speedActual\":0}";
const char* const moving = "{\"speedActual\":36}";
}

namespace nbt { namespace app {
CarData::CarData() {}
bool CarData::init() { return true; }
bool CarData::read(const char* name, char* value, size_t size, uint64_t* seq) const {
    const Topic* topic = nullptr;
    if (!strcmp(name, "driving.speedActual")) topic = &speed;
    if (!strcmp(name, "engine.RPMSpeed")) topic = &rpm;
    if (!strcmp(name, "engine.temperature")) topic = &oil;
    assert(topic && seq);
    if (!topic->json || strlen(topic->json) >= size) return false;
    strcpy(value, topic->json);
    *seq = topic->seq;
    return true;
}
}}

struct DeckCollector { DeckStore store; };
void deck_telemetry_cds(DeckCollector* c, DeckChannel ch, double value, int valid, uint64_t now, int gap) {
    deck_store_set(&c->store, DECK_LINK_CDS, ch, value, valid, now, gap);
}

static DeckTelemetry next(DeckCollector& c) {
    DeckTelemetry event = {};
    assert(deck_store_drain(&c.store, &event, 1) == 1);
    return event;
}

int main() {
    DeckCollector c = {};
    speed = {stopped, 7}; // Cached before launch.
    DeckCarData feed(DECK_SPRINT);
    feed.update(&c, 100);
    assert(!c.store.count);
    speed = {moving, 8};
    feed.update(&c, 140);
    assert(next(c).speed_kph.value == 36);

    // A restored file may contain a cached zero, even at a higher sequence.
    speed = {};
    feed.update(&c, 180);
    assert(!next(c).speed_kph.valid);
    feed.update(&c, 220);
    speed = {stopped, 9};
    feed.update(&c, 260);
    feed.update(&c, 300);
    assert(!c.store.count && !c.store.cds[CH_SPEED].valid);
    speed = {moving, 10};
    feed.update(&c, 340);
    DeckTelemetry frame = next(c);
    assert(frame.speed_kph.valid && frame.speed_kph.sampled_ms == 340 && !frame.discontinuity);

    // Producer restart without a missing poll must also disarm Sprint.
    speed = {stopped, 1};
    feed.update(&c, 380);
    frame = next(c);
    assert(!frame.speed_kph.valid && frame.discontinuity);
    feed.update(&c, 420);
    assert(!c.store.count);
    speed = {stopped, 2};
    feed.update(&c, 460);
    frame = next(c);
    assert(frame.speed_kph.valid && frame.speed_kph.value == 0 && !frame.discontinuity);

    // Reappearing at exactly the old sequence must not eat the next change.
    speed = {};
    feed.update(&c, 500);
    assert(!next(c).speed_kph.valid);
    speed = {stopped, 2};
    feed.update(&c, 540);
    assert(!c.store.count);
    speed = {moving, 3};
    feed.update(&c, 580);
    assert(next(c).speed_kph.valid);
    speed = {moving, 6}; // Skipped events still break interpolation.
    feed.update(&c, 620);
    frame = next(c);
    assert(frame.speed_kph.valid && frame.discontinuity);
    speed = {stopped, 7};
    feed.update(&c, 620 + deck_max_age(CH_SPEED));
    assert(!next(c).speed_kph.valid);

    // A never-seen topic remains usable on first creation. An outage of one
    // property must not delay other topics or re-date their samples.
    DeckCollector drive = {};
    speed = {};
    DeckCarData all(DECK_DRIVE);
    all.update(&drive, 100);
    assert(!drive.store.count);
    speed = {moving, 1};
    rpm = {"{\"RPMSpeed\":1250}", 1};
    oil = {"{\"temperature\":{\"oil\":93}}", 1};
    all.update(&drive, 140);
    deck_store_snapshot(&drive.store, 140, &frame);
    assert(frame.speed_kph.valid && frame.rpm.valid && frame.oil_c.valid);
    rpm = {};
    all.update(&drive, 180);
    rpm = {"{\"RPMSpeed\":850}", 2};
    ++speed.seq;
    all.update(&drive, 220);
    deck_store_snapshot(&drive.store, 220, &frame);
    assert(!frame.rpm.valid && frame.speed_kph.sampled_ms == 220 && frame.oil_c.sampled_ms == 140);
    ++rpm.seq;
    all.update(&drive, 260);
    deck_store_snapshot(&drive.store, 260, &frame);
    assert(frame.rpm.valid && frame.rpm.value == 850);
    return 0;
}
