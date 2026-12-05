#include "cds.hpp"

#include <errno.h>
#include <float.h>
#include <stdlib.h>
#include <string.h>

namespace chassis {
namespace {

// NBTFoundry/manager docs/car-data-properties.tsv and nf-gauges src/sources.cpp.
// Manager publishes the latest value and a sequence, without a sensor timestamp.
const char* const names[] = {"driving.steeringWheel", "driving.acceleration"};
const uint64_t freshness_ms = 750;
const double gravity_mps2 = 9.80665;

class JsonCursor {
public:
    explicit JsonCursor(const char* text) : p_(text) {}

    bool take(const char* token) {
        space();
        const size_t n = strlen(token);
        if (strncmp(p_, token, n) != 0) return false;
        p_ += n;
        return true;
    }

    bool number(double& value) {
        space();
        const char* start = p_;
        if (*p_ == '-') ++p_;
        if (*p_ == '0') {
            ++p_;
        } else {
            if (!digit(*p_)) return false;
            while (digit(*p_)) ++p_;
        }
        if (*p_ == '.') {
            ++p_;
            if (!digit(*p_)) return false;
            while (digit(*p_)) ++p_;
        }
        if (*p_ == 'e' || *p_ == 'E') {
            ++p_;
            if (*p_ == '+' || *p_ == '-') ++p_;
            if (!digit(*p_)) return false;
            while (digit(*p_)) ++p_;
        }
        char* end = 0;
        errno = 0;
        value = strtod(start, &end);
        return end == p_ && errno != ERANGE && value >= -DBL_MAX && value <= DBL_MAX;
    }

    bool done() { space(); return *p_ == '\0'; }

private:
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    void space() { while (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n') ++p_; }
    const char* p_;
};

// Decode only the documented numeric members of this topic's inner object.
// Retain the signs supplied by iDrive. Left/right polarity and sample cadence
// have not been established on the owner's F36.
bool decode(bool steering, const char* json, double& result) {
    JsonCursor input(json);
    if (!input.take("{") || !input.take(steering ? "\"steeringWheel\"" : "\"acceleration\"") ||
        !input.take(":") || !input.take("{")) return false;
    const char* keys[] = {steering ? "\"angle\"" : "\"lateral\"",
                          steering ? "\"speed\"" : "\"longitudinal\"", "\"error\""};
    unsigned seen = 0;
    double values[3] = {};
    do {
        unsigned k = 0;
        const unsigned count = steering ? 3 : 2;
        while (k < count && !input.take(keys[k])) ++k;
        if (k == count || (seen & (1u << k)) || !input.take(":") || !input.number(values[k]))
            return false;
        seen |= 1u << k;
    } while (input.take(","));
    if (!input.take("}") || !input.take("}") || !input.done() || !(seen & 1u)) return false;
    if (steering) {
        // The documented steering record has an error field. Do not publish a
        // partial record without its validity indication or a bus placeholder.
        if (!(seen & 4u) || values[2] != 0.0 || values[0] < -1000.0 || values[0] > 1000.0)
            return false;
        result = values[0];
    } else {
        // Gauges interprets this field as m/s². Reject implausible body
        // acceleration and unavailable sentinels instead of clipping a display.
        if (values[0] < -5.0 * gravity_mps2 || values[0] > 5.0 * gravity_mps2) return false;
        result = values[0] / gravity_mps2;
    }
    return true;
}

} // namespace

CarFeed::CarFeed() : topics_{}, last_poll_ms_(0), polled_(false), ready_(car_.init()) {}

void CarFeed::poll(uint64_t now, Signals& signals) {
    Reading* readings[] = {&signals.steering_deg, &signals.lateral_g};
    const bool discontinuity = !polled_ || now < last_poll_ms_ || now - last_poll_ms_ >= freshness_ms;
    last_poll_ms_ = now;
    polled_ = true;
    for (unsigned i = 0; i < 2; ++i) {
        Reading& sample = *readings[i];
        Topic& topic = topics_[i];
        char json[201];
        uint64_t sequence = 0;
        if (!ready_ || !car_.read(names[i], json, sizeof(json), &sequence)) {
            sample.valid = false;
            topic.reappearing = topic.seen;
            continue;
        }
        // Cache present at launch, app-loop pauses, a missing/reappearing
        // property or a restarted sequence each require a new change first.
        const bool baseline = discontinuity || topic.reappearing || (topic.seen && sequence < topic.sequence);
        const bool changed = !topic.seen || sequence != topic.sequence;
        topic.seen = true;
        topic.reappearing = false;
        topic.sequence = sequence;
        if (baseline) {
            sample.valid = false;
        } else if (changed) {
            double next = 0;
            sample.valid = decode(i == 0, json, next);
            if (sample.valid) {
                sample.value = next;
                sample.observed_ms = now;
            }
        } else if (now < sample.observed_ms || now - sample.observed_ms >= freshness_ms) {
            sample.valid = false;
        }
    }
}

} // namespace chassis
