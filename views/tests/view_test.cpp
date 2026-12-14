// Exercise the exact view, compressed artwork, input handling and on-disk state
// linked in the corresponding native package. All sensor samples are test fixtures.
#include "../view.hpp"
#include "../../telemetry/internal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace decks {
struct ViewProbe {
    static const char* label(const View& view, unsigned i) { return view.labels_[i]; }
    static unsigned asset(const View& view, unsigned i) { return view.images_[i]; }
    static const launch_timer& timer(const View& view) { return view.timer_; }
    static bool details(const View& view) { return view.page_ != View::Page::Overview; }
    static bool peakPage(const View& view) { return view.app_ == App::Drive && view.page_ == View::Page::Summary; }
    static bool confirmingPeak(const View& view) { return view.confirm_peak_reset_; }
    static const View::BoostPeak& peak(const View& view) { return view.peak_; }
    static const View::RunReview& review(const View& view) { return view.review_; }
    static const View::RunReview& bestRun(const View& view) { return view.best_run_; }
    static int anchor(const View& view) { return view.anchor_; }
    static const View::History::Bucket* bucket(const View& view, unsigned channel, uint64_t time,
                                                unsigned interval) { return view.history_[channel].at(time, interval); }
    static bool menu(const View& view) { return view.options_; }
    static bool layoutMenu(const View& v) { return v.display_menu_; }
    static unsigned layout(const View& v) { return v.layout_; }
    static bool failed(const View& v) { return v.display_failed_; }
    static bool inspecting(const View& v) { return v.inspecting_; }
    static unsigned offset(const View& v) { return v.offset_; }
    static const View::History::Bucket* frozen(const View& v, unsigned i, unsigned t, unsigned interval) {
        return v.frozen_[i].at(t,interval);
    }
    static bool comparison(const View& v) { return v.app_ == App::Sprint && v.page_ == View::Page::Summary; }
    static void metric(View& v, bool on) {
        v.layout_ = on ? View::FocusMetric : View::FocusUS;
        v.dirty_ = true;
        if (on) assert(v.speed(80)==80 && v.degrees(85)==85 && v.pressure(10)>.689 && v.pressure(10)<.690);
        else assert(v.speed(80)>49 && v.speed(80)<50 && v.degrees(85)==185 && v.pressure(10)==10);
    }
    static bool shiftSaveFailed(const View& view) { return view.save_failed_; }
    static unsigned editRpm(const View& view) { return view.edit_rpm_; }
    static bool thermalSummary(const View& view) { return view.app_ == App::Warmup && view.page_ == View::Page::Summary; }
    static const View::ThermalCapture& capture(const View& view, unsigned fluid) {
        return view.thermal_capture_[fluid][view.thermal_source_[fluid]];
    }
    static void thermalLimits(const View& view, int& lo, int& hi) { view.thermalLimits(lo, hi); }
    static unsigned last(const View& view) { return view.records_.last_ms; }
};
}
using namespace decks;
typedef ViewProbe P;
static uint32_t pixels[View::Width * View::Height + 2];
static const uint32_t guard = 0x15c04757;

static void render(View& v, const char* out, const char* name) {
    pixels[0] = pixels[View::Width * View::Height + 1] = guard;
    assert(v.draw(pixels+1));
    assert(!v.draw(pixels+1));
    assert(pixels[0] == guard && pixels[View::Width * View::Height + 1] == guard);
    size_t visible=0;
    for (size_t i=1; i<=View::Width*View::Height; ++i) {
        assert((pixels[i] >> 24) == 255u);
        if (pixels[i] != pixels[1]) ++visible;
    }
    assert(visible > 100000);
    char path[1024];
    assert(snprintf(path,sizeof path,"%s/%s.ppm",out,name)<int(sizeof path));
    FILE* f = fopen(path,"wb");
    assert(f);
    fprintf(f,"P6\n%d %d\n255\n",View::Width,View::Height);
    for (unsigned y=0;y<View::Height;++y) {
        unsigned char row[View::Width*3];
        for(unsigned x=0;x<View::Width;++x) {
            const uint32_t pixel=pixels[1+y*View::Width+x];
            row[3*x]=static_cast<unsigned char>(pixel);
            row[3*x+1]=static_cast<unsigned char>(pixel >> 8);
            row[3*x+2]=static_cast<unsigned char>(pixel >> 16);
        }
        assert(fwrite(row,1,sizeof row,f)==sizeof row);
    }
    assert(fclose(f)==0);
}

static DeckReading sample(double v, uint64_t t, int source=DECK_LINK_DIAG) {
    DeckReading reading = {v,t,1,source};
    return reading;
}

static void chooseLayout(View& v, unsigned index, unsigned t) {
    assert(!v.input(Input::Options,t) && P::layoutMenu(v));
    for (unsigned k = 0; k < 7; ++k) v.input(Input::Up,t);
    for (unsigned k = 0; k < (index+2)%7; ++k) v.input(Input::Down,t);
    assert(!v.input(Input::Select,t) && !P::layoutMenu(v));
    assert(P::layout(v) == index);
}

static void drive(const char* dir) {
    View v(App::Drive,dir);
    DeckTelemetry d={};
    v.update(d,100);
    assert(strcmp(P::label(v,0),"--")==0);
    assert(strcmp(P::label(v,3),"Waiting for vehicle telemetry")==0);
    d.updated_ms=200; d.transport=DECK_LINK_DIAG;
    d.rpm=sample(800,200); d.speed_kph=sample(0,200); d.boost_psi=sample(-0.01,200);
    d.oil_c=sample(90,200); d.ethanol_pct=sample(43,200);
    v.update(d,200);
    assert(strcmp(P::label(v,0),"0.0")==0);
    assert(strcmp(P::label(v,1),"0.0")==0);
    assert(strcmp(P::label(v,2),"194.0")==0);
    assert(P::asset(v,112)==58420);
    d.ethanol_pct.valid=0;
    v.update(d,215);
    assert(strcmp(P::label(v,1),"0.0")==0 && strstr(P::label(v,3),"All 4 readings live"));
    render(v,dir,"DriveView-idle");
    d.transport=DECK_LINK_MIXED;
    d.oil_c.source=DECK_LINK_CDS;
    v.update(d,216);
    assert(strcmp(P::label(v,3),"Diag + CDS  |  All 4 readings live")==0);
    render(v,dir,"DriveView-mixed");
    d.speed_kph=sample(100,250);
    v.update(d,250);
    assert(P::asset(v,111)==58426 && P::asset(v,112)==58422);  // 62 mph
    assert(strstr(P::label(v,3),"All 4 readings live"));
    for (unsigned i = 1; i <= 60; ++i) {
        const uint64_t t = 300 + 500 * i;
        d.updated_ms = t;
        d.rpm = sample(1300 + (i * 217) % 3500, t);
        d.speed_kph = sample(80, t, DECK_LINK_CDS);
        d.boost_psi = sample((i * 37) % 190 * .1, t);
        d.oil_c = sample(92, t, DECK_LINK_CDS);
        if (i == 41) d.boost_psi.valid = 0;
        v.update(d, t);
    }
    assert(!P::bucket(v, 0, 20800, 500));
    render(v,dir,"DriveView-cockpit");
    View steady(App::Drive,"");
    steady.update(d,30300);
    assert(steady.draw(pixels+1));
    steady.update(d,30400);
    assert(!steady.draw(pixels+1)); // A clock tick alone does not upload another texture.
    v.input(Input::Options, 30300);
    v.input(Input::Down, 30300);
    render(v,dir,"DriveView-display");
    assert(!v.input(Input::Back,30300) && !P::layoutMenu(v) && P::layout(v)==5);
    chooseLayout(v,6,30300);
    render(v,dir,"DriveView-cockpit-metric");
    assert(P::layout(View(App::Drive,dir))==6);
    chooseLayout(v,4,30300);
    render(v,dir,"DriveView-boost-metric");
    View persisted(App::Drive,dir);
    assert(P::layout(persisted)==4);
    chooseLayout(v,2,30300);
    render(v,dir,"DriveView-classic");
    chooseLayout(v,0,30300);
    render(v,dir,"DriveView-focus");
    chooseLayout(v,5,30300);
    assert(P::bucket(v, 0, 21300, 500) && !P::bucket(v, 0, 21300, 500)->joins_previous);
    assert(P::bucket(v, 3, 30300, 500)->sample_offset_ms==300);
    assert(!v.input(Input::Down, 30300) && P::details(v));
    render(v,dir,"DriveView-live-traces");
    assert(!v.input(Input::Options,30300) && P::inspecting(v));
    for (int i=0; i<19; ++i) v.input(Input::Up,30300);
    assert(P::offset(v)==19 && !P::frozen(v,0,20800,500));
    assert(P::frozen(v,2,20800,500)->source==DECK_LINK_CDS);
    render(v,dir,"DriveView-inspect-gap");
    v.input(Input::Select,30300);
    v.input(Input::Down,30300);
    assert(P::anchor(v)==19 && P::offset(v)==18);
    render(v,dir,"DriveView-pinned-gap");
    v.input(Input::Select,30300);
    assert(P::anchor(v)==-1);
    render(v,dir,"DriveView-inspect");
    v.input(Input::Select,30300);
    render(v,dir,"DriveView-pinned-same");
    for (int i=0; i<75; ++i) v.input(Input::Up,30300);
    assert(P::offset(v)==60);
    for (int i=0; i<75; ++i) v.input(Input::Down,30300);
    assert(!P::offset(v));
    assert(P::anchor(v)==18);
    render(v,dir,"DriveView-pinned");
    assert(!v.input(Input::Back,30300) && !P::inspecting(v) && P::details(v));
    assert(P::anchor(v)==-1);
    P::metric(v,true);
    render(v,dir,"DriveView-metric-traces");
    assert(!v.input(Input::Select, 30300) && P::peakPage(v));
    const auto peak = P::peak(v);
    assert(peak.speed.value==80 && peak.oil.value==92);
    render(v,dir,"DriveView-metric-peak");
    P::metric(v,false);
    assert(peak.boost.value > 18 && peak.speed.source == DECK_LINK_CDS);
    render(v,dir,"DriveView-peak-snapshot");
    v.input(Input::Down, 30300);
    assert(P::peakPage(v)); // Extra detents at the last page do not wrap to the first.
    v.input(Input::Select, 30300);
    assert(P::confirmingPeak(v));
    assert(!v.input(Input::Back, 30300) && !P::confirmingPeak(v) && P::peak(v).boost.valid);
    v.input(Input::Select, 30300);
    v.input(Input::Select, 30300);
    assert(!P::confirmingPeak(v) && strcmp(P::label(v,1),"--")==0);
    v.update(d,30320);
    assert(strcmp(P::label(v,1),"--")==0);
    d.boost_psi = sample(5.5, 30400);
    d.updated_ms = 30400;
    v.update(d,30400);
    assert(strcmp(P::label(v,1),"5.5")==0);
    assert(!v.input(Input::Back, 30400) && !P::peakPage(v) && P::details(v));
    assert(!v.input(Input::Up, 30400) && !P::details(v));
    assert(!v.input(Input::Up, 30400) && !P::details(v));
    v.update(d,34500);
    assert(strcmp(P::label(v,3),"Vehicle telemetry stale")==0);
    assert(v.input(Input::Back,34500));

    // The telemetry queue can change sources to a cached sample with an older timestamp.
    // Keep the observed history but never draw through the handoff or a queue gap.
    View fallback(App::Drive,dir);
    DeckTelemetry f = {};
    f.rpm = sample(3100, 1000);
    fallback.update(f, 1000);
    f.rpm = sample(1200, 900, DECK_LINK_CDS);
    fallback.update(f, 1200);
    f.rpm = sample(1800, 1510, DECK_LINK_CDS);
    fallback.update(f, 1510);
    assert(P::bucket(fallback, 1, 1000, 500)->latest == 3100);
    assert(!P::bucket(fallback, 1, 1510, 500)->joins_previous);
    f.rpm = sample(2100, 2020, DECK_LINK_CDS);
    fallback.update(f, 2020);
    assert(P::bucket(fallback, 1, 2020, 500)->joins_previous);
    f.discontinuity = 1; f.updated_ms = 2520;
    f.rpm = sample(2200, 2520, DECK_LINK_CDS);
    fallback.update(f, 2520);
    assert(!P::bucket(fallback, 1, 2520, 500)->joins_previous);

    // Context stays tied to the pressure sample even as fresh vehicle data arrives.
    f.discontinuity = 0;
    f.boost_psi = sample(17.8, 2600);
    f.speed_kph = sample(99, 2450, DECK_LINK_CDS);
    f.oil_c = sample(80, 2700); // Newer than the peak, so it cannot describe that event.
    fallback.update(f, 2700);
    f.rpm = sample(4400, 2750);
    fallback.update(f, 2750);
    assert(P::peak(fallback).rpm.value == 2200 && P::peak(fallback).speed.sampled_ms == 2450);
    assert(!P::peak(fallback).oil.valid);
    fallback.input(Input::Down, 2800);
    fallback.input(Input::Down, 2800);
    render(fallback,dir,"DriveView-peak-mixed-cadence");
    fallback.input(Input::Select, 2800);
    f.boost_psi = sample(18.2, 2900);
    fallback.update(f, 2900);
    assert(!P::confirmingPeak(fallback)); // Do not clear a new peak on an old confirmation.

    // Inspecting is read-only, even after live data overwrites the full ring.
    View rolling(App::Drive,"");
    f.rpm=sample(2345,1000); rolling.update(f,1000);
    rolling.input(Input::Down,1000); rolling.input(Input::Options,1000);
    assert(rolling.draw(pixels+1));
    f.rpm=sample(6100,31500); rolling.update(f,31500);
    assert(!rolling.draw(pixels+1));
    assert(P::frozen(rolling,1,1000,500)->latest==2345 && !P::bucket(rolling,1,1000,500));
    assert(P::bucket(rolling,1,31500,500)->latest==6100);
    rolling.input(Input::Back,31500);
    assert(!P::inspecting(rolling) && rolling.draw(pixels+1));
    rolling.input(Input::Back,31500);
    chooseLayout(rolling,1,31500); // No app storage, session-only.
    char path[640];
    snprintf(path,sizeof path,"%s/missing-folder",dir);
    View cannot_save(App::Drive,path);
    cannot_save.input(Input::Options,10); cannot_save.input(Input::Down,10);
    cannot_save.input(Input::Select,10);
    assert(P::failed(cannot_save) && P::layoutMenu(cannot_save) && P::layout(cannot_save)==5);
    cannot_save.input(Input::Back,10);
    assert(!P::layoutMenu(cannot_save) && !P::failed(cannot_save));
    snprintf(path,sizeof path,"%s/DriveView.display",dir);
    const unsigned char corrupt[]={'G',1,250,0};
    assert(savePersistentBytes(path,corrupt,sizeof corrupt));
    View bad(App::Drive,dir);
    assert(P::layout(bad)==5);
    f.rpm=sample(1550,7500,DECK_LINK_CDS);
    f.speed_kph=sample(72,7500,DECK_LINK_CDS);
    f.oil_c=sample(80,7500,DECK_LINK_CDS);
    f.updated_ms=7500; f.transport=DECK_LINK_CDS;
    bad.update(f,7500);
    render(bad,dir,"DriveView-car-only");
    bad.update(f,12000);
    render(bad,dir,"DriveView-outage");
}

static void warm(const char* dir) {
    View v(App::Warmup,dir);
    DeckTelemetry d={};
    d.transport = DECK_LINK_CDS;
    d.updated_ms = 100;
    d.oil_c = sample(24,100,DECK_LINK_CDS);
    v.update(d,100);
    assert(P::asset(v,81) == 59035 && P::asset(v,82) == 59035);
    render(v,dir,"WarmupView-car-data-only");
    View cold(App::Warmup,"");
    DeckTelemetry extreme=d;
    extreme.oil_c=sample(-40,100,DECK_LINK_CDS);
    cold.update(extreme,100);
    extreme.oil_c=sample(170,11000,DECK_LINK_CDS);
    extreme.updated_ms=11000;
    cold.update(extreme,11000);
    assert(P::capture(cold,0).first_c==-40 && P::capture(cold,0).peak_c==170);
    render(cold,dir,"WarmupView-oil-range");
    d.transport=DECK_LINK_DIAG;
    for (unsigned i=0;i<=8;++i) {
        const unsigned t=1000+i*1000;
        d.updated_ms=t;
        d.oil_c=sample(20.+0.5*i,t);
        d.coolant_c=sample(50,t);
        d.trans_c=sample(40.-0.5*i,t);
        v.update(d,t);
    }
    assert(P::asset(v,60)==59017 && P::asset(v,61)==59015); // 75 F
    assert(P::asset(v,80)==59032 && P::asset(v,81)==59033 && P::asset(v,82)==59034);
    render(v,dir,"WarmupView-thermal-trends");
    d.transport=DECK_LINK_CDS; d.updated_ms=9100;
    d.oil_c=sample(24,9100,DECK_LINK_CDS); d.trans_c.valid=0;
    v.update(d,9100);
    assert(strcmp(P::label(v,0),"Car data (CDS)")==0);
    assert(P::asset(v,80)==59031 && P::asset(v,82)==59035);
    d.transport=DECK_LINK_MIXED; d.trans_c=sample(36,9100);
    v.update(d,9101);
    assert(strcmp(P::label(v,0),"Diagnostics + car data")==0 && P::asset(v,51)==59003);
    render(v,dir,"WarmupView-mixed");
    v.update(d,12600);
    assert(P::asset(v,51)==59005 && P::asset(v,80)==59036);
    for (unsigned i = 1; i <= 60; ++i) {
        const uint64_t t = 13000 + i * 2000;
        d.updated_ms = t;
        d.oil_c = sample(24 + i, t, DECK_LINK_CDS);
        d.coolant_c = sample(51 + i * .75, t);
        d.trans_c = sample(36 + i * .55, t);
        v.update(d, t);
    }
    render(v,dir,"WarmupView-cockpit");
    assert(!v.input(Input::Select,133000) && P::details(v));
    render(v,dir,"WarmupView-thermal-history");
    assert(P::bucket(v, 0, 131000, 2000));
    int low, high;
    P::thermalLimits(v, low, high);
    assert(low <= 77 && high >= 205 && high-low < 180);
    P::metric(v,true); P::thermalLimits(v,low,high);
    assert(low==20 && high==100);
    render(v,dir,"WarmupView-metric-history");
    v.input(Input::Options,133000);
    for(int i=0; i<17; ++i) v.input(Input::Up,133000);
    assert(P::inspecting(v) && P::offset(v)==17);
    render(v,dir,"WarmupView-inspect");
    v.input(Input::Select,133000);
    for(int i=0; i<17; ++i) v.input(Input::Down,133000);
    assert(P::anchor(v)==17 && !P::offset(v));
    render(v,dir,"WarmupView-pinned");
    v.input(Input::Options,133000);
    assert(!P::inspecting(v));
    assert(!v.input(Input::Select,133000) && P::thermalSummary(v));
    assert(P::capture(v,0).first_c == 24 && P::capture(v,0).peak_c == 84);
    assert(P::capture(v,1).first_c == 50 && P::capture(v,1).peak_c == 96);
    render(v,dir,"WarmupView-metric-summary");
    P::metric(v,false);
    render(v,dir,"WarmupView-session-summary");
    assert(!v.input(Input::Back,133000) && P::details(v) && !P::thermalSummary(v));
    d.updated_ms = 135000;
    d.oil_c = sample(85,135000,DECK_LINK_DIAG);
    v.update(d,135000);
    assert(P::bucket(v, 0, 131000, 2000));
    assert(P::bucket(v, 0, 135000, 2000) && !P::bucket(v, 0, 135000, 2000)->joins_previous);
    assert(P::bucket(v, 1, 131000, 2000));
    assert(P::capture(v,0).first_c == 20 && P::capture(v,0).peak_c == 85);
    d.oil_c = sample(70,137000,DECK_LINK_CDS);
    d.trans_c = sample(-48,137000);
    d.coolant_c = sample(170,137000);
    d.updated_ms = 137000;
    v.update(d,137000);
    assert(P::capture(v,0).first_c == 24 && P::capture(v,0).peak_c == 84);
    P::thermalLimits(v, low, high);
    assert(low <= -55 && high >= 338);
    d.coolant_c = sample(999,139000);
    d.oil_c.valid = 0;
    v.update(d,141000);
    assert(P::capture(v,1).peak_c == 170 && !P::bucket(v,1,139000,2000));
    assert(!v.input(Input::Select,141000) && P::thermalSummary(v));
    render(v,dir,"WarmupView-session-feed-lost");
    assert(!v.input(Input::Down,141000) && P::thermalSummary(v));
    assert(!v.input(Input::Up,141000) && P::details(v) && !P::thermalSummary(v));
    assert(!v.input(Input::Up,141000) && !P::details(v));
    assert(!v.input(Input::Select,141000) && P::details(v));
    v.update(d,270000);
    P::thermalLimits(v, low, high);
    assert(low == 0 && high == 240);
    assert(!v.input(Input::Back,270000) && v.input(Input::Back,270000));
    View outage(App::Warmup,"");
    DeckTelemetry x={};
    x.oil_c=sample(82,15000); outage.update(x,15000);
    x.oil_c.valid=0; x.oil_c.sampled_ms=15050; outage.update(x,15050);
    assert(P::bucket(outage,0,15000,2000)->latest==82);
    x.oil_c=sample(83,16000); outage.update(x,16000);
    assert(!P::bucket(outage,0,16000,2000)->joins_previous);
}

static void speed(View& v, DeckTelemetry& d, unsigned t, int kph) {
    d.updated_ms=t;
    d.speed_kph=sample(kph,t);
    d.speed_kph.valid=kph>=0;
    v.update(d,t);
}

#include "sprint_overlay.inc"

static DeckTelemetry diagnosticSpeed(DeckStore& store, unsigned t, unsigned char raw) {
    const unsigned char reply[] = {0x41, 0x0d, raw};
    double value = 0;
    const int valid = deck_decode(Q_SPEED, reply, sizeof reply, &value);
    deck_store_set(&store, DECK_LINK_DIAG, CH_SPEED, value, valid, t, 0);
    DeckTelemetry frame;
    assert(deck_store_drain(&store, &frame, 1) == 1);
    return frame;
}

static void sprintStorage(const char* dir) {
    char path[1024];
    assert(snprintf(path, sizeof path, "%s/SprintTimer.records", dir) < int(sizeof path));
    unsigned char original[1024];
    FILE* f = fopen(path, "rb");
    assert(f);
    const size_t size = fread(original, 1, sizeof original, f);
    assert(size > 40 && size < sizeof original && fclose(f) == 0);
    assert(savePersistentBytes(path, original, size - 1));
    View truncated(App::Sprint, dir);
    assert(!P::last(truncated) && !P::review(truncated).elapsed);
    original[30] ^= 1;
    assert(savePersistentBytes(path, original, size));
    View damaged(App::Sprint, dir);
    assert(!P::last(damaged) && !P::review(damaged).elapsed);

    unsigned char legacy[18] = {'L', 1};
    writeRecord(legacy + 2, 3301);
    writeRecord(legacy + 6, 4402);
    assert(savePersistentBytes(path, legacy, 10));
    View first_format(App::Sprint, dir);
    assert(P::last(first_format) == 4402 && !P::review(first_format).elapsed);
    legacy[1] = 2;
    writeRecord(legacy + 10, 4000);
    writeRecord(legacy + 14, 3301);
    assert(savePersistentBytes(path, legacy, sizeof legacy));
    View upgraded(App::Sprint, dir);
    assert(P::last(upgraded) == 4402 && !P::review(upgraded).elapsed);
    upgraded.input(Input::Down,1); upgraded.input(Input::Down,1);
    assert(P::comparison(upgraded));
    render(upgraded,dir,"SprintTimer-comparison");
    upgraded.input(Input::Back,1); upgraded.input(Input::Back,1);
    DeckTelemetry d = {};
    speed(upgraded, d, 100, 0); speed(upgraded, d, 200, 10);
    speed(upgraded, d, 350, 65); speed(upgraded, d, 520, 100);
    LaunchRecords times = {};
    SprintRunReview latest = {};
    SprintRunReview::load(path, times, latest);
    assert(times.last_ms == P::last(upgraded) && times.previous_ms == 4402 && times.third_ms == 4000);
    assert(latest.saved && latest.launch_offset > 0 && latest.elapsed == times.last_ms);

    // Make the data directory temporarily unavailable, then restore it and retry
    // with the controller. No competing, partially saved time or trace can appear.
    char retry_dir[1024];
    assert(snprintf(retry_dir, sizeof retry_dir, "%s/retry", dir) < int(sizeof retry_dir));
    View retry(App::Sprint, retry_dir);
    speed(retry, d, 100, 0); speed(retry, d, 200, 10);
    speed(retry, d, 350, 65); speed(retry, d, 520, 100);
    assert(P::review(retry).elapsed && !P::review(retry).saved && P::asset(retry,51)==kSprintStatus+8);
    retry.input(Input::Down, 520);
    retry.input(Input::Select, 520);
    assert(!P::review(retry).saved);
#ifdef _WIN32
    assert(_mkdir(retry_dir) == 0);
#else
    assert(mkdir(retry_dir, 0700) == 0);
#endif
    retry.input(Input::Select, 521);
    View restored(App::Sprint, retry_dir);
    assert(P::review(retry).saved && P::review(restored).saved &&
           P::review(restored).elapsed == P::review(retry).elapsed);
}

static void sprintDeadline(const char* dir) {
    // The final increase can refine the start before the provisional launch time.
    // A run beyond the deadline must leave the previous, loadable record intact.
    View late(App::Sprint, dir);
    DeckTelemetry d = {};
    const unsigned previous = P::last(late);
    assert(previous);
    speed(late,d,1000,0);
    speed(late,d,1100,1);
    for (unsigned t=1500; t<60990; t+=500) speed(late,d,t,1);
    speed(late,d,60990,1);
    speed(late,d,61050,100);
    assert(P::timer(late).state == LT_ABORTED && P::last(late) == previous);
    View in_time(App::Sprint, dir);
    assert(P::last(in_time) == previous);

    // Conversely the last speed sample can arrive after the limit while the
    // interpolated 60 mph crossing remains inside it.
    speed(in_time,d,1000,0);
    speed(in_time,d,1100,5);
    speed(in_time,d,1200,10);
    for (unsigned t=1600; t<60975; t+=500)
        speed(in_time,d,t,t < 22000 ? 10 + int((t - 1200) / 250) : 96);
    speed(in_time,d,60975,96);
    speed(in_time,d,61010,99);
    assert(P::timer(in_time).state == LT_DONE && P::last(in_time) == 59981);
    View reopened(App::Sprint, dir);
    assert(P::review(reopened).saved && P::review(reopened).elapsed == 59981);
}

static void sprint(const char* dir) {
    sprintOverlayTests(dir);
    // A legal run near one minute can span more than 61.25 s of raw samples
    // when both start and finish fall between widely spaced observations.
    {
        char edge_dir[620];
        snprintf(edge_dir, sizeof edge_dir, "%s/long-trace", dir);
#ifdef _WIN32
        assert(_mkdir(edge_dir) == 0);
#else
        assert(mkdir(edge_dir, 0700) == 0);
#endif
        View long_run(App::Sprint, edge_dir);
        DeckTelemetry edge = {};
        speed(long_run,edge,1000,0);
        speed(long_run,edge,1740,1);
        speed(long_run,edge,1800,7);
        for (unsigned t = 2300; t < 61550; t += 500) speed(long_run,edge,t,96);
        speed(long_run,edge,61550,96);
        speed(long_run,edge,62280,130);
        View recovered(App::Sprint, edge_dir);
        assert(P::review(recovered).elapsed == 59832 && P::review(recovered).trace.duration == 61280);
    }
    View handoff(App::Sprint,"");
    DeckTelemetry switched = {};
    switched.speed_kph = sample(30, 1200);
    handoff.update(switched, 1200);
    switched.speed_kph = sample(0, 1050, DECK_LINK_CDS);
    handoff.update(switched, 1450);
    assert(P::timer(handoff).state == LT_IDLE);
    for (unsigned i = 0; i < 3; ++i) {
        switched.speed_kph = sample(55 + i * 25, 1500 + i * 100, DECK_LINK_CDS);
        handoff.update(switched, 1500 + i * 100);
    }
    assert(P::last(handoff) == 0);
    handoff.input(Input::Down, 1700);
    assert(handoff.draw(pixels + 1));
    handoff.update(switched, 3000);
    assert(!handoff.draw(pixels + 1)); // An unchanged run review needs no texture upload.
    View v(App::Sprint,dir);
    DeckTelemetry d={};
    d.transport=DECK_LINK_DIAG;
    v.update(d,10);
    assert(P::asset(v,51)==kSprintStatus);
    speed(v,d,100,0);
    assert(P::timer(v).state==LT_ARMED && P::asset(v,51)==kSprintStatus+2);
    render(v,dir,"SprintTimer-parked");
    v.update(d,850);
    assert(P::asset(v,51)==kSprintStatus+7 && P::timer(v).state==LT_IDLE);
    speed(v,d,900,24);
    assert(P::timer(v).state==LT_IDLE);
    DeckStore store = {};
    v.update(diagnosticSpeed(store, 1000, 0), 1000);
    v.update(diagnosticSpeed(store, 1100, 10), 1100);
    assert(P::timer(v).state==LT_RUNNING);
    DeckTelemetry unavailable = diagnosticSpeed(store, 1150, 0xff);
    assert(!unavailable.speed_kph.valid);
    v.update(unavailable, 1150);
    assert(P::timer(v).state==LT_ABORTED && P::asset(v,51)==kSprintStatus);
    DeckTelemetry recovered = diagnosticSpeed(store, 1175, 0xfe);
    assert(recovered.speed_kph.valid && recovered.speed_kph.value == 254);
    v.update(recovered, 1175);
    assert(P::timer(v).state==LT_ABORTED && P::last(v)==0);
    speed(v,d,1200,0); speed(v,d,1300,8);
    assert(P::timer(v).state==LT_RUNNING);
    d.discontinuity=1; speed(v,d,1400,18);
    assert(P::timer(v).state==LT_IDLE && P::last(v)==0);
    d.discontinuity=0;
    speed(v,d,1600,0); speed(v,d,1700,5); speed(v,d,1800,10);
    speed(v,d,2050,35); speed(v,d,2300,60); speed(v,d,2550,85); speed(v,d,2750,105);
    assert(P::timer(v).state==LT_DONE && P::last(v)==1065);
    render(v,dir,"SprintTimer-cockpit");
    assert(P::timer(v).split30_ms==582 && P::asset(v,51)==kSprintStatus+5);
    assert(P::asset(v,kSprintTraceModel)>kSprintTrace);
    assert(P::asset(v,52)==kSprintProgress+kSprintProgressSteps);
    View reopened(App::Sprint,dir); reopened.update(d,2800);
    assert(P::last(reopened)==1065 && P::asset(reopened,79)==kSprintSmall+6);
    assert(P::review(v).elapsed == 1065 && P::review(v).split == 582 && P::review(v).gap == 250);
    assert(P::review(v).trace.duration == 1150);
    assert(P::review(reopened).saved && P::review(reopened).elapsed == P::review(v).elapsed &&
           P::review(reopened).split == 582 && P::review(reopened).gap == 250 &&
           P::review(reopened).peak == 105 && P::review(reopened).source == DECK_LINK_DIAG &&
           P::review(reopened).best && P::review(reopened).trace.duration == 1150);
    for (unsigned i = 0; i < SprintRunTrace::Capacity; ++i) {
        assert(P::review(reopened).trace.samples[i].milliseconds == P::review(v).trace.samples[i].milliseconds);
        assert(P::review(reopened).trace.samples[i].kph == P::review(v).trace.samples[i].kph);
    }
    assert(!v.input(Input::Down, 2800) && P::details(v));
    assert(!reopened.input(Input::Down, 2800) && P::details(reopened));
    render(reopened,dir,"SprintTimer-run-review");
    assert(!reopened.input(Input::Select,2800) && P::comparison(reopened));
    render(reopened,dir,"SprintTimer-first-run");
    assert(!reopened.input(Input::Back,2800) && !P::comparison(reopened) && P::details(reopened));
    render(v,dir,"SprintTimer-completed-review");
    v.update(d, 3650);
    assert(P::review(v).elapsed == 1065 && P::timer(v).state == LT_DONE);
    speed(v,d,3700,0);
    speed(v,d,3780,8);
    assert(P::timer(v).state==LT_RUNNING && P::review(v).elapsed==1065);
    assert(!v.input(Input::Back,3780) && v.input(Input::Back,3780));

    // On a plateau below 60 mph, the crossing must follow the *last* sample
    // below 60, including repeated samples. The first step already crossed 30.
    View plateau(App::Sprint, "");
    speed(plateau,d,4000,0); speed(plateau,d,4500,50); speed(plateau,d,4700,70);
    speed(plateau,d,4800,90); speed(plateau,d,5100,90); speed(plateau,d,5200,100);
    assert(P::timer(plateau).start_ms == 4000 && P::review(plateau).split == 482);
    assert(P::review(plateau).elapsed == 1165 && P::review(plateau).gap == 500);
    assert(!P::review(plateau).saved);
    sprintStorage(dir);
    sprintDeadline(dir);
}

static void shift(const char* dir) {
    View v(App::Shift,dir);
    DeckTelemetry d={};
    d.rpm=sample(6000,1000); d.speed_kph=sample(0,1000);
    d.updated_ms=1000; d.transport=DECK_LINK_DIAG;
    v.update(d,1000);
    assert(strcmp(P::label(v,1),"Off")==0 && P::asset(v,51)==61610);
    assert(!v.input(Input::Select,1000) && P::menu(v));
    assert(!v.input(Input::Back,1000) && !P::menu(v));
    assert(!v.input(Input::Select,1000) && P::menu(v));
    v.input(Input::Down,1000); v.input(Input::Down,1000); v.input(Input::Select,1000);
    assert(!P::menu(v) && strcmp(P::label(v,1),"6,000 RPM")==0 && P::asset(v,51)==61618);
    render(v,dir,"ShiftView-target");
    v.input(Input::Select,1000);
    render(v,dir,"ShiftView-options");
    for(unsigned i=0;i<5;++i) v.input(Input::Down,1000);
    v.input(Input::Select,1000);
    render(v,dir,"ShiftView-reset-confirmation");
    v.input(Input::Select,1000);
    assert(!P::menu(v) && strcmp(P::label(v,3),"6,000 RPM")==0);
    v.input(Input::Select,1000);
    for(unsigned i=0;i<5;++i) v.input(Input::Down,1000);
    v.input(Input::Select,1000); v.input(Input::Down,1000); v.input(Input::Select,1000);
    assert(strcmp(P::label(v,3),"--")==0);
    v.update(d,1001);
    assert(strcmp(P::label(v,3),"--")==0);  // same sample cannot restore the old high
    View reopened(App::Shift,dir); reopened.update(d,1750);
    assert(strcmp(P::label(reopened,1),"6,000 RPM")==0 && P::asset(reopened,51)==61610);
    assert(strcmp(P::label(reopened,0),"Telemetry stale")==0);
    reopened.input(Input::Select,1750); reopened.input(Input::Up,1750);
    reopened.input(Input::Select,1750);
    View changed(App::Shift,dir); changed.update(d,1850);
    assert(strcmp(P::label(changed,1),"5,800 RPM")==0);
    View no_storage(App::Shift,""); no_storage.update(d,1900);
    no_storage.input(Input::Select,1900); no_storage.input(Input::Down,1900);
    no_storage.input(Input::Select,1900);
    assert(strcmp(P::label(no_storage,1),"Off")==0 && P::menu(no_storage) && P::shiftSaveFailed(no_storage));
    no_storage.input(Input::Select,1900);
    assert(P::shiftSaveFailed(no_storage));
    no_storage.input(Input::Back,1900);
    assert(!P::menu(no_storage) && !P::shiftSaveFailed(no_storage));
    for (unsigned i = 1; i <= 60; ++i) {
        const uint64_t t = 1900 + i * 500;
        d.updated_ms = t;
        d.rpm = sample(3100 + (i * 203) % 3200, t);
        d.speed_kph = sample(80, t, DECK_LINK_CDS);
        v.update(d, t);
    }
    render(v,dir,"ShiftView-cockpit");
    assert(!v.input(Input::Down, 31900) && P::details(v));
    render(v,dir,"ShiftView-rpm-trace");
    v.input(Input::Options,31900); v.input(Input::Up,31900);
    assert(P::inspecting(v));
    render(v,dir,"ShiftView-inspect");
    v.input(Input::Select,31900);
    v.input(Input::Down,31900);
    assert(P::anchor(v)==1 && !P::offset(v));
    render(v,dir,"ShiftView-pinned");
    v.input(Input::Back,31900);
    assert(!P::inspecting(v) && P::anchor(v)==-1);
    assert(!v.input(Input::Select, 31900) && P::menu(v));
    assert(!v.input(Input::Back, 31900) && P::details(v));
    assert(!v.input(Input::Back, 31900) && v.input(Input::Back, 31900));

    // Open the custom editor from the active preset (6000). Back discards edits.
    v.input(Input::Select,31900);
    for(unsigned i=0;i<4;++i) v.input(Input::Down,31900);
    v.input(Input::Select,31900);
    assert(P::editRpm(v)==6000);
    v.input(Input::Down,31900); v.input(Input::Back,31900);
    assert(P::menu(v) && strcmp(P::label(v,1),"6,000 RPM")==0);
    v.input(Input::Select,31900);
    assert(P::editRpm(v)==6000);
    for(unsigned i=0;i<3;++i) v.input(Input::Down,31900);
    render(v,dir,"ShiftView-custom-target");
    v.input(Input::Select,31900);
    assert(!P::menu(v) && strcmp(P::label(v,1),"6,150 RPM")==0);
    View custom(App::Shift, dir);
    d.rpm = sample(4950,32000); d.updated_ms=32000;
    custom.update(d,32000);
    assert(strcmp(P::label(custom,1),"6,150 RPM")==0 && P::asset(custom,51)==61611);
    d.rpm = sample(6150,32040); custom.update(d,32040);
    assert(strcmp(P::label(custom,2),"At shift point")==0 && P::asset(custom,51)==61618);
    d.rpm = sample(6290,32080); custom.update(d,32080);
    assert(strcmp(P::label(custom,2),"140 RPM above target")==0);
    custom.update(d,32830);
    assert(strcmp(P::label(custom,2),"RPM unavailable")==0 && P::asset(custom,51)==61610);
    assert(strcmp(P::label(custom,3),"6,290 RPM")==0);
    custom.input(Input::Select,32830); custom.input(Input::Select,32830);
    assert(P::editRpm(custom)==6150); // restored custom setting focuses its editor
    for (unsigned i=0;i<150;++i) custom.input(Input::Up,32830);
    assert(P::editRpm(custom)==1000);
    const unsigned low = ShiftViewState::customSetting(1000);
    assert(ShiftViewState::stage(0,low)==0 && ShiftViewState::stage(749,low)==0);
    assert(ShiftViewState::stage(750,low)==1 && ShiftViewState::stage(1000,low)==8);
    for (unsigned i=0;i<150;++i) custom.input(Input::Down,32830);
    assert(P::editRpm(custom)==8000);
    custom.input(Input::Select,32830);
    View upper(App::Shift, dir); upper.update(d,32830);
    assert(strcmp(P::label(upper,1),"8,000 RPM")==0);
    d.rpm = sample(20000,32900); upper.update(d,32900);
    assert(strcmp(P::label(upper,2),"RPM unavailable")==0 && !P::bucket(upper,0,32900,500));
    d.rpm = sample(9000,33000); upper.update(d,33000);
    render(upper,dir,"ShiftView-dial-expanded");
    assert(!upper.input(Input::Down,33000) && P::details(upper));
    render(upper,dir,"ShiftView-extended-scale");
    // A 9000-RPM sample expands the axis. The 8000 target sits 17 pixels below its top.
    assert(pixels[1 + (184 + 17) * View::Width + 152] == 0xff6ecaefu);
    // An original 4-byte preference still loads. An invalid new index falls back to off.
    char path[512];
    assert(snprintf(path,sizeof path,"%s/ShiftView.prefs",dir) < int(sizeof path));
    unsigned char prefs[] = {'G',1,4,0};
    assert(savePersistentBytes(path,prefs,sizeof prefs));
    View legacy(App::Shift,dir); legacy.update(d,33000);
    assert(strcmp(P::label(legacy,1),"6,500 RPM")==0);
    prefs[2]=255;
    assert(savePersistentBytes(path,prefs,sizeof prefs));
    View invalid(App::Shift,dir); invalid.update(d,33000);
    assert(strcmp(P::label(invalid,1),"Off")==0);
    chooseLayout(invalid,1,33000);
    View metricShift(App::Shift,dir);
    assert(P::layout(metricShift)==1);
    metricShift.update(d,33000);
    assert(strcmp(P::label(metricShift,1),"Off")==0);
}

int main(int argc,char** argv) {
    assert(argc==3);
    const int index=atoi(argv[1]);
    void (*tests[4])(const char*)={drive,sprint,warm,shift};
    assert(index>=0 && index<4);
    tests[index](argv[2]);
    puts("passed native view, controller, validity and framebuffer checks");
}
