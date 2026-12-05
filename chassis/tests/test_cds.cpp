// Link with chassis/cds.cpp and the pinned SDK's car_data.hpp, without the SDK's
// CarData implementation. The stub delivers the same latest-payload/sequence API.
#include "../cds.hpp"

#include <assert.h>
#include <math.h>
#include <string.h>

namespace {
struct Property {
    const char* json;
    uint64_t sequence;
};
Property steering = {}, acceleration = {};
bool granted = true;
const char* const steering_ok = "{\"steeringWheel\":{\"error\":0,\"speed\":12.5,\"angle\":-30.5}}";
const char* const acceleration_ok = "{\"acceleration\":{\"lateral\":-4.903325,\"longitudinal\":0.2}}";
}

namespace nbt { namespace app {
CarData::CarData() {}
bool CarData::init() { return granted; }
bool CarData::read(const char* name, char* value, size_t size, uint64_t* sequence) const {
    const bool wheel = strcmp(name, "driving.steeringWheel") == 0;
    assert(wheel || strcmp(name, "driving.acceleration") == 0);
    const Property& prop = wheel ? steering : acceleration;
    if (!prop.json || strlen(prop.json) >= size) return false;
    strcpy(value, prop.json);
    *sequence = prop.sequence;
    return true;
}
}}

int main() {
    chassis::Signals signals = {};
    signals.front_mm = {7, 12, true};
    steering = {steering_ok, 9}; // Existing before the app opened.
    chassis::CarFeed feed;
    assert(feed.ready());
    feed.poll(100, signals);
    assert(!signals.steering_deg.valid && !signals.lateral_g.valid);
    acceleration = {acceleration_ok, 3};
    feed.poll(160, signals);
    assert(!signals.steering_deg.valid && signals.lateral_g.valid);
    assert(fabs(signals.lateral_g.value + 0.5) < 1e-9 && signals.lateral_g.observed_ms == 160);
    ++steering.sequence;
    feed.poll(180, signals);
    assert(signals.steering_deg.valid && signals.steering_deg.value == -30.5);
    // Repeated observation of a cached value must not renew its timestamp.
    for (uint64_t t = 200; t <= 900; t += 50) feed.poll(t, signals);
    assert(signals.lateral_g.valid && signals.lateral_g.observed_ms == 160);
    feed.poll(910, signals);
    assert(!signals.lateral_g.valid && signals.steering_deg.valid);
    feed.poll(930, signals);
    assert(!signals.steering_deg.valid && signals.steering_deg.observed_ms == 180);

    uint64_t now = 950;
    const char* invalid[] = {
        "{\"steeringWheel\":{\"angle\":0,\"error\":1}}",
        "{\"steeringWheel\":{\"angle\":0}}",
        "{\"angle\":0,\"error\":0}",
        "{\"other\":{\"angle\":0,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":{\"value\":1},\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":\"0\",\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":65535,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":01,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":1.,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":NaN,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":1e-999,\"error\":0}}",
        "{\"steeringWheel\":{\"angle\":1e999,\"error\":0}}",
        "{\"steeringWheel\":{\"error\":0,\"angle\":1,\"angle\":3}}",
        "{\"steeringWheel\":{\"angle\":0,\"error\":0}}x",
        "{\"steeringWheel\":{\"angle\":0,\"error\":0,}}"
    };
    for (const char* json : invalid) {
        steering.json = json;
        ++steering.sequence;
        feed.poll(++now, signals);
        assert(!signals.steering_deg.valid && signals.steering_deg.observed_ms == 180);
    }
    steering.json = " { \"steeringWheel\" : { \"angle\" : -0.0e+1 , \"error\" : 0 } } ";
    ++steering.sequence;
    feed.poll(++now, signals);
    assert(signals.steering_deg.valid && signals.steering_deg.value == 0);
    for (const char* json : {"{\"acceleration\":{\"lateral\":65535}}",
                             "{\"acceleration\":{\"lateral\":1,\"longitudinal\":1e999}}",
                             "{\"acceleration\":{\"longitudinal\":0}}"}) {
        acceleration.json = json;
        ++acceleration.sequence;
        feed.poll(++now, signals);
        assert(!signals.lateral_g.valid && signals.lateral_g.observed_ms == 160);
    }
    // Poll pause, rewind, file loss and producer restart each require a fresh change.
    steering.json = steering_ok;
    steering.sequence += 7;
    feed.poll(now += 1000, signals);
    assert(!signals.steering_deg.valid);
    ++steering.sequence;
    feed.poll(++now, signals);
    assert(signals.steering_deg.valid);
    steering.json = 0;
    feed.poll(++now, signals);
    assert(!signals.steering_deg.valid);
    steering.json = steering_ok;
    ++steering.sequence;
    feed.poll(++now, signals);
    assert(!signals.steering_deg.valid);
    steering.sequence += 3; // Latest sample is useful even if changes were skipped.
    feed.poll(++now, signals);
    assert(signals.steering_deg.valid);
    steering.sequence = 1;
    feed.poll(++now, signals);
    assert(!signals.steering_deg.valid);
    ++steering.sequence;
    feed.poll(3, signals);
    assert(!signals.steering_deg.valid);
    ++steering.sequence;
    feed.poll(4, signals);
    assert(signals.steering_deg.valid && signals.steering_deg.observed_ms == 4);
    assert(signals.front_mm.valid && signals.front_mm.value == 7 && !signals.rear_mm.valid);
    granted = false;
    chassis::CarFeed absent;
    assert(!absent.ready());
    absent.poll(5, signals);
    assert(!signals.steering_deg.valid && !signals.lateral_g.valid);
    return 0;
}
