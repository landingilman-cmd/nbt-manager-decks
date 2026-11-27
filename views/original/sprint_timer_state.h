#ifndef ID6_SPRINT_TIMER_STATE_H
#define ID6_SPRINT_TIMER_STATE_H

#include "drive_frame.h"
#include "launch_timer.h"
#include "sprint_timer_assets.h"

#include <string.h>

inline bool sprintSpeedFrame(const char* payload, size_t size, uint64_t started,
                             uint64_t latest, uint64_t now, drive_frame& output) {
    if (!payload || size != sizeof(drive_frame) || !started) return false;
    drive_frame next;
    memcpy(&next, payload, sizeof next);
    if (next.rpm != -1 || next.kph < -1 || next.kph > 255 ||
        next.sampled_ms <= started || next.sampled_ms <= latest ||
        next.sampled_ms > now || now - next.sampled_ms >= DRIVE_STALE_MS) return false;
    output = next;
    return true;
}

inline unsigned sprintSpeedSteps(int kph, unsigned steps) {
    if (kph <= 0) return 0;
    const unsigned mkph = static_cast<unsigned>(kph) * 1000u;
    return mkph >= LT_TARGET_MKPH ? steps : mkph * steps / LT_TARGET_MKPH;
}

class SprintTrace {
    static const unsigned BucketMs = 500u;
    uint64_t first_ms_;
    int8_t levels_[kSprintTraceColumns];

public:
    SprintTrace() { reset(); }

    void reset() {
        first_ms_ = 0;
        for (unsigned i = 0; i < kSprintTraceColumns; ++i) levels_[i] = -1;
    }

    int record(uint64_t time_ms, int kph) {
        if (!time_ms || kph < 0) return -1;
        if (!first_ms_) first_ms_ = time_ms;
        if (time_ms < first_ms_) return -1;
        const uint64_t column = (time_ms - first_ms_) / BucketMs;
        if (column >= kSprintTraceColumns) return -1;
        const int8_t level = static_cast<int8_t>(sprintSpeedSteps(kph, kSprintTraceLevels));
        if (levels_[column] == level) return -1;
        levels_[column] = level;
        return static_cast<int>(column);
    }

    int level(unsigned column) const { return levels_[column]; }
};

#endif
