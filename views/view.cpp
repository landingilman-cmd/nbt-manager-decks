#include "view.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef DECK_SIMULATOR
extern const unsigned char* deck_art_data;
extern unsigned deck_art_size;
#else
extern const unsigned char deck_art_data[];
extern const unsigned deck_art_size;
#endif

namespace {
using decks::View;
const unsigned FontBase = 62000;
static const char SprintGlyphs[] = "0123456789. -+";
static const char ShiftGlyphs[] = "0123456789- ";
enum SprintStatus { Waiting, Standstill, Armed, Measuring, Done, Best, Aborted, Stale, Unsaved };

unsigned u16(const unsigned char* p) { return p[0] | (unsigned(p[1]) << 8); }
unsigned u32(const unsigned char* p) { return u16(p) | (u16(p+2) << 16); }

struct Sprite {
    unsigned w, h;
    const unsigned char* data;
};

Sprite sprite(unsigned id) {
    unsigned lo = 0, hi = u16(deck_art_data+2);
    const unsigned char* index = deck_art_data + 4 + 12*u16(deck_art_data);
    while (lo < hi) {
        const unsigned mid = lo + (hi-lo)/2;
        const unsigned char* item = index + mid*10;
        const unsigned value = u16(item);
        if (value == id) return {u16(item+2), u16(item+4), deck_art_data + u32(item+6)};
        if (value < id) lo = mid+1;
        else hi = mid;
    }
    return {0, 0, 0};
}

inline uint32_t over(uint32_t dst, uint32_t src) {
    const unsigned alpha = src >> 24;
    if (alpha == 255u) return src;
    const unsigned inv = 255u-alpha;
    const unsigned red = ((src & 255u)*alpha + (dst & 255u)*inv + 127u) / 255u;
    const unsigned green = (((src >> 8)&255u)*alpha + ((dst>>8)&255u)*inv +127u)/255u;
    const unsigned blue = (((src >> 16)&255u)*alpha + ((dst>>16)&255u)*inv +127u)/255u;
    return 0xff000000u | red | (green << 8) | (blue << 16);
}

// Each bank is generated with validated on-screen rectangles. Clip a whole sprite
// at the panel boundary rather than overrunning a supplied buffer on a bad layout.
void blit(uint32_t* out, int x, int y, Sprite s, uint32_t tint = 0) {
    if (!s.data || x < 0 || y < 0 || unsigned(x) + s.w > View::Width ||
        unsigned(y) + s.h > View::Height) return;
    const unsigned char* p = s.data;
    for (unsigned row=0; row<s.h; ++row) {
        uint32_t* dest = out + (y+row)*View::Width + x;
        unsigned left = s.w;
        while (left) {
            const unsigned token = u16(p);
            p += 2;
            const unsigned count = token & 0x3fffu;
            if (!count || count > left) return;
            if (token >> 14 == 1) {
                const uint32_t color = tint ? (u32(p) & 0xff000000u) | (tint & 0xffffffu) : u32(p);
                p += 4;
                if (color >> 24 == 255u) {
                    for (unsigned i=0; i<count; ++i) dest[i] = color;
                } else {
                    for (unsigned i=0; i<count; ++i) dest[i] = over(dest[i],color);
                }
            } else if (token >> 14 == 2) {
                for (unsigned i=0; i<count; ++i, p+=4)
                    dest[i] = over(dest[i],tint ? (u32(p) & 0xff000000u) | (tint & 0xffffffu) : u32(p));
            }
            dest += count;
            left -= count;
        }
    }
}

void fill(uint32_t* out, int x, int y, int w, int h, uint32_t color) {
    for (int r=0; r<h; ++r) {
        uint32_t* dest = out+(y+r)*View::Width+x;
        for (int c=0;c<w;++c) dest[c] = color;
    }
}

void line(uint32_t* out, int x, int y, int width, int height, const char* text, unsigned font, uint32_t tint = 0) {
    // Select the largest of the font strikes that fits the whole label.
    for (;font>0;--font) {
        int total = 0;
        for (const char* it=text;*it;++it)
            if (*it >= 32 && *it < 127) total += sprite(FontBase+100*font+*it-32).w;
        if (total <= width) break;
    }
    const int end = x+width;
    while (*text) {
        const unsigned c = static_cast<unsigned char>(*text++);
        if (c < 32 || c > 126) continue;
        Sprite s = sprite(FontBase+100*font+c-32);
        if (x+int(s.w)>end) break;
        blit(out,x,y+(height-int(s.h))/2,s,tint);
        x += int(s.w);
    }
}

bool available(const DeckReading& value, uint64_t now, unsigned age) {
    return value.sampled_ms && isfinite(value.value) && deck_reading_fresh(&value, now, age);
}

DeckReading thermalReading(DeckReading reading) {
    // Bounds cover the accepted temperature formats in the telemetry decoders.
    if (!(reading.value >= -48 && reading.value <= 215)) reading.valid = 0;
    return reading;
}

const char* sourceName(int source) {
    switch (source) {
        case DECK_LINK_DIAG: return "Diag";
        case DECK_LINK_MIXED: return "Diag + CDS";
        case DECK_LINK_MOST: return "MOST";
        case DECK_LINK_CDS: return "CDS";
        default: return "";
    }
}

constexpr uint32_t Background = 0xff110e0bu;
constexpr uint32_t Card = 0xff211912u;
constexpr uint32_t Grid = 0xff433b2eu;
constexpr uint32_t Cyan = 0xfff4cc66u;
constexpr uint32_t Gold = 0xff6ecaefu;
constexpr uint32_t Violet = 0xfff7a3c2u;

void traceLine(uint32_t* out, int x0, int y0, int x1, int y1, uint32_t color) {
    // History is laid out left to right. All vertices are inside the plot.
    if (x1 == x0) {
        const int top = y0 < y1 ? y0 : y1;
        const int bottom = y0 > y1 ? y0 : y1;
        fill(out, x0, top, 2, bottom - top + 1, color);
        return;
    }
    int previous = y0;
    for (int x = x0; x <= x1; ++x) {
        const int next = y0 + (y1 - y0) * (x - x0) / (x1 - x0);
        const int top = previous < next ? previous : next;
        const int bottom = previous > next ? previous : next;
        fill(out, x, top, 2, bottom - top + 1, color);
        previous = next;
    }
}

void card(uint32_t* out, int x, int y, int w, int h, uint32_t accent) {
    fill(out, x, y, w, h, Card);
    fill(out, x, y, w, 3, accent);
}

void readingStatus(char* text, size_t size, const DeckReading& reading, uint64_t now,
                   unsigned age, double multiplier, double offset, const char* unit) {
    if (available(reading, now, age)) {
        const char* source = sourceName(reading.source);
        snprintf(text, size, "%.1f %s  |  %s",
                 reading.value * multiplier + offset, unit, *source ? source : "Source unknown");
    } else if (reading.valid && reading.sampled_ms && reading.sampled_ms <= now &&
               now - reading.sampled_ms >= age) {
        snprintf(text, size, "Stale reading");
    } else {
        snprintf(text, size, "Reading unavailable");
    }
}

void formatRpm(char* out, size_t n, unsigned rpm, const char* suffix) {
    if (rpm >=1000u) snprintf(out,n,"%u,%03u%s",rpm/1000u,rpm%1000u,suffix);
    else snprintf(out,n,"%u%s",rpm,suffix);
}
}

namespace decks {

View::View(App app, const char* dir)
    : app_(app), last_(), now_(0), opened_(0), last_speed_ms_(0), selected_(0), cursor_(0),
      opened_set_(false), options_(false), dirty_(true), save_failed_(false), best_(false),
      saved_(true), images_(), labels_(), path_(), records_(), run_trace_(), review_(), sprint_gap_(0),
      confirm_peak_reset_(false), peak_(), reset_through_(0) {
    lt_init(&timer_);
    if (dir && *dir) {
        const char* const files[] = {"DriveView", "SprintTimer", "WarmupView", "ShiftView"};
        const int n = snprintf(display_path_, sizeof display_path_, "%s/%s.display",
                               dir, files[static_cast<unsigned>(app_)]);
        if (n < 0 || static_cast<size_t>(n) >= sizeof display_path_) display_path_[0] = 0;
        bool reserved = false;
        if (*display_path_) loadGaugePreferences(display_path_, 7, layout_, reserved);
        if (app_ != App::Drive && (layout_ == BoostUS || layout_ == BoostMetric)) layout_ = CockpitUS;
    }
    if (dir && *dir && (app==App::Shift || app==App::Sprint)) {
        const char* leaf=app==App::Shift ? "ShiftView.prefs" : "SprintTimer.records";
        const int size=snprintf(path_,sizeof path_,"%s/%s",dir,leaf);
        if (size<0 || static_cast<size_t>(size)>=sizeof path_) path_[0]=0;
    }
    if (path_[0] && app==App::Shift) {
        bool unused=false;
        loadGaugePreferences(path_,ShiftViewState::SettingCount,selected_,unused);
    } else if (path_[0] && app==App::Sprint) {
        RunReview::load(path_, records_, review_, &best_run_);
    }
    const unsigned count=u16(deck_art_data);
    for (unsigned i=0;i<count;++i) {
        const unsigned char* item=deck_art_data+4+12*i;
        if (u16(item)<ModelCount) images_[u16(item)] = u16(item+2);
    }
}

void View::image(unsigned model,unsigned asset) {
    if (model<ModelCount && images_[model]!=asset) {
        images_[model]=asset;
        if (page_ == Page::Overview && !display_menu_) dirty_ = true;
    }
}

void View::label(unsigned slot,const char* value) {
    if (slot<4 && strcmp(labels_[slot],value)) {
        snprintf(labels_[slot],sizeof labels_[slot],"%s",value);
        if (page_ == Page::Overview && !display_menu_) dirty_ = true;
    }
}

void View::glyphs(unsigned model,unsigned base,unsigned slots,const char* alphabet,
                  const char* value,unsigned blank,bool center) {
    const size_t len=strlen(value);
    const bool fits=len<=slots && strspn(value,alphabet)==len;
    const unsigned pad=fits ? (slots-static_cast<unsigned>(len))/(center?2u:1u) : slots;
    for (unsigned i=0;i<slots;++i) {
        unsigned id=blank;
        if (i>=pad && i-pad<len) id=base+static_cast<unsigned>(strchr(alphabet,value[i-pad])-alphabet);
        image(model+i,id);
    }
}

void View::update(const DeckTelemetry& data,uint64_t now_ms) {
    if (!opened_set_) { opened_=now_ms; opened_set_=true; }
    if (now_ms<now_) return;
    const bool gap = data.discontinuity &&
        (!last_.discontinuity || last_.updated_ms != data.updated_ms);
    if (gap) {
        for (History& series : history_) series.valid = false;
    }
    if (app_ == App::Sprint && (gap || last_.speed_kph.source != data.speed_kph.source)) {
        clearRun();
        // A fallback source can expose a cached standstill older than the last
        // observed moving sample. Only newer samples can arm the next attempt.
    }
    if (app_ == App::Warmup) {
        if (gap || last_.oil_c.source != data.oil_c.source) trends_[0].reset();
        if (gap || last_.coolant_c.source != data.coolant_c.source) trends_[1].reset();
        if (gap || last_.trans_c.source != data.trans_c.source) trends_[2].reset();
    }
    if (!display_menu_ && app_ == App::Sprint && page_ == Page::Overview &&
        (last_.speed_kph.source != data.speed_kph.source ||
         available(last_.speed_kph, now_, DRIVE_STALE_MS) !=
             available(data.speed_kph, now_ms, DRIVE_STALE_MS))) dirty_ = true;
    // The new overview shows additional fields and units. A time tick by
    // itself should not force a full texture upload on a stationary car.
    if (layout_ != Classic && page_ == Page::Overview && !display_menu_) {
        const auto changed = [&](const DeckReading& a, const DeckReading& b, unsigned age) {
            const bool visible = available(b, now_ms, age);
            return visible != available(a, now_, age) ||
                   (visible && (a.value != b.value || a.source != b.source));
        };
        if ((app_ != App::Warmup && changed(last_.speed_kph, data.speed_kph, DRIVE_STALE_MS)) ||
            (app_ == App::Drive && (changed(last_.boost_psi,data.boost_psi,2500) ||
                                    changed(last_.oil_c,data.oil_c,BD_TEMP_STALE_MS))) ||
            (app_ == App::Warmup && (changed(last_.oil_c,data.oil_c,BD_TEMP_STALE_MS) ||
                                     changed(last_.coolant_c,data.coolant_c,BD_TEMP_STALE_MS) ||
                                     changed(last_.trans_c,data.trans_c,BD_TEMP_STALE_MS)))) dirty_ = true;
    }
    last_=data;
    if (app_ == App::Shift) {
        // The chart, the lights and the session high must accept the same sample.
        last_.rpm.valid = last_.rpm.valid && last_.rpm.value >= 0 && last_.rpm.value <= ShiftViewMaxRpm;
        last_.speed_kph.valid = last_.speed_kph.valid && last_.speed_kph.value >= 0 &&
                                last_.speed_kph.value <= ShiftViewMaxKph;
    }
    const unsigned redraw_interval = (app_ == App::Drive && page_ == Page::Summary) ? 1000 : 200;
    const bool clock_step = now_ms / redraw_interval != now_ / redraw_interval;
    // Advance the cockpit plots once per bin, including when the feed drops.
    const unsigned step = app_ == App::Warmup ? 2000 : 500;
    if (layout_ >= CockpitUS && app_ != App::Sprint && !display_menu_ &&
        page_ == Page::Overview && now_ / step != now_ms / step) dirty_ = true;
    now_=now_ms;
    updateDetails();
    if (!inspecting_ && page_ != Page::Overview && app_ != App::Sprint && clock_step) dirty_ = true;
    switch (app_) {
        case App::Drive: drive(); break;
        case App::Sprint: sprint(); break;
        case App::Warmup: warmup(); break;
        case App::Shift: shift(); break;
    }
}

void View::drive() {
    const DeckReading* signals[] = {&last_.rpm, &last_.speed_kph, &last_.boost_psi, &last_.oil_c};
    const unsigned ages[] = {750, 750, 2500, 3500};
    const char* const names[] = {"RPM", "Speed", "Boost", "Oil temperature"};
    bool ok[4];
    unsigned count = 0, missing = 0;
    for (unsigned i = 0; i < 4; ++i) {
        ok[i] = available(*signals[i], now_, ages[i]);
        if (ok[i]) ++count;
        else missing = i;
    }
    char reading[32]="--";
    unsigned sweep=58301;
    if (ok[0]) {
        const unsigned rpm=static_cast<unsigned>(last_.rpm.value+.5);
        formatRpm(reading,sizeof reading,rpm,"");
        sweep=58310u+(rpm>=8000 ? 64u : (rpm*64u+4000u)/8000u);
    }
    image(50,sweep);
    glyphs(100,58400,6,"0123456789,-",reading,58301,true);
    strcpy(reading,"--");
    if (ok[1]) snprintf(reading,sizeof reading,"%.0f",last_.speed_kph.value*.621371);
    glyphs(110,58420,3,"0123456789,-",reading,58301);
    if (ok[2]) {
        const double value = last_.boost_psi.value;
        snprintf(reading, sizeof reading, "%.1f", value > -.05 && value < .05 ? 0.0 : value);
    } else strcpy(reading, "--");
    label(0, reading);
    strcpy(reading, "--");
    if (peak_.boost.valid) snprintf(reading, sizeof reading, "%.1f",
                                    fabs(peak_.boost.value) < .05 ? 0.0 : peak_.boost.value);
    label(1, reading);
    strcpy(reading, "--");
    if (ok[3]) snprintf(reading, sizeof reading, "%.1f", last_.oil_c.value * 1.8 + 32);
    label(2, reading);
    const bool recent=last_.updated_ms && last_.updated_ms<=now_ && now_-last_.updated_ms<2500u;
    const char* source=recent ? sourceName(last_.transport) : "";
    const char* divider=*source ? "  |  " : "";
    char status[96];
    if (count == 4) snprintf(status, sizeof status, "%s%sAll 4 readings live", source, divider);
    else if (count == 3) snprintf(status, sizeof status, "%s%s%s unavailable", source, divider, names[missing]);
    else if (count) snprintf(status, sizeof status, "%s%s%u / 4 readings live", source, divider, count);
    else if (last_.updated_ms && !recent) strcpy(status,"Vehicle telemetry stale");
    else if (last_.transport==DECK_LINK_SEARCHING) strcpy(status,"Searching for vehicle telemetry");
    else if (last_.updated_ms) snprintf(status,sizeof status,"%s%sReadings unavailable",source,divider);
    else strcpy(status,"Waiting for vehicle telemetry");
    label(3,status);
}

void View::warmup() {
    const DeckReading* readings[]={&last_.oil_c,&last_.coolant_c,&last_.trans_c};
    const bool current=last_.updated_ms && last_.updated_ms<=now_ && now_-last_.updated_ms<3500u;
    const bool local=current && (last_.transport==DECK_LINK_MOST || last_.transport==DECK_LINK_CDS);
    // Original artwork supplies separate HSFZ/MOST/searching/stale badges. CDS uses
    // a new text label instead of borrowing a MOST identity.
    const bool mixed = current && last_.transport == DECK_LINK_MIXED;
    const bool ethernet = mixed || last_.transport == DECK_LINK_DIAG;
    image(51,59001u+(!last_.updated_ms ? 0 : !current ? 4 : local ? 3 : ethernet ? 2 : 1));
    const bool cds=local && last_.transport==DECK_LINK_CDS;
    label(0, mixed ? "Diagnostics + car data" : cds ? "Car data (CDS)" :
             current && ethernet ? "Manager diagnostics" : "");
    for (unsigned i=0;i<3;++i) {
        const DeckReading sample=thermalReading(*readings[i]);
        unsigned badge=0,bar=59100;
        char reading[12]="--";
        if (((i == 2 && local) || (i == 1 && cds)) && !available(sample,now_,BD_TEMP_STALE_MS)) {
            trends_[i].reset(); badge=5;
        } else if (available(sample,now_,BD_TEMP_STALE_MS)) {
            if (sample.source >= DECK_LINK_UNKNOWN && sample.source <= DECK_LINK_MIXED) {
                thermal_source_[i] = static_cast<unsigned>(sample.source);
                ThermalCapture& capture = thermal_capture_[i][sample.source];
                if (sample.sampled_ms > capture.sampled) {
                    if (!capture.sampled) capture.first_c = capture.peak_c = sample.value;
                    if (sample.value > capture.peak_c) capture.peak_c = sample.value;
                    capture.sampled = sample.sampled_ms;
                }
            }
            const double f=sample.value*1.8+32;
            const double scale=(f+60.)/420.;
            const unsigned step=scale<=0 ? 0u : scale>=1 ? 32u : static_cast<unsigned>(scale*32.+.5);
            bar=59101+i*33+step;
            snprintf(reading,sizeof reading,"%.0f",f);
            trends_[i].observe(sample.value,sample.sampled_ms);
            badge=1+unsigned(trends_[i].result());
        } else {
            trends_[i].reset();
            if (sample.valid && sample.sampled_ms && sample.sampled_ms <= now_ &&
                now_ - sample.sampled_ms >= BD_TEMP_STALE_MS) badge = 6;
        }
        const char* alphabet="0123456789- ";
        const unsigned length=unsigned(strlen(reading));
        for (unsigned j=0;j<4;++j) {
            const char* found=strchr(alphabet,j<length?reading[j]:' ');
            image(60+i*4+j,59010u+unsigned(found?found-alphabet:11));
        }
        image(80+i,59030+badge);
        image(90+i,bar);
    }
}

void View::clearRun() {
    lt_init(&timer_);
    best_=false; saved_=true;
    trace_.reset();
}

void View::acceptSpeed(uint64_t sampled,int kph) {
    if (last_speed_ms_ && sampled-last_speed_ms_>=DRIVE_STALE_MS)
        lt_update(&timer_,last_speed_ms_+1,-1);
    const uint64_t sample_gap = last_speed_ms_ ? sampled - last_speed_ms_ : 0;
    last_speed_ms_=sampled;
    const int event=lt_update(&timer_,sampled,kph);
    if (event == LT_EV_STARTED) {
        trace_.reset();
        run_trace_.start(timer_.last_zero_ms);
        best_ = false;
        saved_ = true;
        sprint_gap_ = 0;
    }
    if (timer_.state == LT_RUNNING || event == LT_EV_FINISHED) {
        trace_.record(sampled, kph);
        run_trace_.record(sampled, kph);
        if (sample_gap < DRIVE_STALE_MS && sample_gap > sprint_gap_)
            sprint_gap_ = static_cast<unsigned>(sample_gap);
    }
    if (event==LT_EV_FINISHED && timer_.result_ms) {
        best_=lt_is_better(timer_.result_ms,records_.best_ms);
        records_=withFinishedRun(records_,timer_.result_ms);
        const unsigned launch_offset = static_cast<unsigned>(timer_.start_ms - timer_.last_zero_ms);
        review_ = {run_trace_, timer_.split30_ms, timer_.result_ms, sprint_gap_, launch_offset,
                   timer_.peak_kph, last_.speed_kph.source, best_, false};
        if (review_.best) best_run_ = review_;
        review_.saved = saved_ = path_[0] && review_.save(path_, records_, &best_run_);
        if (saved_ && best_run_.elapsed) best_run_.saved = true;
        if (page_ != Page::Overview || (!display_menu_ && layout_ != Classic)) dirty_ = true;
    }
}

void View::sprint() {
    const DeckReading& speed=last_.speed_kph;
    const bool fresh=speed.sampled_ms && speed.sampled_ms<=now_ && now_-speed.sampled_ms<DRIVE_STALE_MS;
    const bool live=fresh && speed.valid && speed.value>=0 && speed.value<=255;
    if (fresh && speed.sampled_ms>last_speed_ms_)
        acceptSpeed(speed.sampled_ms,live?static_cast<int>(speed.value+.5):-1);
    // Invalidate at the boundary once, never push last_ms past the next valid sample.
    if (!live && (timer_.state==LT_RUNNING || timer_.state==LT_ARMED)) {
        if (!fresh && last_speed_ms_) lt_update(&timer_,last_speed_ms_+DRIVE_STALE_MS-1,-1);
        else if (!speed.valid) lt_update(&timer_,now_,-1);
    }
    SprintStatus status=Waiting;
    if (!live && timer_.state == LT_DONE) status = !saved_ ? Unsaved : best_ ? Best : Done;
    else if (!live) status=speed.valid && speed.sampled_ms && !fresh ? Stale : Waiting;
    else {
        switch(timer_.state) {
            case LT_ARMED: status=Armed; break;
            case LT_RUNNING: status=Measuring; break;
            case LT_DONE: status=!saved_ ? Unsaved : best_ ? Best : Done; break;
            case LT_ABORTED: status=Aborted; break;
            default: status=Standstill;
        }
    }
    image(51,kSprintStatus+status);
    unsigned progress=0;
    if (timer_.state == LT_DONE) progress = kSprintProgressSteps;
    else if (live) progress = sprintSpeedSteps(int(speed.value + .5), kSprintProgressSteps);
    image(52,kSprintProgress+progress);
    char reading[16]="-";
    if (timer_.state == LT_DONE || (live && (timer_.state == LT_RUNNING || timer_.state == LT_ARMED)))
        lt_format_seconds(lt_elapsed(&timer_,now_),reading,sizeof reading);
    glyphs(60,kSprintDigit,5,SprintGlyphs,reading,kSprintDigit+11);
    const unsigned times[]={records_.best_ms,records_.last_ms,records_.previous_ms,records_.third_ms};
    for (unsigned i=0;i<4;++i) {
        strcpy(reading,"-");
        if (times[i]) lt_format_seconds(times[i],reading,sizeof reading);
        glyphs(75+5*i,kSprintSmall,5,SprintGlyphs,reading,kSprintSmall+11);
    }
    uint32_t delta;
    strcpy(reading,"-");
    if (launchLatestDelta(records_,delta)) snprintf(reading,sizeof reading,"+%u.%02u",delta/100,delta%100);
    glyphs(kSprintDeltaModel,kSprintDelta,6,SprintGlyphs,reading,kSprintDelta+11);
    for(unsigned c=0;c<kSprintTraceColumns;++c)
        image(kSprintTraceModel+c,kSprintTrace+unsigned(trace_.level(c)+1));
}

void View::shift() {
    const bool rpmOk=available(last_.rpm,now_,DRIVE_STALE_MS);
    const bool speedOk=available(last_.speed_kph,now_,DRIVE_STALE_MS);
    const int rpm=rpmOk ? int(last_.rpm.value+.5) : -1;
    const int mph=speedOk ? int(last_.speed_kph.value*.621371+.5) : -1;
    if (rpmOk) shift_.observe(rpm,last_.rpm.sampled_ms,now_);
    char value[64]="-";
    if(rpmOk) snprintf(value,sizeof value,"%d",rpm);
    glyphs(60,61630,5,ShiftGlyphs,value,61641);
    strcpy(value,"-");
    if(speedOk) snprintf(value,sizeof value,"%d",mph);
    glyphs(66,61650,3,ShiftGlyphs,value,61661);
    image(51,61610+ShiftViewState::stage(rpm,selected_));
    const bool stale=(last_.rpm.valid && !rpmOk) || (last_.speed_kph.valid && !speedOk);
    const char* status=rpmOk && speedOk ? "RPM + speed live" : rpmOk ? "RPM live | speed unavailable" :
        speedOk ? "Speed live | RPM unavailable" : stale ? "Telemetry stale" :
        last_.updated_ms ? "RPM and speed unavailable" : now_-opened_<3000u ? "Waiting for telemetry" : "No fresh telemetry";
    label(0,status);
    const unsigned target=ShiftViewState::target(selected_);
    if (target) formatRpm(value,sizeof value,target," RPM");
    label(1,target ? value : "Off");
    if (!target) label(2,"Press to set target");
    else if (!rpmOk) label(2,"RPM unavailable");
    else if (unsigned(rpm)==target) label(2,"At shift point");
    else {
        const bool above = unsigned(rpm) > target;
        formatRpm(value, sizeof value, above ? unsigned(rpm) - target : target - unsigned(rpm),
                  above ? " RPM above target" : " RPM below target");
        label(2, value);
    }
    if (shift_.peak()>=0) formatRpm(value,sizeof value,unsigned(shift_.peak())," RPM");
    label(3,shift_.peak()>=0 ? value : "--");
}

#include "focus.inc"
#include "cockpit.inc"

bool View::input(Input action,uint64_t now_ms) {
    if (app_ == App::Shift && options_) {
        shiftInput(action, now_ms);
        return false;
    }
    if (display_menu_ || (page_ == Page::Overview && action == Input::Options)) {
        displayInput(action);
        return false;
    }
    if (inspecting_) {
        if (action == Input::Up && offset_ < History::Capacity - 1) ++offset_;
        if (action == Input::Down && offset_ > 0) --offset_;
        if (action == Input::Select) anchor_ = anchor_ < 0 ? static_cast<int>(offset_) : -1;
        if (action == Input::Back || action == Input::Options) {
            anchor_ = -1;
            inspecting_ = false;
        }
        dirty_ = true;
        return false;
    }
    if (action == Input::Options && page_ == Page::Detail && app_ != App::Sprint) {
        for (unsigned i = 0; i < 4; ++i) frozen_[i] = history_[i];
        frozen_time_ = now_;
        offset_ = 0;
        anchor_ = -1;
        inspecting_ = dirty_ = true;
        return false;
    }
    if (app_ == App::Shift && action == Input::Select) {
        options_ = true;
        shift_menu_ = ShiftMenu::Targets;
        cursor_ = selected_ < ShiftViewState::TargetCount ? selected_ : unsigned(ShiftViewState::CustomRow);
        save_failed_ = false;
        dirty_ = true;
        return false;
    }

    const bool has_summary = app_ != App::Shift;
    const Page previous = page_;
    if (confirm_peak_reset_ && (action == Input::Back || action == Input::Up)) {
        confirm_peak_reset_ = false;
        dirty_ = true;
    } else if (action == Input::Back || action == Input::Up) {
        if (page_ == Page::Overview) return action == Input::Back;
        page_ = page_ == Page::Summary ? Page::Detail : Page::Overview;
    } else if (action == Input::Down || (action == Input::Select && page_ == Page::Overview)) {
        if (page_ == Page::Overview) page_ = Page::Detail;
        else if (has_summary) page_ = Page::Summary;
    } else if (action == Input::Select) {
        if (app_ == App::Sprint && page_ == Page::Detail && review_.elapsed && !review_.saved && path_[0]) {
            review_.saved = saved_ = review_.save(path_, records_, &best_run_);
            if (saved_ && best_run_.elapsed) best_run_.saved = true;
            sprint();
            dirty_ = true;
        } else if (page_ == Page::Detail && has_summary) page_ = Page::Summary;
        else if (app_ == App::Sprint) page_ = Page::Detail;
        else if (app_ == App::Warmup) page_ = Page::Detail;
        else if (app_ == App::Drive && peak_.boost.valid) {
            if (confirm_peak_reset_) {
                peak_ = {};
                reset_through_ = now_ms;
                drive();
            }
            confirm_peak_reset_ = !confirm_peak_reset_;
            dirty_ = true;
        }
    }
    if (page_ != previous) dirty_ = true;
    return false;
}

void View::applyShiftTarget(unsigned setting) {
    if (setting != selected_) {
        const unsigned char bytes[] = {'G', 1, static_cast<unsigned char>(setting), 0};
        save_failed_ = !path_[0] || !savePersistentBytes(path_, bytes, sizeof bytes);
        if (save_failed_) return;
        selected_ = setting;
    }
    options_ = false;
    shift();
}

void View::shiftInput(Input action, uint64_t now_ms) {
    dirty_ = true;
    save_failed_ = false;
    if (action == Input::Back || action == Input::Options) {
        if (action == Input::Options || shift_menu_ == ShiftMenu::Targets) options_ = false;
        else shift_menu_ = ShiftMenu::Targets;
        return;
    }
    switch (shift_menu_) {
    case ShiftMenu::Custom:
        if (action == Input::Down && edit_rpm_ < ShiftViewState::MaxCustomRpm) edit_rpm_ += ShiftViewState::StepRpm;
        if (action == Input::Up && edit_rpm_ > ShiftViewState::MinCustomRpm) edit_rpm_ -= ShiftViewState::StepRpm;
        if (action == Input::Select) applyShiftTarget(ShiftViewState::customSetting(edit_rpm_));
        break;
    case ShiftMenu::Reset:
        if (action == Input::Up || action == Input::Down) confirm_reset_ = action == Input::Down;
        if (action == Input::Select) {
            if (confirm_reset_) {
                shift_.reset(now_ms);
                shift();
            }
            options_ = false;
        }
        break;
    case ShiftMenu::Targets:
        if (action == Input::Up && cursor_ > 0) --cursor_;
        if (action == Input::Down && cursor_ < ShiftViewState::ResetRow) ++cursor_;
        if (action != Input::Select) break;
        if (cursor_ == ShiftViewState::CustomRow) {
            edit_rpm_ = selected_ ? ShiftViewState::target(selected_) : 6000;
            shift_menu_ = ShiftMenu::Custom;
        } else if (cursor_ == ShiftViewState::ResetRow) {
            confirm_reset_ = false;
            shift_menu_ = ShiftMenu::Reset;
        } else {
            applyShiftTarget(cursor_);
        }
        break;
    }
}

View::History::History() : buckets(), newest(0), source(0), valid(false) {}

void View::History::observe(const DeckReading& reading, uint64_t now,
                            unsigned age, unsigned interval) {
    if (reading.sampled_ms > now) return;
    if (reading.source != source || !available(reading, now, age)) valid = false;
    source = reading.source;
    if (reading.sampled_ms <= newest) return;
    const bool continuous = valid && reading.sampled_ms - newest < age;
    newest = reading.sampled_ms;
    const uint64_t time = newest / interval + 1;
    Bucket& bucket = buckets[time % Capacity];
    valid = available(reading, now, age);
    // An outage breaks the line, but must not erase an earlier observation
    // in this same bin. Such a sample is historical and never shown as live.
    if (!valid) return;
    const float value = static_cast<float>(reading.value);
    if (bucket.time != time || !continuous)
        bucket = {time, value, value, value, continuous, static_cast<unsigned char>(source), 0};
    else {
        if (value < bucket.low) bucket.low = value;
        if (value > bucket.high) bucket.high = value;
        bucket.latest = value;
    }
    bucket.sample_offset_ms = static_cast<unsigned short>(newest % interval);
}

const View::History::Bucket* View::History::at(uint64_t time, unsigned interval) const {
    const uint64_t index = time / interval + 1;
    const Bucket& bucket = buckets[index % Capacity];
    return bucket.time == index ? &bucket : nullptr;
}

void View::updateDetails() {
    if (app_ == App::Drive) {
        const auto& boost = last_.boost_psi;
        if (available(boost, now_, 2500) && boost.sampled_ms > reset_through_ &&
            boost.sampled_ms > peak_.boost.sampled_ms &&
            (!peak_.boost.valid || boost.value > peak_.boost.value)) {
            const auto at_peak = [&](const DeckReading& reading, unsigned max_age) {
                return available(reading, boost.sampled_ms, max_age) ? reading : DeckReading{};
            };
            peak_ = {boost, at_peak(last_.rpm, 750), at_peak(last_.speed_kph, 750), at_peak(last_.oil_c, 3500)};
            confirm_peak_reset_ = false;
            if (page_ == Page::Summary) dirty_ = true;
        }
        history_[0].observe(boost, now_, 2500, 500);
        history_[1].observe(last_.rpm, now_, 750, 500);
        history_[2].observe(last_.speed_kph, now_, 750, 500);
        history_[3].observe(thermalReading(last_.oil_c), now_, BD_TEMP_STALE_MS, 500);
    } else if (app_ == App::Warmup) {
        history_[0].observe(thermalReading(last_.oil_c), now_, BD_TEMP_STALE_MS, 2000);
        history_[1].observe(thermalReading(last_.coolant_c), now_, BD_TEMP_STALE_MS, 2000);
        history_[2].observe(thermalReading(last_.trans_c), now_, BD_TEMP_STALE_MS, 2000);
    } else if (app_ == App::Shift) {
        history_[0].observe(last_.rpm, now_, 750, 500);
        history_[1].observe(last_.speed_kph, now_, 750, 500);
    }
}

void View::drawHistory(uint32_t* out, const History& series, unsigned interval,
                       int x, int y, int width, int height, double lo, double hi,
                       double multiplier, double offset, uint32_t color, const char* unit) const {
    const auto ordinate = [&](float raw) {
        const double fraction = (raw * multiplier + offset - lo) / (hi - lo);
        return y + height - static_cast<int>((fraction < 0 ? 0 : fraction > 1 ? 1 : fraction)
                                              * height + .5);
    };
    for (int i = 0; i <= 4; ++i) fill(out, x + i * width / 4, y, 1, height + 1, Grid);
    for (int i = 0; i <= 2; ++i) fill(out, x, y + i * height / 2, width + 1, 1, Grid);
    char limit[28];
    snprintf(limit, sizeof limit, "%.0f%s", hi, unit);
    line(out, x - 69, y - 12, 67, 25, limit, 0);
    snprintf(limit, sizeof limit, "%.0f", lo);
    line(out, x - 69, y + height - 12, 67, 25, limit, 0);

    int previous_x = 0, previous_y = 0;
    bool has_previous = false, any = false;
    for (unsigned i = 0; i < History::Capacity; ++i) {
        const uint64_t back = (History::Capacity - 1 - i) * interval;
        const History::Bucket* point = back <= now_ ? series.at(now_ - back, interval) : nullptr;
        if (!point) {
            has_previous = false;
            continue;
        }
        const int px = x + int(i) * width / (History::Capacity - 1);
        const int py = ordinate(point->latest);
        if (has_previous && point->joins_previous) traceLine(out, previous_x, previous_y, px, py, color);
        traceLine(out, px, ordinate(point->high), px, ordinate(point->low), color);
        previous_x = px;
        previous_y = py;
        has_previous = any = true;
    }
    if (!any) line(out, x + 14, y, width - 25, height, "Waiting for samples", 0);
}

void View::drawOverviewExtras(uint32_t* out) const {
    switch (app_) {
        case App::Drive:
            fill(out, 884, 255, 156, 35, 0xff281b12u);
            line(out, 892, 253, 142, 36, "Peak boost", 0);
            fill(out, 884, 355, 150, 40, 0xff281b12u);
            line(out, 896, 352, 119, 45, "psi", 0);
            line(out, 900, 417, 303, 40, "Turn for live traces >", 0);
            break;
        case App::Warmup:
            line(out, 538, 406, 307, 45, "Turn for thermal history >", 0);
            break;
        case App::Sprint: {
            fill(out, 320, 102, 327, 38, 0xff2e1e14u);
            const bool live = available(last_.speed_kph, now_, DRIVE_STALE_MS);
            const char* source = live ? sourceName(last_.speed_kph.source) : "";
            char caption[66];
            snprintf(caption, sizeof caption, "Estimated  |  %s",
                     *source ? source : "No speed");
            line(out, 330, 104, 310, 33, caption, 0);
            line(out, 973, 29, 232, 43, "Turn for run review >", 0);
            break;
        }
        case App::Shift:
            line(out, 866, 417, 344, 40, "Turn for RPM trace >", 0);
            break;
    }
}

void View::thermalLimits(int& lower, int& upper) const {
    // Round in the display unit. Four tick intervals keep small changes
    // from filling the graph, with a shared scale across all three fluids.
    double low = 0, high = 0;
    bool seen = false;
    for (unsigned channel = 0; channel < 3; ++channel) {
        const History& series = history_[channel];
        for (unsigned i = 0; i < History::Capacity; ++i) {
            const unsigned back = i * 2000;
            if (back > now_) break;
            const History::Bucket* bucket = series.at(now_ - back, 2000);
            if (!bucket) continue;
            const double bottom = degrees(bucket->low);
            const double top = degrees(bucket->high);
            if (!seen || bottom < low) low = bottom;
            if (!seen || top > high) high = top;
            seen = true;
        }
    }
    if (!seen) {
        lower = 0;
        upper = metric() ? 120 : 240;
        return;
    }
    const int step = metric() ? 5 : 10;
    const int margin = metric() ? 2 : 3;
    lower = step * static_cast<int>(floor((low - margin) / step));
    upper = step * static_cast<int>(ceil((high + margin) / step));
    if (upper - lower < 4 * step) {
        lower = step * static_cast<int>(floor(((low + high) * .5 - 2 * step) / step));
        upper = lower + 4 * step;
    }
}

void View::drawThermalSummary(uint32_t* out) const {
    const char* const names[] = {"Engine oil", "Engine coolant", "Transmission"};
    const DeckReading* fluids[] = {&last_.oil_c, &last_.coolant_c, &last_.trans_c};
    const uint32_t colors[] = {Gold, Cyan, Violet};
    const int columns[] = {396, 621, 839, 1057};
    const char* const headings[] = {"First", "Current", "Change", "Peak"};
    for (unsigned col = 0; col < 4; ++col) line(out, columns[col], 89, 165, 40, headings[col], 1);
    for (unsigned i = 0; i < 3; ++i) {
        const int y = 138 + static_cast<int>(i) * 91;
        const DeckReading reading = thermalReading(*fluids[i]);
        const ThermalCapture& capture = thermal_capture_[i][thermal_source_[i]];
        const bool live = available(reading, now_, BD_TEMP_STALE_MS) &&
                          reading.source == static_cast<int>(thermal_source_[i]);
        fill(out, 52, y, 1176, 78, Card);
        fill(out, 52, y, 4, 78, colors[i]);
        line(out, 74, y+3, 310, 39, names[i], 2);
        const char* source = sourceName(thermal_source_[i]);
        line(out, 74, y+40, 310, 33, !capture.sampled ? "Awaiting first reading" :
             *source ? source : "Source unknown", 0);
        char value[32];
        if (capture.sampled) snprintf(value, sizeof value, "%.0f %s", degrees(capture.first_c), tempUnit());
        else strcpy(value, "--");
        line(out, columns[0], y, 165, 78, value, 2);
        if (live) snprintf(value, sizeof value, "%.0f %s", degrees(reading.value), tempUnit());
        else strcpy(value, capture.sampled ? "No reading" : "--");
        line(out, columns[1], y, 179, 78, value, live ? 2 : 0);
        if (capture.sampled && live) {
            const double change = (reading.value - capture.first_c) * (metric() ? 1.0 : 1.8);
            if (fabs(change) < .5) snprintf(value, sizeof value, "0 %s", tempUnit());
            else snprintf(value, sizeof value, "%+.0f %s", change, tempUnit());
        } else strcpy(value, "--");
        line(out, columns[2], y, 165, 78, value, 2);
        if (capture.sampled) snprintf(value, sizeof value, "%.0f %s", degrees(capture.peak_c), tempUnit());
        else strcpy(value, "--");
        line(out, columns[3], y, 165, 78, value, 2);
    }
    line(out, 52, 430, 1176, 40, "First and peak since app opened, per source    |    Press for history", 0);
}

// Avoid a negative zero after rounding to tenths of psi or hundredths of bar.
static double roundedBoostZero(double value, bool in_bar) {
    return fabs(value) < (in_bar ? .005 : .05) ? 0.0 : value;
}

void View::drawBoostPeak(uint32_t* out) const {
    card(out, 52, 96, 450, 322, Cyan);
    card(out, 522, 96, 706, 322, Gold);
    line(out, 76, 116, 398, 46, "Highest gauge boost", 2);
    line(out, 548, 116, 648, 46, "Readings at the peak", 2);
    if (!peak_.boost.valid) {
        line(out, 76, 194, 398, 60, metric() ? "-- bar" : "-- psi", 2);
        line(out, 548, 194, 648, 48, "Waiting for a fresh boost reading", 1);
        line(out, 548, 249, 648, 45, "Boost uses NBT Manager diagnostics.", 0);
        return;
    }
    char text[96];
    const double boost = roundedBoostZero(pressure(peak_.boost.value), metric());
    snprintf(text, sizeof text, "%.*f %s", metric() ? 2 : 1, boost, boostUnit());
    line(out, 76, 186, 398, 66, text, 2);
    const unsigned seconds = unsigned((now_ - peak_.boost.sampled_ms) / 1000);
    if (seconds < 60) snprintf(text, sizeof text, "%u s ago", seconds);
    else snprintf(text, sizeof text, "%u min %u s ago", seconds / 60, seconds % 60);
    line(out, 76, 279, 398, 47, text, 1);
    const char* source = sourceName(peak_.boost.source);
    line(out, 76, 337, 398, 39, *source ? source : "Source unknown", 0);
    const DeckReading* channels[] = {&peak_.rpm, &peak_.speed, &peak_.oil};
    const char* const names[] = {"Engine speed", "Road speed", "Engine oil"};
    for (unsigned i = 0; i < 3; ++i) {
        const int y = 175 + int(i) * 76;
        const DeckReading& reading = *channels[i];
        line(out, 548, y, 255, 39, names[i], 1);
        if (!reading.valid) {
            line(out, 811, y, 397, 39, "No sample at peak", 0);
            continue;
        }
        if (i == 0) snprintf(text, sizeof text, "%.0f rpm", reading.value);
        else if (i == 1) snprintf(text, sizeof text, "%.0f %s", speed(reading.value), speedUnit());
        else snprintf(text, sizeof text, "%.0f %s", degrees(reading.value), tempUnit());
        line(out, 811, y, 397, 39, text, 2);
        const unsigned lag = unsigned(peak_.boost.sampled_ms - reading.sampled_ms);
        const char* from = sourceName(reading.source);
        if (lag) snprintf(text, sizeof text, "%s  |  %u ms earlier", *from ? from : "Source unknown", lag);
        else snprintf(text, sizeof text, "%s  |  Same timestamp", *from ? from : "Source unknown");
        line(out, 811, y + 32, 397, 31, text, 0);
    }
    line(out, 52, 430, 1176, 40, confirm_peak_reset_ ?
         "Clear this peak? Press to clear   |   Back to keep" : "Press controller to reset the peak", 0);
}

#include "comparison.inc"
#include "sprint_overlay.inc"
#include "inspection.inc"

void View::drawDetails(uint32_t* out) const {
    fill(out, 0, 0, Width, Height, Background);
    static const char* const title[] = {"Drive View", "Sprint Timer", "Warm-up View", "Shift View"};
    static const char* const name[] = {"Live traces", "Run review", "Thermal history", "RPM trace"};
    const unsigned page = static_cast<unsigned>(app_);
    line(out, 52, 19, 275, 50, title[page], 2);
    const bool thermal_session = app_ == App::Warmup && page_ == Page::Summary;
    const bool peak_snapshot = app_ == App::Drive && page_ == Page::Summary;
    const char* heading = thermal_session ? "Session summary" : peak_snapshot ? "Peak snapshot" : name[page];
    const char* back = thermal_session ? "Back  |  History" : confirm_peak_reset_ ? "Back  |  Cancel" :
                       peak_snapshot ? "Back  |  Live traces" : "Back  |  Overview";
    line(out, 334, 21, 465, 49, heading, 1);
    line(out, 930, 21, 302, 49, back, 0);
    fill(out, 52, 74, 1176, 2, Grid);
    char text[96];
    if (peak_snapshot) {
        drawBoostPeak(out);
        return;
    }

    const double temperature_scale = metric() ? 1.0 : 1.8;
    const double temperature_offset = degrees(0);
    if (app_ == App::Warmup) {
        if (thermal_session) {
            drawThermalSummary(out);
            return;
        }
        const DeckReading* fluid[] = {&last_.oil_c, &last_.coolant_c, &last_.trans_c};
        const char* const names[] = {"Engine oil", "Engine coolant", "Transmission"};
        const uint32_t colors[] = {Gold, Cyan, Violet};
        int low, high;
        thermalLimits(low, high);
        for (unsigned i = 0; i < 3; ++i) {
            const int x = 52 + 400 * int(i);
            card(out, x, 96, 376, 322, colors[i]);
            line(out, x + 18, 111, 336, 38, names[i], 2);
            if (images_[80 + i] == 59035) strcpy(text, "Diagnostics only");
            else readingStatus(text, sizeof text, thermalReading(*fluid[i]), now_, BD_TEMP_STALE_MS,
                               temperature_scale, temperature_offset, tempUnit());
            line(out, x + 18, 154, 336, 38, text, 1);
            drawHistory(out, history_[i], 2000, x + 80, 218, 274, 131,
                        low, high, temperature_scale, temperature_offset, colors[i], metric() ? " C" : " F");
            line(out, x + 80, 361, 155, 35, "2 min ago", 0);
            line(out, x + 310, 361, 60, 35, "Now", 0);
        }
        snprintf(text, sizeof text, "Shared scale in %s    |    Press for session summary    |    Options to inspect", tempUnit());
        line(out, 52, 430, 1176, 40, text, 0);
        return;
    }

    card(out, 52, 96, 752, 322, Cyan);
    card(out, 824, 96, 404, 322, Gold);
    if (app_ == App::Drive) {
        line(out, 72, 105, 694, 36, "Boost pressure", 2);
        double boost_top = metric() ? 2 : 20;
        const double boost_step = metric() ? 1 : 10;
        double rpm_top = 8000;
        for (unsigned i = 0; i < History::Capacity; ++i) {
            const unsigned back = i * 500;
            if (back > now_) break;
            const auto* boost = history_[0].at(now_ - back, 500);
            if (boost && pressure(boost->high) > boost_top)
                boost_top = ceil(pressure(boost->high) / boost_step) * boost_step;
            const auto* engine = history_[1].at(now_ - back, 500);
            if (engine && engine->high > rpm_top) rpm_top = ceil(engine->high / 2000.) * 2000.;
        }
        drawHistory(out, history_[0], 500, 151, 152, 612, 77, metric() ? -1 : -15, boost_top,
                    pressure(1), 0, Cyan, metric() ? " bar" : " psi");
        line(out, 72, 247, 694, 36, "Engine speed", 2);
        drawHistory(out, history_[1], 500, 151, 294, 612, 77, 0, rpm_top, 1, 0, Violet);
        line(out, 151, 377, 155, 31, "30 s ago", 0);
        line(out, 719, 377, 60, 31, "Now", 0);
        line(out, 845, 109, 367, 37, "Current readings", 2);
        const DeckReading* values[] = {&last_.boost_psi, &last_.rpm, &last_.speed_kph, &last_.oil_c};
        const char* const names[] = {"Boost", "Engine speed", "Road speed", "Engine oil"};
        const unsigned ages[] = {2500, 750, 750, 3500};
        const double multipliers[] = {pressure(1), 1, speed(1), temperature_scale};
        const char* const units[] = {boostUnit(), "rpm", speedUnit(), tempUnit()};
        for (unsigned i = 0; i < 4; ++i) {
            const int y = 151 + 62 * int(i);
            line(out, 845, y, 366, 27, names[i], 0);
            if (i == 0 && metric() && available(*values[i], now_, ages[i])) {
                const char* source = sourceName(values[i]->source);
                snprintf(text, sizeof text, "%.2f bar  |  %s", roundedBoostZero(pressure(values[i]->value), true),
                         *source ? source : "Source unknown");
            } else readingStatus(text, sizeof text, *values[i], now_, ages[i], multipliers[i],
                                 i == 3 ? temperature_offset : 0, units[i]);
            line(out, 845, y + 26, 366, 28, text, 1);
        }
        if (peak_.boost.valid) {
            const double peak = roundedBoostZero(pressure(peak_.boost.value), metric());
            snprintf(text, sizeof text, "Peak %.*f %s   |   Turn or press for peak snapshot >   |   Options to inspect",
                     metric() ? 2 : 1, peak, boostUnit());
        } else snprintf(text, sizeof text, "Boost requires diagnostics   |   Turn for peak snapshot >   |   Options to inspect");
        line(out, 52, 430, 1176, 40, text, 0);
    } else if (app_ == App::Shift) {
        line(out, 72, 111, 425, 40, "Engine speed (RPM)", 2);
        constexpr int PlotX = 152, PlotY = 184, PlotWidth = 612, PlotHeight = 152;
        unsigned ceiling = 8000;
        for (unsigned i = 0; i < History::Capacity && 500u * i <= now_; ++i) {
            const History::Bucket* bucket = history_[0].at(now_ - 500u * i, 500);
            if (bucket && bucket->high > ceiling) ceiling = unsigned(ceil(bucket->high / 1000.)) * 1000;
        }
        drawHistory(out, history_[0], 500, PlotX, PlotY, PlotWidth, PlotHeight, 0, ceiling, 1, 0, Cyan);
        line(out, PlotX, 351, 155, 35, "30 s ago", 0);
        line(out, PlotX + PlotWidth - 44, 351, 60, 35, "Now", 0);
        const unsigned target = ShiftViewState::target(selected_);
        if (target) {
            fill(out, 567, 132, 9, 2, Gold);
            fill(out, 582, 132, 9, 2, Gold);
            line(out, 604, 112, 160, 40, "Shift point", 0);
            const int y = PlotY + PlotHeight - int((target * PlotHeight + ceiling / 2) / ceiling);
            for (int x = PlotX; x < PlotX + PlotWidth - 8; x += 14) fill(out, x, y, 8, 2, Gold);
        }
        line(out, 845, 112, 365, 36, "Selected shift point", 2);
        line(out, 845, 155, 365, 38, labels_[1], 2);
        line(out, 845, 199, 365, 34, labels_[2], 0);
        line(out, 845, 247, 365, 34, "Session high", 1);
        line(out, 845, 283, 365, 38, labels_[3], 2);
        if (available(last_.rpm, now_, DRIVE_STALE_MS)) {
            char rpm[28];
            formatRpm(rpm, sizeof rpm, unsigned(last_.rpm.value + .5), " RPM");
            const char* source = sourceName(last_.rpm.source);
            snprintf(text, sizeof text, "%s  |  %s", rpm, *source ? source : "Source unknown");
        } else readingStatus(text, sizeof text, last_.rpm, now_, DRIVE_STALE_MS, 1, 0, "rpm");
        line(out, 845, 354, 365, 36, text, 0);
        line(out, 52, 430, 1176, 40, "Press controller for shift settings    |    Options to inspect", 0);
    } else {
        drawSprintReview(out);
    }
}

void View::drawOptions(uint32_t* out) const {
    constexpr int Left = 770, X = Left + 32, W = 412;
    constexpr uint32_t Focus = 0xff805335u;
    fill(out, Left, 12, 466, 456, 0xff28201bu);
    fill(out, Left, 12, 4, 456, Gold);
    char value[48];
    if (shift_menu_ == ShiftMenu::Custom) {
        line(out, X, 30, W, 50, "Custom shift point", 2);
        formatRpm(value, sizeof value, edit_rpm_, " RPM");
        line(out, X, 112, W, 62, value, 2);
        const int position = int((edit_rpm_ - ShiftViewState::MinCustomRpm) * (W - 6) /
                                 (ShiftViewState::MaxCustomRpm - ShiftViewState::MinCustomRpm));
        fill(out, X, 210, W, 4, Grid);
        fill(out, X, 210, position, 4, Gold);
        fill(out, X + position, 200, 6, 24, Gold);
        line(out, X, 235, 154, 35, "1,000 RPM", 0);
        line(out, X + 285, 235, W - 285, 35, "8,000 RPM", 0);
        line(out, X, 318, W, 40, "Turn in 50 RPM steps", 1);
        line(out, X, 372, W, 36, "Press to save   |   Back to cancel", 0);
    } else if (shift_menu_ == ShiftMenu::Reset) {
        line(out, X, 30, W, 56, "Reset session high?", 2);
        line(out, X, 123, W, 36, "Recorded high", 1);
        line(out, X, 168, W, 54, labels_[3], 2);
        const char* const choices[] = {"Keep session high", "Reset high"};
        for (int i = 0; i < 2; ++i) {
            const int y = 270 + 58 * i;
            if (int(confirm_reset_) == i) fill(out, X - 10, y, W + 10, 50, Focus);
            line(out, X + 10, y, W - 10, 50, choices[i], 1);
        }
    } else {
        line(out, X, 20, W, 46, "Shift settings", 2);
        const unsigned active = selected_ < ShiftViewState::TargetCount ? selected_ : unsigned(ShiftViewState::CustomRow);
        for (unsigned i = 0; i <= ShiftViewState::ResetRow; ++i) {
            const int y = 71 + int(i) * 43;
            if (i == cursor_) fill(out, X - 10, y, W + 10, 41, Focus);
            if (i == active) fill(out, X - 3, y + 9, 5, 23, Gold);
            const char* title = value;
            if (i == 0) title = "Shift point off";
            else if (i < ShiftViewState::CustomRow) formatRpm(value, sizeof value, ShiftViewState::target(i), " RPM");
            else if (i == ShiftViewState::CustomRow) title = "Custom shift point  >";
            else title = "Reset session high  >";
            line(out, X + 10, y, W - 113, 41, title, 1);
            if (i == active) line(out, X + W - 85, y, 86, 41, "Active", 0);
        }
        if (!save_failed_) line(out, X, 426, W, 32, "Press to choose   |   Back to close", 0);
    }
    if (save_failed_) line(out, X, 426, W, 32, "Save failed. Press to retry.", 0);
}

bool View::draw(uint32_t* out) {
    if (!dirty_ || !out || deck_art_size<4) return false;
    if (display_menu_ || inspecting_ || (app_ == App::Sprint && page_ == Page::Summary) ||
        (page_ == Page::Overview && layout_ != Classic)) {
        if (display_menu_) drawDisplayMenu(out);
        else if (inspecting_) drawInspection(out);
        else if (page_ == Page::Summary) drawComparison(out);
        else if (layout_ == CockpitUS || layout_ == CockpitMetric) drawCockpit(out);
        else drawFocus(out);
        if (options_) drawOptions(out);
        dirty_ = false;
        return true;
    }
    if (page_ != Page::Overview) {
        drawDetails(out);
        if (options_) drawOptions(out);
        dirty_ = false;
        return true;
    }
    fill(out,0,0,Width,Height,0xff15100du);
    const unsigned count=u16(deck_art_data);
    unsigned slot=0;
    for(unsigned i=0;i<count;++i) {
        const unsigned char* item=deck_art_data+4+12*i;
        const unsigned model=u16(item);
        const int x=int(u16(item+4)),y=int(u16(item+6)),w=int(u16(item+8)),h=int(u16(item+10));
        if (u16(item+2)) {
            if (app_==App::Warmup && model==51 && labels_[0][0]) {
                line(out,x+15,y,w-18,h,labels_[0],1);
            } else if (app_ == App::Warmup && model >= 80 && model <= 82 && images_[model] >= 59035) {
                line(out, x+6, y, w-8, h, images_[model] == 59035 ? "Diagnostics only" : "Signal stale", 0);
            } else if (model<ModelCount) blit(out,x,y,sprite(images_[model]));
        } else if(slot<4) {
            const unsigned font=(app_==App::Drive && slot<3) || (app_==App::Shift && slot==1) ? 2 : 1;
            line(out,x,y,w,h,labels_[slot++],font);
        }
    }
    drawOverviewExtras(out);
    if (options_) drawOptions(out);
    dirty_=false;
    return true;
}
}
