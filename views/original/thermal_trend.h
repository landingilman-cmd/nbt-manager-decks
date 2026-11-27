#ifndef THERMAL_TREND_H
#define THERMAL_TREND_H

#include "gauge_core.h"
#include <float.h>

class ThermalTrend {
public:
    enum Result { Collecting, Rising, Steady, Falling };

    ThermalTrend() { reset(); }

    void reset() {
        latest_ = 0;
        start_ = count_ = 0;
    }

    void observe(double celsius, uint64_t sampled_ms) {
        if (!sampled_ms || !(celsius >= -DBL_MAX && celsius <= DBL_MAX)) {
            reset();
            return;
        }
        if (sampled_ms <= latest_) return;
        if (latest_ && sampled_ms - latest_ >= BD_TEMP_STALE_MS) reset();
        latest_ = sampled_ms;
        if (count_ && sampled_ms - sample(count_ - 1).ms < SampleSpacingMs) return;

        while (count_ && sampled_ms - sample(0).ms > WindowMs) {
            start_ = (start_ + 1) % Capacity;
            --count_;
        }
        Sample& next = samples_[(start_ + count_) % Capacity];
        next.ms = sampled_ms;
        next.celsius = celsius;
        ++count_;
    }

    Result result() const {
        if (count_ < 6 || sample(count_ - 1).ms - sample(0).ms < MinimumHistoryMs)
            return Collecting;
        // Compare three-sample medians to reject a lone spike at either end.
        const double earlier = median(sample(0).celsius, sample(1).celsius, sample(2).celsius);
        const double recent = median(sample(count_ - 3).celsius, sample(count_ - 2).celsius,
                                     sample(count_ - 1).celsius);
        const double change = recent - earlier;
        // Oil and fallback coolant use 1 °C steps, while IAT uses 0.75 °C.
        // A 1.5 °C change exceeds one step on any of those inputs.
        if (change >= 1.5) return Rising;
        if (change <= -1.5) return Falling;
        return Steady;
    }

private:
    enum { SampleSpacingMs = 1000, WindowMs = 24000, MinimumHistoryMs = 8000,
           Capacity = WindowMs / SampleSpacingMs + 1 };
    struct Sample {
        uint64_t ms;
        double celsius;
    };
    Sample samples_[Capacity];
    uint64_t latest_;
    unsigned start_, count_;

    const Sample& sample(unsigned index) const { return samples_[(start_ + index) % Capacity]; }

    static double median(double a, double b, double c) {
        const double lower = a < b ? a : b;
        const double upper = a < b ? b : a;
        const double limited = c < upper ? c : upper;
        return lower > limited ? lower : limited;
    }
};

#endif
