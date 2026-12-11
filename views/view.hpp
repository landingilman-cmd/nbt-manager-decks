#ifndef ORIGINAL_NBT_MANAGER_VIEW_HPP
#define ORIGINAL_NBT_MANAGER_VIEW_HPP

#include "../telemetry/telemetry.h"
#include "original/launch_records.h"
#include "original/shift_view_state.h"
#include "original/sprint_timer_state.h"
#include "original/thermal_trend.h"

namespace decks {

enum class App { Drive, Sprint, Warmup, Shift };
enum class Input { Back, Options, Up, Down, Select };

class View {
public:
    enum { Width = 1280, Height = 480 };
    View(App app, const char* app_data_dir);
    void update(const DeckTelemetry& telemetry, uint64_t now_ms);
    bool input(Input action, uint64_t now_ms);  // true requests return to Manager
    // Caller retains this 1280 x 480 RGBA8 buffer (top-left origin) between frames.
    // Returns false if no rendered content changed.
    bool draw(uint32_t* rgba);

private:
    friend struct ViewProbe;
    static const unsigned ModelCount = 144;
    App app_;
    DeckTelemetry last_;
    uint64_t now_, opened_, last_speed_ms_;
    unsigned selected_, cursor_;
    bool opened_set_, options_, dirty_, save_failed_, best_, saved_;
    unsigned images_[ModelCount];
    char labels_[4][96], path_[384];
    ShiftViewState shift_;
    ThermalTrend trends_[3];
    launch_timer timer_;
    LaunchRecords records_;
    SprintTrace trace_;

    void image(unsigned model, unsigned asset);
    void label(unsigned slot, const char* value);
    void glyphs(unsigned model, unsigned base, unsigned width, const char* alphabet,
                const char* value, unsigned blank, bool center = false);
    struct History {
        enum { Capacity = 61 };
        struct Bucket {
            uint64_t time;
            float low, high, latest;
            bool joins_previous;
        };
        Bucket buckets[Capacity];
        uint64_t newest, cutoff;
        int source;
        bool valid;
        History();
        void reset(uint64_t through);
        void observe(const DeckReading& reading, uint64_t now, unsigned age, unsigned interval);
        const Bucket* at(uint64_t time, unsigned interval) const;
    };
    struct RunTrace {
        enum { Interval = 250, Capacity = (LT_TIMEOUT_MS + 1000) / Interval + 1 };
        struct Sample {
            unsigned milliseconds;
            int kph;
        };
        Sample samples[Capacity];
        uint64_t zero;
        unsigned duration;
        void start(uint64_t standstill);
        void record(uint64_t time, int kph);
    };
    struct RunReview {
        RunTrace trace;
        unsigned split, elapsed, gap;
        int peak, source;
        bool best, saved;
    };
    History history_[3];
    RunTrace run_trace_;
    RunReview review_;
    unsigned sprint_gap_;
    bool details_, boost_peak_valid_;
    double boost_peak_;
    uint64_t reset_through_;

    void updateDetails();
    void drawDetails(uint32_t* out) const;
    void drawOverviewExtras(uint32_t* out) const;
    void drawHistory(uint32_t* out, const History& series, unsigned interval,
                     int x, int y, int width, int height, double lo, double hi,
                     double multiplier, double offset, uint32_t color) const;

    void drive();
    void warmup();
    void sprint();
    void shift();
    void clearRun();
    void acceptSpeed(uint64_t sampled, int kph);
    void drawOptions(uint32_t* out) const;
};
}
#endif
