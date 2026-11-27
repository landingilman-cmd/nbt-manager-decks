#ifndef SHIFT_VIEW_STATE_H
#define SHIFT_VIEW_STATE_H

#include "drive_frame.h"
#include <stddef.h>

enum { ShiftViewMaxRpm = 16383, ShiftViewMaxKph = 255 };

inline bool shiftViewSampleFresh(uint64_t sampled, uint64_t after, uint64_t now) {
    return sampled > after && sampled <= now && now - sampled < DRIVE_STALE_MS;
}

inline bool shiftViewFrame(const drive_frame& frame, size_t length,
                           uint64_t epoch, uint64_t latest, uint64_t now) {
    return length == sizeof frame && epoch && frame.sampled_ms > epoch &&
        shiftViewSampleFresh(frame.sampled_ms, latest, now) &&
        frame.rpm >= -1 && frame.rpm <= ShiftViewMaxRpm &&
        frame.kph >= -1 && frame.kph <= ShiftViewMaxKph;
}

class ShiftViewState {
public:
    enum { TargetCount = 6, ApproachRpm = 1200, TargetReached = 8 };

    ShiftViewState() { reset(0); }

    static unsigned target(unsigned option) {
        static const unsigned values[TargetCount] = {0, 5800, 6000, 6250, 6500, 6700};
        return option < TargetCount ? values[option] : 0;
    }

    static unsigned stage(int rpm, unsigned option) {
        const int threshold = static_cast<int>(target(option));
        if (!threshold || rpm < 0 || rpm > ShiftViewMaxRpm) return 0;
        const int remaining = threshold - rpm;
        if (remaining > ApproachRpm) return 0;
        if (remaining <= 0) return TargetReached;
        return 1 + (ApproachRpm - remaining) * (TargetReached - 1) / ApproachRpm;
    }

    void reset(uint64_t now) {
        latest_ = now;
        peak_ = -1;
    }

    bool observe(int rpm, uint64_t sampled, uint64_t now) {
        if (rpm < -1 || rpm > ShiftViewMaxRpm || !shiftViewSampleFresh(sampled, latest_, now))
            return false;
        latest_ = sampled;
        if (rpm <= peak_) return false;
        peak_ = rpm;
        return true;
    }

    int peak() const { return peak_; }

private:
    uint64_t latest_;
    int peak_;
};

#endif
