#ifndef ID6_LAUNCH_RECORDS_H
#define ID6_LAUNCH_RECORDS_H

#include "launch_timer.h"
#include "gauge_preferences.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

// Best and recent times for one speed range in milliseconds, 0 meaning none.
// Kept outside Plugins so replacing the app folder preserves them.
struct LaunchRecords {
    uint32_t best_ms;
    uint32_t last_ms;
    uint32_t previous_ms;
    uint32_t third_ms;
};

enum { kLaunchRecordBytes = 18 };

inline uint32_t readRecord(const unsigned char* data) {
    return static_cast<uint32_t>(data[0]) | static_cast<uint32_t>(data[1]) << 8 |
           static_cast<uint32_t>(data[2]) << 16 | static_cast<uint32_t>(data[3]) << 24;
}

inline void writeRecord(unsigned char* data, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) data[i] = static_cast<unsigned char>(value >> (8 * i));
}

inline bool plausibleRecord(uint32_t ms) { return ms == 0 || ms <= LT_TIMEOUT_MS; }

// Compare the displayed hundredths, so the delta agrees with the two times.
inline bool launchLatestDelta(const LaunchRecords& records, uint32_t& hundredths) {
    if (!records.best_ms || records.last_ms < records.best_ms ||
        !plausibleRecord(records.best_ms) || !plausibleRecord(records.last_ms)) return false;
    hundredths = records.last_ms / 10u - records.best_ms / 10u;
    return true;
}

// Records after a finished run: always the new last time, the best only when beaten.
inline LaunchRecords withFinishedRun(const LaunchRecords& records, uint32_t result_ms) {
    LaunchRecords next = {lt_is_better(result_ms, records.best_ms) ? result_ms : records.best_ms, result_ms, records.last_ms, records.previous_ms};
    return next;
}

#endif
