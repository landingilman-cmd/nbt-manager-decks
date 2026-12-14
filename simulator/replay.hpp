#pragma once

#include "../views/view.hpp"
#include <math.h>

// The application uses a single fixed artwork bank per binary. The simulator
// has one UI thread and can bind the current bank before constructing/drawing.
const unsigned char* deck_art_data;
unsigned deck_art_size;

#define DECLARE_ART(name) extern const unsigned char name##_data[]; extern const unsigned name##_size
DECLARE_ART(DriveView);
DECLARE_ART(SprintTimer);
DECLARE_ART(WarmupView);
DECLARE_ART(ShiftView);
#undef DECLARE_ART

namespace decks {
struct ViewProbe {
    enum Preview { Saved, Cockpit, Focus };

    static Preview showing(const View& v, Preview preview) {
        if (preview!=Saved) return preview;
        if (v.layout_==View::CockpitUS || v.layout_==View::CockpitMetric) return Cockpit;
        if (v.layout_==View::FocusUS || v.layout_==View::FocusMetric) return Focus;
        return Saved;
    }

    static bool overview(const View& v) {
        return v.page_==View::Page::Overview && !v.options_ && !v.display_menu_;
    }

    static void compare(View& v, Preview& preview, Preview choice, uint64_t now) {
        // Back cancels any in-progress editor without applying it.
        for (int i=0; !overview(v) && i<5; ++i) v.input(Input::Back, now);
        preview = choice==showing(v, Saved) ? Saved : choice;
        v.dirty_ = true;
    }

    static bool draw(View& v, Preview preview, uint32_t* target) {
        // Never expose a temporary comparison to the display preference writer.
        const unsigned saved = v.layout_;
        if (overview(v)) {
            if (preview==Cockpit) v.layout_ = v.metric() ? View::CockpitMetric : View::CockpitUS;
            if (preview==Focus) v.layout_ = v.metric() ? View::FocusMetric : View::FocusUS;
        }
        const bool changed = v.draw(target);
        v.layout_ = saved;
        return changed;
    }

    static bool metric(const View& v) { return !v.display_menu_ && v.layout_==View::CockpitMetric; }
    static bool classic(const View& v) { return !v.display_menu_ && v.layout_==View::Classic; }
    static bool target(const View& v) { return !v.options_ && ShiftViewState::target(v.selected_)==5800; }
    static bool reviewing(const View& v) { return v.inspecting_ && v.offset_==1; }
    static bool measuring(const View& v) { return v.inspecting_ && v.anchor_==1 && v.offset_==2; }
    static bool menuItem(const View& v, unsigned row) {
        const unsigned order[] = {View::CockpitUS, View::CockpitMetric, View::FocusUS,
                                  View::FocusMetric, View::Classic, View::BoostUS, View::BoostMetric};
        return !v.display_menu_ && row<v.layoutCount() && v.layout_==order[row];
    }
    static bool saved(const View& v) { return v.review_.saved && v.review_.elapsed==v.records_.last_ms; }
    static bool overlay(const View& v) {
        return v.best_run_.best && v.best_run_.elapsed>0 && v.best_run_.elapsed==v.records_.best_ms &&
               v.best_run_.elapsed==v.records_.previous_ms && v.review_.elapsed==v.records_.last_ms &&
               v.review_.elapsed>v.best_run_.elapsed && !v.review_.best;
    }
    static bool finished(const View& v) {
        return v.timer_.state == LT_DONE && v.review_.elapsed > 4000 && v.review_.elapsed < 6500
               && v.review_.split && v.review_.split < v.review_.elapsed && v.review_.trace.duration;
    }
    static bool source(const View& v, bool carOnly) {
        const auto& data = v.last_;
        const int source = carOnly ? DECK_LINK_CDS : DECK_LINK_DIAG;
        return data.transport==source && data.speed_kph.source==source && data.oil_c.source==source &&
               data.rpm.source==source && data.rpm.valid && data.speed_kph.valid && data.oil_c.valid &&
               data.boost_psi.valid==!carOnly && data.coolant_c.valid==!carOnly && data.trans_c.valid==!carOnly;
    }
};
}

namespace simulator {
using decks::View;
using decks::ViewProbe;
using decks::Input;
using decks::App;

inline App bind(unsigned i) {
    const unsigned char* banks[] = {DriveView_data, SprintTimer_data, WarmupView_data, ShiftView_data};
    const unsigned sizes[] = {DriveView_size, SprintTimer_size, WarmupView_size, ShiftView_size};
    deck_art_data = banks[i];
    deck_art_size = sizes[i];
    return static_cast<App>(i);
}

// Synthetic keyframes. The three short RPM drops represent gear changes.
struct Point { double t, kph, rpm, psi; };

template<unsigned N> Point interpolate(const Point (&route)[N], double t) {
    for (unsigned i = 1; i < N; ++i) {
        const Point a = route[i-1], b = route[i];
        if (t <= b.t) {
            const double f = (t - a.t) / (b.t - a.t);
            return {t, a.kph + f*(b.kph-a.kph), a.rpm + f*(b.rpm-a.rpm), a.psi + f*(b.psi-a.psi)};
        }
    }
    return route[N-1];
}

inline Point road(double t) {
    static const Point route[] = {
        { 0,  108, 2950,  3}, { 4, 93, 2535, -3}, { 7, 65, 2550, -6},
        { 8,   63, 4100,  4}, {10, 99, 6460, 17}, {10.3, 101, 4450, 8},
        {12,  120, 5300, 14}, {13, 122, 3320,  1}, {17, 110, 3000, -2},
        {21,   69, 2720, -6}, {23, 46, 2900, -4}, {24, 46, 4400,  3},
        {25.5, 70, 6710, 18}, {25.8, 72, 4680, 9}, {28, 104, 6770, 16},
        {28.5,105, 4550,  5}, {30,108, 2950,  3}
    };
    return interpolate(route, fmod(t, 30.));
}

inline Point launch(double t) {
    static const Point run[] = {
        {0, 0, 820, -5}, {1, 0, 1500, -1}, {1.5, 0, 2250, 1},
        {2, 12, 3070, 8}, {3.3, 43, 6600, 17}, {3.5, 45, 4300, 7},
        {5, 70, 6690, 16}, {5.2, 72, 4680, 8}, {7.2, 103, 6740, 15},
        {7.5, 105, 4550, 7}, {8, 108, 2950, 3}
    };
    return t < 8 ? interpolate(run, t) : road(t-8);
}

class Replay {
    View drive, sprint, warmup, shift;
    View* views[4] = {&drive, &sprint, &warmup, &shift};
    ViewProbe::Preview previews[4] = {};
    DeckTelemetry frame = {};
    uint64_t start = 0;
    bool gap = false;
    unsigned attempt = 0;

    void sample() {
        const double time = now * .001;
        // Make the second lap slower so a fresh profile can compare both
        // traces immediately. The third lap sets a new synthetic best.
        const double rate[] = {1.0, .90, 1.07, .96};
        const Point p = start ? launch((now-start) * .001 * rate[(attempt-1)%4]) : road(time+8.5);
        frame.transport = carOnly ? DECK_LINK_CDS : DECK_LINK_DIAG;
        const auto reading = [this](double v) -> DeckReading { return {v, now, 1, frame.transport}; };
        frame.speed_kph = reading(p.kph);
        frame.rpm = reading(p.rpm + 14*sin(7*time));
        frame.oil_c = reading(104 - 70*exp(-time/110) + 1.3*sin(time*.13));
        // Match the documented independent car-data topics. No stale boost,
        // coolant or transmission reading is carried across a source change.
        frame.boost_psi = carOnly ? DeckReading{} : reading(p.psi + .2*sin(3*time));
        frame.coolant_c = carOnly ? DeckReading{} : reading(94 - 56*exp(-time/65) + 1.6*sin(time*.17));
        frame.trans_c = carOnly ? DeckReading{} : reading(89 - 62*exp(-time/150) + .8*sin(time*.11));
        frame.updated_ms = now;
        frame.connected = 1;
        frame.discontinuity = gap;
        gap = false;
    }

public:
    unsigned active = 0;
    uint64_t now = 0;
    bool paused = false, lost = false, carOnly = false;
    enum { StepMs = 50 };

    explicit Replay(const char* dir)
        : drive(bind(0), dir), sprint(bind(1), dir), warmup(bind(2), dir), shift(bind(3), dir) {
        // Seed a full thermal history without manufacturing any saved runs.
        for (unsigned i = 0; i < 120000/StepMs; ++i) tick();
    }

    void tick() {
        if (paused) return;
        now += StepMs;
        if (!lost) sample();
        for (View* view : views) view->update(frame, now);
        frame.discontinuity = 0;
    }

    ViewProbe::Preview showing() const { return ViewProbe::showing(*views[active], previews[active]); }
    void compare(ViewProbe::Preview which) {
        ViewProbe::compare(current(), previews[active], which, now);
    }

    void input(Input key) {
        if (key==Input::Options && ViewProbe::overview(current())) previews[active]=ViewProbe::Saved;
        current().input(key, now);
    }

    void select(unsigned app) {
        active = app;
        if (app == 1 && !start) restart();
    }

    void restart() {
        // A fresh standstill and a discontinuity prevent interpolation across
        // the jump from cruising speed, even if a previous sprint was running.
        for (int i = 0; i < 4 && !sprint.input(Input::Back, now); ++i) {}
        ++attempt;
        start = now;
        gap = true;
    }

    void toggleSignal() {
        lost = !lost;
        if (!lost) changeSource(carOnly);
    }

    void changeSource(bool carData) {
        carOnly = carData;
        lost = false;
        gap = true;
        sample();
        for (View* view : views) view->update(frame, now);
        frame.discontinuity = 0;
    }

    bool draw(uint32_t* target) {
        bind(active);
        return ViewProbe::draw(current(), previews[active], target);
    }

    View& current() { return *views[active]; }
};
}
