#ifndef ORIGINAL_NBT_MANAGER_VIEW_HPP
#define ORIGINAL_NBT_MANAGER_VIEW_HPP

#include "../telemetry/telemetry.h"
#include "sprint_review.hpp"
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
    enum class ShiftMenu { Targets, Custom, Reset };
    ShiftMenu shift_menu_ = ShiftMenu::Targets;
    unsigned edit_rpm_ = 0;
    bool confirm_reset_ = false;
    // Per-app preferences are independent of Sprint records and shift points.
    // Stored IDs are stable across versions, independent of menu position.
    enum Layout { FocusUS, FocusMetric, Classic, BoostUS, BoostMetric, CockpitUS, CockpitMetric };
    unsigned layout_ = CockpitUS;
    unsigned layout_cursor_ = 0;
    char display_path_[384] = {};
    bool display_menu_ = false, display_failed_ = false;
    unsigned layoutCount() const { return app_ == App::Drive ? 7 : 5; }
    static unsigned layoutAt(unsigned row) { return (row+5) % 7; }
    bool metric() const { return layout_ == FocusMetric || layout_ == BoostMetric || layout_ == CockpitMetric; }
    double degrees(double c) const { return metric() ? c : c * 1.8 + 32; }
    double speed(double kph) const { return metric() ? kph : kph * .621371; }
    double pressure(double psi) const { return metric() ? psi * .0689475729 : psi; }
    const char* tempUnit() const { return metric() ? "C" : "F"; }
    const char* speedUnit() const { return metric() ? "km/h" : "mph"; }
    const char* boostUnit() const { return metric() ? "bar" : "psi"; }
    void displayInput(Input action);
    void drawDisplayMenu(uint32_t* out) const;
    void drawFocus(uint32_t* out) const;
    void drawCockpit(uint32_t* out) const;
    void drawSprintReview(uint32_t* out) const;
    void drawComparison(uint32_t* out) const;
    ThermalTrend trends_[3];
    // Each fluid can switch between vehicle feeds during a session. Keep their
    // observations separate so a change of sensor cannot create a temperature rise.
    struct ThermalCapture {
        uint64_t sampled;
        double first_c, peak_c;
    };
    ThermalCapture thermal_capture_[3][DECK_LINK_MIXED + 1] = {};
    unsigned thermal_source_[3] = {};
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
            unsigned char source;
            unsigned short sample_offset_ms; // last actual sample within the 500/2,000 ms bin
        };
        Bucket buckets[Capacity];
        uint64_t newest;
        int source;
        bool valid;
        History();
        void observe(const DeckReading& reading, uint64_t now, unsigned age, unsigned interval);
        const Bucket* at(uint64_t time, unsigned interval) const;
    };
    using RunTrace = SprintRunTrace;
    using RunReview = SprintRunReview;
    // The charts keep collecting samples while a copy is inspected.
    History history_[4], frozen_[4];
    void cockpitGraph(uint32_t* out, const History& series, int x, int y, int w, int h,
                      unsigned interval, double floorRange, uint32_t ink) const;
    bool inspecting_ = false;
    int anchor_ = -1;
    unsigned offset_ = 0;
    uint64_t frozen_time_ = 0;
    void drawInspection(uint32_t* out) const;
    RunTrace run_trace_;
    RunReview review_;
    RunReview best_run_{};
    unsigned sprint_gap_;
    enum class Page { Overview, Detail, Summary };
    Page page_ = Page::Overview;
    bool confirm_peak_reset_;
    // Capture the associated readings when the boost observation is first received.
    // The individual timestamps are kept so the screen can expose missing context.
    struct BoostPeak { DeckReading boost, rpm, speed, oil; } peak_;
    uint64_t reset_through_;

    void updateDetails();
    void drawDetails(uint32_t* out) const;
    void drawOverviewExtras(uint32_t* out) const;
    void drawHistory(uint32_t* out, const History& series, unsigned interval,
                     int x, int y, int width, int height, double lo, double hi,
                     double multiplier, double offset, uint32_t color, const char* unit = "") const;

    void drive();
    void drawBoostPeak(uint32_t* out) const;
    void warmup();
    void thermalLimits(int& low_f, int& high_f) const;
    void drawThermalSummary(uint32_t* out) const;
    void sprint();
    void shift();
    void shiftInput(Input action, uint64_t now_ms);
    void applyShiftTarget(unsigned setting);
    void clearRun();
    void acceptSpeed(uint64_t sampled, int kph);
    void drawOptions(uint32_t* out) const;
};
}
#endif
