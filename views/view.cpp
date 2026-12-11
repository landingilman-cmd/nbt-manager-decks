#include "view.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

extern const unsigned char deck_art_data[];
extern const unsigned deck_art_size;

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
void blit(uint32_t* out, int x, int y, Sprite s) {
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
                const uint32_t color = u32(p);
                p += 4;
                if (color >> 24 == 255u) {
                    for (unsigned i=0; i<count; ++i) dest[i] = color;
                } else {
                    for (unsigned i=0; i<count; ++i) dest[i] = over(dest[i],color);
                }
            } else if (token >> 14 == 2) {
                for (unsigned i=0; i<count; ++i, p+=4) dest[i] = over(dest[i],u32(p));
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

void line(uint32_t* out, int x, int y, int width, int height, const char* text, unsigned font) {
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
        blit(out,x,y+(height-int(s.h))/2,s);
        x += int(s.w);
    }
}

bool available(const DeckReading& value, uint64_t now, unsigned age) {
    return value.sampled_ms && isfinite(value.value) && deck_reading_fresh(&value, now, age);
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
      details_(false), boost_peak_valid_(false), boost_peak_(0), reset_through_(0) {
    lt_init(&timer_);
    if (dir && *dir && (app==App::Shift || app==App::Sprint)) {
        const char* leaf=app==App::Shift ? "ShiftView.prefs" : "SprintTimer.records";
        const int size=snprintf(path_,sizeof path_,"%s/%s",dir,leaf);
        if (size<0 || static_cast<size_t>(size)>=sizeof path_) path_[0]=0;
    }
    if (path_[0] && app==App::Shift) {
        bool unused=false;
        loadGaugePreferences(path_,ShiftViewState::TargetCount,selected_,unused);
    } else if (path_[0] && app==App::Sprint) {
        records_=loadLaunchRecords(path_);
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
        if (!details_) dirty_ = true;
    }
}

void View::label(unsigned slot,const char* value) {
    if (slot<4 && strcmp(labels_[slot],value)) {
        snprintf(labels_[slot],sizeof labels_[slot],"%s",value);
        if (!details_) dirty_ = true;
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
    if (app_ == App::Sprint && (gap || last_.speed_kph.source != data.speed_kph.source)) {
        clearRun();
        last_speed_ms_ = 0;
    }
    if (app_ == App::Warmup) {
        if (gap || last_.oil_c.source != data.oil_c.source) trends_[0].reset();
        if (gap || last_.coolant_c.source != data.coolant_c.source) trends_[1].reset();
        if (gap || last_.trans_c.source != data.trans_c.source) trends_[2].reset();
    }
    if (app_ == App::Sprint && !details_ &&
        (last_.speed_kph.source != data.speed_kph.source ||
         available(last_.speed_kph, now_, DRIVE_STALE_MS) !=
             available(data.speed_kph, now_ms, DRIVE_STALE_MS))) dirty_ = true;
    last_=data;
    const bool clock_step = now_ms / 200 != now_ / 200;
    now_=now_ms;
    updateDetails();
    if (details_ && clock_step) dirty_ = true;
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
    if (boost_peak_valid_) snprintf(reading, sizeof reading, "%.1f", boost_peak_ > -.05 && boost_peak_ < .05 ? 0.0 : boost_peak_);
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
        const DeckReading& sample=*readings[i];
        unsigned badge=0,bar=59100;
        char reading[12]="--";
        if (i==2 && local && !available(sample,now_,3500)) {
            trends_[i].reset(); badge=5;
        } else if (available(sample,now_,3500) && sample.value>=-48 && sample.value<=215) {
            const double f=sample.value*1.8+32;
            const double scale=(f+60.)/420.;
            const unsigned step=scale<=0 ? 0u : scale>=1 ? 32u : static_cast<unsigned>(scale*32.+.5);
            bar=59101+i*33+step;
            snprintf(reading,sizeof reading,"%.0f",f);
            trends_[i].observe(sample.value,sample.sampled_ms);
            badge=1+unsigned(trends_[i].result());
        } else trends_[i].reset();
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

void View::RunTrace::start(uint64_t standstill) {
    memset(samples, 0, sizeof samples);
    zero = standstill;
    duration = 0;
}

void View::RunTrace::record(uint64_t time, int kph) {
    if (!zero || time <= zero || time - zero >= Capacity * Interval) return;
    duration = static_cast<unsigned>(time - zero);
    samples[duration / Interval] = {duration, kph};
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
        saved_=path_[0] && saveLaunchRecords(path_,records_);
        review_ = {run_trace_, timer_.split30_ms, timer_.result_ms, sprint_gap_, timer_.peak_kph,
                   last_.speed_kph.source, best_, saved_};
        if (details_) dirty_ = true;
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
    const bool rpmOk=available(last_.rpm,now_,DRIVE_STALE_MS) && last_.rpm.value>=0 && last_.rpm.value<=ShiftViewMaxRpm;
    const bool speedOk=available(last_.speed_kph,now_,DRIVE_STALE_MS) && last_.speed_kph.value>=0 && last_.speed_kph.value<=ShiftViewMaxKph;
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
    const char* status=save_failed_ ? "Target setting could not be saved" :
        rpmOk && speedOk ? "RPM + speed live" : rpmOk ? "RPM live | speed unavailable" :
        speedOk ? "Speed live | RPM unavailable" : stale ? "Telemetry stale" :
        last_.updated_ms ? "RPM and speed unavailable" : now_-opened_<3000u ? "Waiting for telemetry" : "No fresh telemetry";
    label(0,status);
    const unsigned target=ShiftViewState::target(selected_);
    if (target) formatRpm(value,sizeof value,target," RPM");
    label(1,target ? value : "Off");
    if (!target) label(2,"Set target in Options");
    else if (!rpmOk) label(2,"RPM unavailable");
    else if (unsigned(rpm)>=target) label(2,"Shift point reached");
    else {formatRpm(value,sizeof value,target-unsigned(rpm)," RPM below target"); label(2,value);}
    if (shift_.peak()>=0) formatRpm(value,sizeof value,unsigned(shift_.peak())," RPM");
    label(3,shift_.peak()>=0 ? value : "--");
}

bool View::input(Input action,uint64_t now_ms) {
    if (action==Input::Back) {
        if (!options_ && !details_) return true;
        if (options_) options_ = false;
        else details_ = false;
        dirty_ = true;
        return false;
    }
    if (!options_ && (action == Input::Up || action == Input::Down ||
                      (app_ != App::Shift && !details_ && action == Input::Select))) {
        details_ = !details_;
        dirty_ = true;
        return false;
    }
    if (app_ != App::Shift) {
        if (app_ == App::Drive && details_ && action == Input::Select) {
            boost_peak_valid_ = false;
            reset_through_ = now_ms;
            drive();
            dirty_ = true;
        }
        return false;
    }
    if (action==Input::Options || (!options_ && action==Input::Select)) {
        options_=!options_; cursor_=selected_; dirty_=true;
    } else if (options_) {
        if (action==Input::Up && cursor_>0) --cursor_;
        if (action==Input::Down && cursor_<ShiftViewState::TargetCount) ++cursor_;
        if (action==Input::Select) {
            if (cursor_==ShiftViewState::TargetCount) shift_.reset(now_ms);
            else if (cursor_!=selected_ || save_failed_) {
                const unsigned char data[]={'G',1,static_cast<unsigned char>(cursor_),0};
                save_failed_=!path_[0] || !savePersistentBytes(path_,data,sizeof data);
                if (!save_failed_) selected_=cursor_;
            }
            options_=false;
            shift();
        }
        dirty_=true;
    }
    return false;
}

View::History::History() : buckets(), newest(0), cutoff(0), source(0), valid(false) {}

void View::History::reset(uint64_t through) {
    memset(buckets, 0, sizeof buckets);
    newest = 0;
    cutoff = through;
    source = 0;
    valid = false;
}

void View::History::observe(const DeckReading& reading, uint64_t now,
                            unsigned age, unsigned interval) {
    if (reading.sampled_ms <= cutoff || reading.sampled_ms > now) return;
    if (source && reading.source != source && reading.sampled_ms >= newest) reset(cutoff);
    if (reading.sampled_ms <= newest) return;
    const bool continuous = valid && reading.sampled_ms - newest < age;
    newest = reading.sampled_ms;
    source = reading.source;
    const uint64_t time = newest / interval + 1;
    Bucket& bucket = buckets[time % Capacity];
    valid = available(reading, now, age);
    if (!valid) {
        bucket = {};
        return;
    }
    const float value = static_cast<float>(reading.value);
    if (bucket.time != time) bucket = {time, value, value, value, continuous};
    else {
        if (value < bucket.low) bucket.low = value;
        if (value > bucket.high) bucket.high = value;
        bucket.latest = value;
    }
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
            (!boost_peak_valid_ || boost.value > boost_peak_)) {
            boost_peak_ = boost.value;
            boost_peak_valid_ = true;
        }
        history_[0].observe(boost, now_, 2500, 500);
        history_[1].observe(last_.rpm, now_, 750, 500);
    } else if (app_ == App::Warmup) {
        history_[0].observe(last_.oil_c, now_, 3500, 2000);
        history_[1].observe(last_.coolant_c, now_, 3500, 2000);
        history_[2].observe(last_.trans_c, now_, 3500, 2000);
    } else if (app_ == App::Shift) {
        history_[0].observe(last_.rpm, now_, 750, 500);
    }
}

void View::drawHistory(uint32_t* out, const History& series, unsigned interval,
                       int x, int y, int width, int height, double lo, double hi,
                       double multiplier, double offset, uint32_t color) const {
    const auto ordinate = [&](float raw) {
        const double fraction = (raw * multiplier + offset - lo) / (hi - lo);
        return y + height - static_cast<int>((fraction < 0 ? 0 : fraction > 1 ? 1 : fraction)
                                              * height + .5);
    };
    for (int i = 0; i <= 4; ++i) fill(out, x + i * width / 4, y, 1, height + 1, Grid);
    for (int i = 0; i <= 2; ++i) fill(out, x, y + i * height / 2, width + 1, 1, Grid);
    const char* const unit = multiplier == 1.8 ? " F" : (hi == 8000 ? "" : " psi");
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
                     *source ? source : "Speed unavailable");
            line(out, 330, 104, 310, 33, caption, 0);
            line(out, 973, 29, 232, 43, "Turn for run review >", 0);
            break;
        }
        case App::Shift:
            line(out, 866, 417, 344, 40, "Turn for RPM trace >", 0);
            break;
    }
}

void View::drawDetails(uint32_t* out) const {
    fill(out, 0, 0, Width, Height, Background);
    static const char* const title[] = {"Drive View", "Sprint Timer", "Warm-up View", "Shift View"};
    static const char* const name[] = {"Live traces", "Run review", "Thermal history", "RPM trace"};
    const unsigned page = static_cast<unsigned>(app_);
    line(out, 52, 19, 275, 50, title[page], 2);
    line(out, 334, 21, 465, 49, name[page], 1);
    line(out, 930, 21, 302, 49, "Back  |  Overview", 0);
    fill(out, 52, 74, 1176, 2, Grid);
    char text[96];

    if (app_ == App::Warmup) {
        const DeckReading* fluid[] = {&last_.oil_c, &last_.coolant_c, &last_.trans_c};
        const char* const names[] = {"Engine oil", "Engine coolant", "Transmission"};
        const uint32_t colors[] = {Gold, Cyan, Violet};
        for (unsigned i = 0; i < 3; ++i) {
            const int x = 52 + 400 * int(i);
            card(out, x, 96, 376, 322, colors[i]);
            line(out, x + 18, 111, 336, 38, names[i], 2);
            readingStatus(text, sizeof text, *fluid[i], now_, 3500, 1.8, 32, "F");
            line(out, x + 18, 154, 336, 38, text, 1);
            drawHistory(out, history_[i], 2000, x + 80, 218, 274, 131,
                        -40, 320, 1.8, 32, colors[i]);
            line(out, x + 80, 361, 155, 35, "2 min ago", 0);
            line(out, x + 310, 361, 60, 35, "Now", 0);
        }
        line(out, 52, 430, 1176, 40, "Same temperature scale across fluids", 0);
        return;
    }

    card(out, 52, 96, 752, 322, Cyan);
    card(out, 824, 96, 404, 322, Gold);
    if (app_ == App::Drive) {
        line(out, 72, 105, 694, 36, "Boost pressure", 2);
        drawHistory(out, history_[0], 500, 151, 152, 612, 77, -15, 50, 1, 0, Cyan);
        line(out, 72, 247, 694, 36, "Engine speed", 2);
        drawHistory(out, history_[1], 500, 151, 294, 612, 77, 0, 8000, 1, 0, Violet);
        line(out, 151, 377, 155, 31, "30 s ago", 0);
        line(out, 719, 377, 60, 31, "Now", 0);
        line(out, 845, 109, 367, 37, "Current readings", 2);
        const DeckReading* values[] = {&last_.boost_psi, &last_.rpm, &last_.speed_kph, &last_.oil_c};
        const char* const names[] = {"Boost", "Engine speed", "Road speed", "Engine oil"};
        const unsigned ages[] = {2500, 750, 750, 3500};
        const double multipliers[] = {1, 1, .621371, 1.8};
        const char* const units[] = {"psi", "rpm", "mph", "F"};
        for (unsigned i = 0; i < 4; ++i) {
            const int y = 151 + 62 * int(i);
            line(out, 845, y, 366, 27, names[i], 0);
            readingStatus(text, sizeof text, *values[i], now_, ages[i], multipliers[i], i == 3 ? 32 : 0, units[i]);
            line(out, 845, y + 26, 366, 28, text, 1);
        }
        if (boost_peak_valid_) snprintf(text, sizeof text, "Peak %.1f psi   |   Press controller to reset", boost_peak_);
        else snprintf(text, sizeof text, "Peak boost appears after the first valid reading");
        line(out, 52, 430, 1176, 40, text, 0);
    } else if (app_ == App::Shift) {
        line(out, 72, 111, 690, 40, "Engine speed", 2);
        constexpr int PlotX = 152, PlotY = 184, PlotWidth = 612, PlotHeight = 152;
        drawHistory(out, history_[0], 500, PlotX, PlotY, PlotWidth, PlotHeight, 0, 8000, 1, 0, Cyan);
        line(out, PlotX, 351, 155, 35, "30 s ago", 0);
        line(out, PlotX + PlotWidth - 44, 351, 60, 35, "Now", 0);
        const unsigned target = ShiftViewState::target(selected_);
        if (target) {
            const int y = PlotY + PlotHeight - int((target * PlotHeight + 4000) / 8000);
            for (int x = PlotX; x < PlotX + PlotWidth - 8; x += 14) fill(out, x, y, 8, 2, Gold);
        }
        line(out, 845, 112, 365, 36, "Selected shift point", 2);
        line(out, 845, 155, 365, 38, labels_[1], 2);
        line(out, 845, 199, 365, 34, labels_[2], 0);
        line(out, 845, 247, 365, 34, "Session high", 1);
        line(out, 845, 283, 365, 38, labels_[3], 2);
        readingStatus(text, sizeof text, last_.rpm, now_, 750, 1, 0, "rpm");
        line(out, 845, 354, 365, 36, text, 0);
        line(out, 52, 430, 1176, 40, "Press controller for shift settings", 0);
    } else {
        line(out, 72, 110, 693, 40, "Last completed speed trace", 2);
        line(out, 712, 117, 65, 30, "mph", 0);
        constexpr int X = 138, Y = 173, W = 623, H = 162;
        const int peak_mph = static_cast<int>(review_.peak * .621371 + .5);
        const int ceiling = peak_mph > 60 ? ((peak_mph + 19) / 20) * 20 : 60;
        const unsigned time_step = review_.trace.duration > 10000 ? 10000 : 2000;
        const unsigned window = review_.trace.duration
            ? ((review_.trace.duration + time_step - 1) / time_step) * time_step : 10000;
        for (int i = 0; i <= 2; ++i) {
            fill(out, X, Y + i * H / 2, W, 1, Grid);
            snprintf(text, sizeof text, "%d", ceiling - ceiling * i / 2);
            line(out, X - 50, Y + i * H / 2 - 14, 47, 28, text, 0);
            snprintf(text, sizeof text, "%u s", window * unsigned(i) / 2000);
            line(out, X + i * (W - 28) / 2, 350, 63, 34, text, 0);
        }
        int last_x = X, last_y = Y + H;
        if (review_.elapsed) {
            for (const RunTrace::Sample& sample : review_.trace.samples) {
                if (!sample.milliseconds) continue;
                const int x = X + int(sample.milliseconds * W / window);
                const int sample_y = Y + H - static_cast<int>(sample.kph * .621371 * H / ceiling + .5);
                const int y = sample_y < Y ? Y : sample_y;
                traceLine(out, last_x, last_y, x, y, Cyan);
                last_x = x;
                last_y = y;
            }
        } else {
            line(out, X + 18, Y, W - 36, H, "Complete a run to see its trace", 0);
        }
        line(out, 845, 111, 365, 40, "Run results", 2);
        const unsigned values[] = {review_.split, review_.elapsed ? review_.elapsed : records_.last_ms};
        const char* const names[] = {"0-30 mph", "0-60 mph"};
        for (unsigned i = 0; i < 2; ++i) {
            const int y = 158 + 48 * int(i);
            line(out, 845, y, 145, 38, names[i], 1);
            strcpy(text, "--");
            if (values[i]) {
                lt_format_seconds(values[i], text, 24);
                strcat(text, " s");
            }
            line(out, 1010, y, 196, 38, text, 2);
        }
        if (review_.elapsed) {
            snprintf(text, sizeof text, "Peak %.0f mph  |  Gap %u ms", review_.peak * .621371, review_.gap);
            line(out, 845, 262, 362, 39, text, 0);
            const char* source = sourceName(review_.source);
            snprintf(text, sizeof text, "%s%s%s", *source ? source : "Source unknown",
                     review_.best ? "  |  New best" : "", review_.saved ? "" : "  |  Unsaved");
            line(out, 845, 312, 362, 39, text, 0);
        } else if (records_.last_ms) line(out, 845, 262, 362, 44, "Last saved result", 0);
        line(out, 52, 430, 1176, 40, "Closed course   |   Estimates from vehicle speed   |   Trace starts at the last standstill sample", 0);
    }
}

void View::drawOptions(uint32_t* out) const {
    static const char* const names[]={"Shift point off","5,800 RPM","6,000 RPM","6,250 RPM","6,500 RPM","6,700 RPM","Reset session high"};
    fill(out,790,12,448,456,0xff28201bu);
    fill(out,790,12,4,456,0xffda9d4cu);
    line(out,820,20,390,44,"Shift View options",2);
    for(unsigned i=0;i<7;++i) {
        const int y=72+int(i)*54;
        if(i==cursor_) fill(out,806,y,418,50,0xff805335u);
        if(i==selected_) fill(out,815,y+16,5,18,0xff35c5e9u);
        line(out,837,y,370,50,names[i],1);
    }
}

bool View::draw(uint32_t* out) {
    if (!dirty_ || !out || deck_art_size<4) return false;
    if (details_) {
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
