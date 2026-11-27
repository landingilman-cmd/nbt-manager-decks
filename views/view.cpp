#include "view.hpp"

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
    return value.valid && value.sampled_ms && value.sampled_ms<=now && now-value.sampled_ms<age;
}

const char* sourceName(int source) {
    switch (source) {
        case DECK_LINK_HSFZ: return "HSFZ";
        case DECK_LINK_MIXED: return "HSFZ + CDS";
        case DECK_LINK_MOST: return "MOST";
        case DECK_LINK_CDS: return "CDS";
        default: return "";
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
      saved_(true), images_(), labels_(), path_(), records_() {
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
        dirty_=true;
    }
}

void View::label(unsigned slot,const char* value) {
    if (slot<4 && strcmp(labels_[slot],value)) {
        snprintf(labels_[slot],sizeof labels_[slot],"%s",value);
        dirty_=true;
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
    last_=data;
    now_=now_ms;
    switch (app_) {
        case App::Drive: drive(); break;
        case App::Sprint: sprint(); break;
        case App::Warmup: warmup(); break;
        case App::Shift: shift(); break;
    }
}

void View::drive() {
    const DeckReading* signals[]={&last_.rpm,&last_.speed_kph,&last_.boost_psi,&last_.ethanol_pct,&last_.oil_c};
    const unsigned ages[]={750u,750u,2500u,6500u,3500u};
    static const char* const names[]={"RPM","Speed","Boost","Active ethanol","Oil temperature"};
    bool ok[5];
    unsigned count=0,missing=0;
    for (unsigned i=0;i<5;++i) {
        ok[i]=available(*signals[i],now_,ages[i]);
        if (ok[i]) ++count;
        else missing=i;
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
    for (unsigned i=2;i<5;++i) {
        strcpy(reading,"--");
        if (ok[i]) {
            double value=signals[i]->value;
            if (i==2 && value>-.05 && value<.05) value=0;
            if (i==4) value=value*1.8+32;
            snprintf(reading,sizeof reading,"%.*f",i==3?0:1,value);
        }
        label(i-2,reading);
    }
    const bool recent=last_.updated_ms && last_.updated_ms<=now_ && now_-last_.updated_ms<2500u;
    const char* source=recent ? sourceName(last_.transport) : "";
    const char* divider=*source ? "  |  " : "";
    char status[96];
    if (count==4) snprintf(status,sizeof status,"%s%s%s unavailable",source,divider,names[missing]);
    else if (count) snprintf(status,sizeof status,"%s%s%u / 5 readings live",source,divider,count);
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
    const bool ethernet = mixed || last_.transport == DECK_LINK_HSFZ;
    image(51,59001u+(!last_.updated_ms ? 0 : !current ? 4 : local ? 3 : ethernet ? 2 : 1));
    const bool cds=local && last_.transport==DECK_LINK_CDS;
    label(0,mixed ? "HSFZ + CDS" : cds ? "CDS  |  Vehicle data" : "");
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

void View::clearRun() {
    lt_init(&timer_);
    best_=false; saved_=true;
    trace_.reset();
}

void View::acceptSpeed(uint64_t sampled,int kph) {
    if (last_speed_ms_ && sampled-last_speed_ms_>=DRIVE_STALE_MS)
        lt_update(&timer_,last_speed_ms_+1,-1);
    last_speed_ms_=sampled;
    const int event=lt_update(&timer_,sampled,kph);
    if (event==LT_EV_STARTED) { trace_.reset(); best_=false; saved_=true; }
    if (timer_.state==LT_RUNNING || event==LT_EV_FINISHED) trace_.record(sampled,kph);
    if (event==LT_EV_FINISHED && timer_.result_ms) {
        best_=lt_is_better(timer_.result_ms,records_.best_ms);
        records_=withFinishedRun(records_,timer_.result_ms);
        saved_=path_[0] && saveLaunchRecords(path_,records_);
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
    if (!live) status=speed.valid && speed.sampled_ms && !fresh ? Stale : Waiting;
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
    if (live) progress=timer_.state==LT_DONE ? kSprintProgressSteps : sprintSpeedSteps(int(speed.value+.5),kSprintProgressSteps);
    image(52,kSprintProgress+progress);
    char reading[12]="-";
    if (live && (timer_.state==LT_RUNNING || timer_.state==LT_ARMED || timer_.state==LT_DONE))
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
        if (!options_) return true;
        options_=false; dirty_=true;
        return false;
    }
    if (app_!=App::Shift) return false;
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
            now_=now_ms;
            shift();
        }
        dirty_=true;
    }
    return false;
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
    if (options_) drawOptions(out);
    dirty_=false;
    return true;
}
}
