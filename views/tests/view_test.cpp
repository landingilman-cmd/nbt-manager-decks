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

namespace decks {
struct ViewProbe {
    static const char* label(const View& view, unsigned i) { return view.labels_[i]; }
    static unsigned asset(const View& view, unsigned i) { return view.images_[i]; }
    static const launch_timer& timer(const View& view) { return view.timer_; }
    static bool details(const View& view) { return view.details_; }
    static const View::RunReview& review(const View& view) { return view.review_; }
    static const View::History::Bucket* bucket(const View& view, unsigned channel, uint64_t time,
                                                unsigned interval) { return view.history_[channel].at(time, interval); }
    static bool menu(const View& view) { return view.options_; }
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
    assert(P::bucket(v, 0, 21300, 500) && !P::bucket(v, 0, 21300, 500)->joins_previous);
    assert(!v.input(Input::Down, 30300) && P::details(v));
    render(v,dir,"DriveView-live-traces");
    assert(!v.input(Input::Select, 30300) && strcmp(P::label(v,1),"--")==0);
    v.update(d,30320);
    assert(strcmp(P::label(v,1),"--")==0);
    d.boost_psi = sample(5.5, 30400);
    d.updated_ms = 30400;
    v.update(d,30400);
    assert(strcmp(P::label(v,1),"5.5")==0);
    assert(!v.input(Input::Back, 30400) && !P::details(v));
    v.update(d,34500);
    assert(strcmp(P::label(v,3),"Vehicle telemetry stale")==0);
    assert(v.input(Input::Back,34500));
}

static void warm(const char* dir) {
    View v(App::Warmup,dir);
    DeckTelemetry d={};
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
    assert(P::asset(v,51)==59005 && P::asset(v,80)==59030);
    for (unsigned i = 1; i <= 60; ++i) {
        const uint64_t t = 13000 + i * 2000;
        d.updated_ms = t;
        d.oil_c = sample(24 + i, t, DECK_LINK_CDS);
        d.coolant_c = sample(51 + i * .75, t);
        d.trans_c = sample(36 + i * .55, t);
        v.update(d, t);
    }
    assert(!v.input(Input::Select,133000) && P::details(v));
    render(v,dir,"WarmupView-thermal-history");
    assert(P::bucket(v, 0, 131000, 2000));
    d.updated_ms = 135000;
    d.oil_c = sample(85,135000,DECK_LINK_DIAG);
    v.update(d,135000);
    assert(!P::bucket(v, 0, 131000, 2000));
    assert(P::bucket(v, 1, 131000, 2000));
    assert(!v.input(Input::Back,135000) && v.input(Input::Back,135000));
}

static void speed(View& v, DeckTelemetry& d, unsigned t, int kph) {
    d.updated_ms=t;
    d.speed_kph=sample(kph,t);
    d.speed_kph.valid=kph>=0;
    v.update(d,t);
}

static DeckTelemetry diagnosticSpeed(DeckStore& store, unsigned t, unsigned char raw) {
    const unsigned char reply[] = {0x41, 0x0d, raw};
    double value = 0;
    const int valid = deck_decode(Q_SPEED, reply, sizeof reply, &value);
    deck_store_set(&store, DECK_LINK_DIAG, CH_SPEED, value, valid, t, 0);
    DeckTelemetry frame;
    assert(deck_store_drain(&store, &frame, 1) == 1);
    return frame;
}

static void sprint(const char* dir) {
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
    assert(P::timer(v).split30_ms==582 && P::asset(v,51)==kSprintStatus+5);
    assert(P::asset(v,kSprintTraceModel)>kSprintTrace);
    assert(P::asset(v,52)==kSprintProgress+kSprintProgressSteps);
    View reopened(App::Sprint,dir); reopened.update(d,2800);
    assert(P::last(reopened)==1065 && P::asset(reopened,79)==kSprintSmall+6);
    assert(P::review(v).elapsed == 1065 && P::review(v).split == 582 && P::review(v).gap == 250);
    assert(P::review(v).trace.duration == 1150);
    assert(!v.input(Input::Down, 2800) && P::details(v));
    render(v,dir,"SprintTimer-run-review");
    v.update(d, 3650);
    assert(P::review(v).elapsed == 1065 && P::timer(v).state == LT_DONE);
    speed(v,d,3700,0);
    speed(v,d,3780,8);
    assert(P::timer(v).state==LT_RUNNING && P::review(v).elapsed==1065);
    assert(!v.input(Input::Back,3780) && v.input(Input::Back,3780));
}

static void shift(const char* dir) {
    View v(App::Shift,dir);
    DeckTelemetry d={};
    d.rpm=sample(6000,1000); d.speed_kph=sample(0,1000);
    d.updated_ms=1000; d.transport=DECK_LINK_DIAG;
    v.update(d,1000);
    assert(strcmp(P::label(v,1),"Off")==0 && P::asset(v,51)==61610);
    assert(!v.input(Input::Options,1000) && P::menu(v));
    assert(!v.input(Input::Back,1000) && !P::menu(v));
    assert(!v.input(Input::Select,1000) && P::menu(v));
    v.input(Input::Down,1000); v.input(Input::Down,1000); v.input(Input::Select,1000);
    assert(!P::menu(v) && strcmp(P::label(v,1),"6,000 RPM")==0 && P::asset(v,51)==61618);
    render(v,dir,"ShiftView-target");
    v.input(Input::Options,1000);
    render(v,dir,"ShiftView-options");
    for(unsigned i=0;i<5;++i) v.input(Input::Down,1000);
    v.input(Input::Select,1000);
    assert(strcmp(P::label(v,3),"--")==0);
    View reopened(App::Shift,dir); reopened.update(d,1750);
    assert(strcmp(P::label(reopened,1),"6,000 RPM")==0 && P::asset(reopened,51)==61610);
    assert(strcmp(P::label(reopened,0),"Telemetry stale")==0);
    reopened.input(Input::Options,1750); reopened.input(Input::Up,1750);
    reopened.input(Input::Select,1750);
    View changed(App::Shift,dir); changed.update(d,1850);
    assert(strcmp(P::label(changed,1),"5,800 RPM")==0);
    View no_storage(App::Shift,""); no_storage.update(d,1900);
    no_storage.input(Input::Select,1900); no_storage.input(Input::Down,1900);
    no_storage.input(Input::Select,1900);
    assert(strcmp(P::label(no_storage,1),"Off")==0 && strstr(P::label(no_storage,0),"could not be saved"));
    for (unsigned i = 1; i <= 60; ++i) {
        const uint64_t t = 1900 + i * 500;
        d.updated_ms = t;
        d.rpm = sample(3100 + (i * 203) % 3200, t);
        d.speed_kph = sample(80, t, DECK_LINK_CDS);
        v.update(d, t);
    }
    assert(!v.input(Input::Up, 31900) && P::details(v));
    render(v,dir,"ShiftView-rpm-trace");
    assert(!v.input(Input::Select, 31900) && P::menu(v));
    assert(!v.input(Input::Back, 31900) && P::details(v));
    assert(!v.input(Input::Back, 31900) && v.input(Input::Back, 31900));
}

int main(int argc,char** argv) {
    assert(argc==3);
    const int index=atoi(argv[1]);
    void (*tests[4])(const char*)={drive,sprint,warm,shift};
    assert(index>=0 && index<4);
    tests[index](argv[2]);
    puts("passed native view, controller, validity and framebuffer checks");
}
