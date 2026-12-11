#ifndef NBT_DECK_SPRINT_REVIEW_HPP
#define NBT_DECK_SPRINT_REVIEW_HPP

#include "../telemetry/telemetry.h"
#include "original/drive_frame.h"
#include "original/launch_records.h"
#include <string.h>

namespace decks {

struct SprintRunTrace {
    // The recorded trace starts before the estimated launch and ends after
    // the estimated crossing. Both bracketing samples can be one fresh interval away.
    enum { Interval = 250, MaxDuration = LT_TIMEOUT_MS + 2 * DRIVE_STALE_MS,
           Capacity = MaxDuration / Interval + 1 };
    static_assert(MaxDuration < 65536, "Saved trace offsets must fit 16 bits");
    struct Sample {
        unsigned milliseconds;
        int kph;
    };
    Sample samples[Capacity];
    uint64_t zero;
    unsigned duration;

    void start(uint64_t standstill) {
        memset(samples, 0, sizeof samples);
        zero = standstill;
        duration = 0;
    }

    void record(uint64_t time, int kph) {
        if (!zero || time <= zero || time - zero >= Capacity * Interval) return;
        duration = static_cast<unsigned>(time - zero);
        samples[duration / Interval] = {duration, kph};
    }
};

struct SprintRunReview {
    SprintRunTrace trace;
    unsigned split, elapsed, gap, launch_offset;
    int peak, source;
    bool best, saved;

    bool save(const char* path, const LaunchRecords& records) const;
    static void load(const char* path, LaunchRecords& records, SprintRunReview& review);

private:
    // L3 extends the L2 record times with split, largest gap, time from standstill
    // to estimated launch, peak, source and best flag. Each occupied trace bucket
    // then contributes a 16-bit millisecond offset and an 8-bit speed in km/h.
    enum { Header = 33, Check = 4, MaxBytes = Header + SprintRunTrace::Capacity * 3 + Check };

    static uint32_t checksum(const unsigned char* bytes, size_t length) {
        uint32_t hash = 2166136261u;
        for (size_t i = 0; i < length; ++i) hash = (hash ^ bytes[i]) * 16777619u;
        return hash;
    }
};

inline bool SprintRunReview::save(const char* path, const LaunchRecords& records) const {
    unsigned char data[MaxBytes] = {'L', 3};
    writeRecord(data + 2, records.best_ms);
    writeRecord(data + 6, records.last_ms);
    writeRecord(data + 10, records.previous_ms);
    writeRecord(data + 14, records.third_ms);
    writeRecord(data + 18, split);
    writeRecord(data + 22, gap);
    writeRecord(data + 26, launch_offset);
    data[30] = static_cast<unsigned char>(peak);
    data[31] = static_cast<unsigned char>(source);
    data[32] = best ? 1 : 0;
    size_t size = Header;
    for (const SprintRunTrace::Sample& point : trace.samples) {
        if (!point.milliseconds) continue;
        data[size++] = static_cast<unsigned char>(point.milliseconds);
        data[size++] = static_cast<unsigned char>(point.milliseconds >> 8);
        data[size++] = static_cast<unsigned char>(point.kph);
    }
    writeRecord(data + size, checksum(data, size));
    return savePersistentBytes(path, data, size + Check);
}

inline void SprintRunReview::load(const char* path, LaunchRecords& records, SprintRunReview& review) {
    FILE* file = fopen(path, "rb");
    if (!file) return;
    unsigned char data[MaxBytes] = {};
    const size_t size = fread(data, 1, sizeof data, file);
    const bool complete = fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!complete || data[0] != 'L') return;
    const bool legacy = (data[1] == 1 && size == 10) || (data[1] == 2 && size == kLaunchRecordBytes);
    if (!legacy && (data[1] != 3 || size < Header + 3 + Check ||
        (size - Header - Check) % 3 || readRecord(data + size - Check) != checksum(data, size - Check))) return;

    const LaunchRecords times = {readRecord(data + 2), readRecord(data + 6),
                                 readRecord(data + 10), readRecord(data + 14)};
    if (!plausibleRecord(times.best_ms) || !plausibleRecord(times.last_ms) ||
        !plausibleRecord(times.previous_ms) || !plausibleRecord(times.third_ms)) return;
    if (legacy) {
        records = times;
        return;
    }

    SprintRunReview next = {};
    next.elapsed = times.last_ms;
    next.split = readRecord(data + 18);
    next.gap = readRecord(data + 22);
    next.launch_offset = readRecord(data + 26);
    next.peak = data[30];
    next.source = data[31];
    if (!next.elapsed || !times.best_ms || times.best_ms > next.elapsed ||
        next.split > next.elapsed || !next.gap || next.gap >= DRIVE_STALE_MS ||
        next.launch_offset >= DRIVE_STALE_MS || next.source > DECK_LINK_MIXED ||
        data[32] > 1 || (data[32] == 1 && times.best_ms != next.elapsed)) return;
    next.best = data[32] != 0;
    next.saved = true;
    int final_speed = 0;
    for (size_t i = Header; i < size - Check; i += 3) {
        const unsigned ms = unsigned(data[i]) | (unsigned(data[i + 1]) << 8);
        const unsigned slot = ms / SprintRunTrace::Interval;
        final_speed = data[i + 2];
        if (ms <= next.trace.duration || slot >= SprintRunTrace::Capacity ||
            next.trace.samples[slot].milliseconds || final_speed > next.peak) return;
        next.trace.samples[slot] = {ms, final_speed};
        next.trace.duration = ms;
    }
    if (final_speed * 1000 < LT_TARGET_MKPH || next.launch_offset + next.elapsed > next.trace.duration) return;
    records = times;
    review = next;
}

} // namespace decks
#endif
