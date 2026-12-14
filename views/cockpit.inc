// Cockpit overview. Render directly into the existing 1280 x 480 surface.
// No extra textures, heap allocations, threads or additional vehicle channels.
namespace {
constexpr uint32_t Night = 0xff100a06u;
constexpr uint32_t Silver = 0xffe6d4c0u;
constexpr uint32_t Aqua = 0xffffe44eu;
constexpr uint32_t Amber = 0xff58acffu;
constexpr uint32_t Iris = 0xffff95a8u;
constexpr int HubX = 640, HubY = 240;
constexpr int Edge = 231;
constexpr int Sweep = 130*16;

uint32_t mixInk(uint32_t a, uint32_t b, unsigned weight) {
    if (weight >= 255) return b;
    return over(a, (b & 0xffffffu) | (weight << 24));
}

int captionWidth(const char* text, unsigned font) {
    int width=0;
    for (;*text;++text) if (*text >= 32 && *text < 127)
        width+=sprite(FontBase+100*font+*text-32).w;
    return width;
}

void centered(uint32_t* out, int x, int y, int maxWidth, const char* text, unsigned font, uint32_t color) {
    while (font && captionWidth(text,font)>maxWidth) --font;
    int w=captionWidth(text,font);
    if (w>maxWidth) w=maxWidth;
    line(out,x-w/2,y-21,w,42,text,font,color);
}

void centeredNumber(uint32_t* out,int y,int width,const char* text,int size,uint32_t color) {
    for (;size>=0;--size) {
        int w=0;
        for (auto p=text;*p;++p) w+=digitShape(*p,size).width;
        if (w<=width) {
            number(out, HubX-w/2, y, w, text, size, color);
            break;
        }
    }
}

// A quarter of the dial is sufficient for both halves of the instrument.
// Cache the subpixel radius and angle once. The per-frame pass uses integer
// math for the needle, progress, major and minor marks.
struct PolarPoint { unsigned short r, a; };
struct DialAtlas {
    PolarPoint quarter[Edge+1][Edge+1];
    uint32_t face[(Edge+1)*8];
    bool ready;
    void prepare() {
        if (ready) return;
        for (int y=0; y<=Edge; ++y) for (int x=0; x<=Edge; ++x) {
            auto& p=quarter[y][x];
            p.r=static_cast<unsigned short>(sqrt(double(x*x+y*y))*8+.5);
            p.a=static_cast<unsigned short>(x ? atan2(double(x),double(y))*916.732472+.5 : 0);
        }
        for (int r=0;r<(Edge+1)*8;++r) {
            uint32_t ink;
            if (r<1150) ink=mixInk(0xff100b07u,0xff271910u,r*r/6400);
            else if (r<1376) ink=mixInk(0xff24170fu,0xff140f0au,(r-1150)*255/226);
            else if (r<1584) ink=0xff140f0au;
            else if (r<1672) ink=0xff2e2117u;
            else if (r<1712) ink=0xff120c09u;
            else if (r<1736) ink=mixInk(0xff735e48u,0xff221913u,(r-1712)*10);
            else if (r<1808) ink=mixInk(0xff403126u,0xff0b0805u,(r-1736)*3);
            else ink=Night;
            if (r>=1368 && r<1376) ink=0xff38291eu;
            if (r>=1808 && r<1816) ink=0xff3f3024u;
            face[r]=ink;
        }
        ready=true;
    }
};
static DialAtlas atlas = {};

struct DialTheme { uint32_t start, finish; };
void dial(uint32_t* out, double fraction, bool valid, int minimum, int increment,
          int divisions, DialTheme colors, double marker=-1.) {
    atlas.prepare();
    const int value=valid ? int((fraction<=0 ? 0 : fraction>=1 ? 1 : fraction)*2*Sweep+.5) : -2048;
    const int pin=marker>=0 && marker<=1 ? int(marker*2*Sweep+.5) : -1024;
    const int period=2*Sweep/divisions;
    uint32_t active[261];
    for (int k=0;k<=260;++k) active[k]=mixInk(colors.start,colors.finish,k*255/260);
    for (int dy=-Edge;dy<=Edge;++dy) {
        const PolarPoint* row=atlas.quarter[dy<0?-dy:dy];
        uint32_t* dst=out+(HubY+dy)*View::Width+HubX;
        for (int dx=-Edge;dx<=Edge;++dx) {
            const auto& p=row[dx<0?-dx:dx];
            const int r=p.r;
            if (r>Edge*8) continue;
            uint32_t color=atlas.face[r];
            if (r>=1368 && r<1712) {
                const int angle=dy>0 ? 2880-p.a : p.a;
                const int pos=Sweep+(dx<0?-angle:angle);
                if (pos>=0 && pos<=2*Sweep) {
                    const uint32_t accent=active[pos/16];
                    const int delta=pos>value ? pos-value : value-pos;
                    if (r>=1584 && r<1672) {
                        color=pos<=value ? mixInk(accent,Ice,(r-1584)*7/8) : 0xff423021u;
                        if (pos<=value && r>=1656) color=mixInk(accent,Ice,128);
                    } else if (pos<=value && r>=1496 && r<1584) {
                        color=mixInk(color,accent,(r-1496)/2);
                    }
                    int tick=pos%period;
                    if (tick>period/2) tick=period-tick;
                    int minor=tick%(period/5);
                    if (minor>period/10) minor=period/5-minor;
                    if (r>=1392 && r<1568 && tick<11)
                        color=mixInk(color,Ice,(11-tick)*45);
                    else if (r>=1488 && r<1568 && minor<6)
                        color=mixInk(color,Silver,(6-minor)*44);
                    if (delta<160 && r>1400)
                        color=mixInk(color,accent,((160-delta)*(160-delta))>>8);
                } else if (r>=1584 && r<1672) color=0xff140e09u;
                if (pin>=0 && r>1500 && abs(pos-pin)<12) color=Gold;
                if (valid && r>=1370) {
                    const int delta=abs(pos-value);
                    const int extent=6+(r-1370)/12;
                    if (delta<extent+5) color=mixInk(color,0xfffcfeffu,(extent+5-delta)*54);
                }
            }
            dst[dx]=color;
        }
    }
    for (int i=0;i<=divisions;++i) {
        const double theta=(-130.+260.*i/divisions)*.0174532925199433;
        char label[14]; snprintf(label,sizeof label,"%d",minimum+increment*i);
        const int radius=increment>10 ? 151 : 154;
        centered(out,HubX+int(round(radius*sin(theta))),HubY-int(round(radius*cos(theta))),62,
                 label,0,valid && value>=i*2*Sweep/divisions ? Ice : Muted);
    }
}

void cockpitBase(uint32_t* out,const char* title,const char* status,bool good,const char* action) {
    for (int y=0;y<View::Height;++y) {
        const int f=240-abs(240-y);
        const uint32_t color=mixInk(Night,0xff24170du,f*7/8);
        fill(out,0,y,View::Width,1,color);
    }
    // Hairline rails leave a full-height cutout for the central gauge.
    for (int i=0;i<2;++i) {
        const int x=i?897:46;
        fill(out,x,72,337,1,Rule);
        fill(out,x,408,337,1,Rule);
    }
    slant(out,47,30,9,20,Aqua);
    slant(out,60,30,9,20,Blue);
    slant(out,73,30,9,20,Coral);
    line(out,102,13,280,54,title,1,Ice);
    const uint32_t tone=good?Mint:Gold;
    fill(out,900,35,9,9,tone);
    line(out,923,16,320,47,status,0,tone);
    line(out,47,419,339,41,"Options    /    Display",0,Muted);
    line(out,899,419,346,41,action,0,Silver);
}

void pod(uint32_t* out,int x,const char* label,const char* reading,const char* unit,
         const char* footer,uint32_t accent) {
    fill(out,x,72,65,3,accent);
    line(out,x,92,336,43,label,1,accent);
    int end=number(out,x,183,255,reading,1,reading[0]=='-' && reading[1]=='-'?Muted:Ice);
    line(out,end+12,175,93,43,unit,1,Silver);
    line(out,x,344,338,52,footer,1,Silver);
}

void hub(uint32_t* out,const char* title,const char* value,const char* unit,
         const char* sub,const char* scale,uint32_t accent) {
    centered(out,HubX,137,190,title,0,accent);
    const int tier=strlen(value)<=3 ? 3 : 1;
    centeredNumber(out,218,244,value,tier,Ice);
    centered(out,HubX,284,230,unit,1,Silver);
    fill(out,HubX-68,314,136,1,Rule);
    centered(out,HubX,350,207,sub,2,Ice);
    centered(out,HubX,390,204,scale,0,accent);
}
}

void View::cockpitGraph(uint32_t* out,const History& series,int x,int y,int w,int h,
                        unsigned interval,double floorRange,uint32_t ink) const {
    bool any=false;
    double lo=0,hi=0;
    const History::Bucket* bins[History::Capacity];
    for (unsigned i=0;i<History::Capacity;++i) {
        const unsigned back=(History::Capacity-1-i)*interval;
        bins[i]=back>now_?nullptr:series.at(now_-back,interval);
        const auto* b=bins[i];
        if (!b) continue;
        if (!any || b->low<lo) lo=b->low;
        if (!any || b->high>hi) hi=b->high;
        any=true;
    }
    fill(out,x,y+h+2,w,1,Rule);
    if (!any) {
        line(out,x,y,w,h,"Awaiting samples",0,Muted);
        return;
    }
    if (hi-lo < floorRange) {
        lo=(lo+hi-floorRange)*.5;
        hi=lo+floorRange;
    }
    const auto ordinate=[&](double raw) { return y+h-int((raw-lo)*h/(hi-lo)+.5); };
    for (int k=0;k<=4;++k) fill(out,x+w*k/4,y,1,h+1,Rule);
    for (int k=0;k<2;++k) fill(out,x,y+k*h/2,w,1,Rule);
    int px=0,py=0;
    for (unsigned i=0;i<History::Capacity;++i) {
        const auto* b=bins[i];
        if (!b) { px=0; continue; }
        const int xx=x+i*w/(History::Capacity-1), yy=ordinate(b->latest);
        if (px && b->joins_previous) {
            for (int u=px;u<xx;++u) {
                const int first=py+(yy-py)*(u-px)/(xx-px);
                for (int v=first;v<=y+h;++v) {
                    uint32_t& dst=out[v*Width+u];
                    dst=mixInk(dst,ink,12+(y+h-v)*78/h);
                }
            }
            traceLine(out,px,py,xx,yy,ink);
        }
        traceLine(out,xx,ordinate(b->high),xx,ordinate(b->low),ink);
        if (i==History::Capacity-1) {
            fill(out,xx-3,yy-3,7,7,ink);
            fill(out,xx-1,yy-1,3,3,Ice);
        }
        px=xx;py=yy;
    }
}

void View::drawCockpit(uint32_t* out) const {
    const bool rpmOK=available(last_.rpm,now_,DRIVE_STALE_MS) && last_.rpm.value>=0 && last_.rpm.value<=16384;
    const bool speedOK=available(last_.speed_kph,now_,DRIVE_STALE_MS) &&
                       last_.speed_kph.value>=0 && last_.speed_kph.value<=255;
    const int rpm=rpmOK ? int(last_.rpm.value+.5) : 0;
    const int factor=rpm>16000 ? 3 : rpm>8000 ? 2 : 1;
    const double fraction=rpm/(8000.*factor);
    const bool oilOK=available(thermalReading(last_.oil_c),now_,BD_TEMP_STALE_MS);
    const bool boostOK=available(last_.boost_psi,now_,2500);
    const DialTheme ocean={0xffff7629u,Aqua}, flame={0xff53dbfbu,0xff7260ffu};
    char text[72], left[48], right[48], road[16]="--", engine[16]="--", oil[16]="--";
    if (speedOK) snprintf(road,sizeof road,"%.0f",speed(last_.speed_kph.value));
    if (rpmOK) snprintf(engine,sizeof engine,"%d",rpm);
    if (oilOK) snprintf(oil,sizeof oil,"%.0f",degrees(last_.oil_c.value));
    constexpr int L=47, R=900, plotW=327;
    if (app_==App::Drive) {
        const unsigned count=unsigned(rpmOK)+speedOK+oilOK+boostOK;
        const char* source=sourceName(last_.transport);
        if (count) snprintf(text,sizeof text,"%u of 4 live   /   %s",count,*source ? source : "Vehicle");
        else snprintf(text,sizeof text,"%s",labels_[3]);
        cockpitBase(out,"Drive View",text,count==4,"Turn for live traces    >");
        dial(out,fraction,rpmOK,0,factor,8,ocean);
        if (rpmOK) formatRpm(text,sizeof text,rpm," RPM");
        else strcpy(text,"No RPM");
        hub(out,"ROAD SPEED",road,speedUnit(),text,"Dial x 1,000",Aqua);
        if (boostOK || !rpmOK) {
            const auto boostText=[&](char* dest,double psi) {
                const double raw=pressure(psi);
                snprintf(dest,32,"%.*f",metric()?2:1,fabs(raw)<(metric()?.005:.05) ? 0.0 : raw);
            };
            strcpy(left,"--");
            if (boostOK) boostText(left,last_.boost_psi.value);
            strcpy(text,"Awaiting diagnostics");
            if (peak_.boost.valid) {
                boostText(right,peak_.boost.value);
                snprintf(text,sizeof text,"Peak   %s %s",right,boostUnit());
            }
            pod(out,L,"Boost pressure",left,boostUnit(),text,Aqua);
            cockpitGraph(out,history_[0],L,248,plotW,75,500,4,Aqua);
        } else {
            double high=rpm;
            for (unsigned i=0; i<History::Capacity && 500*i<=now_; ++i) {
                const auto* b=history_[1].at(now_-i*500,500);
                if (b && b->high>high) high=b->high;
            }
            snprintf(left,sizeof left,"%.0f",floor(high+.5));
            pod(out,L,"30 s high",left,"RPM","Boost unavailable",Aqua);
            cockpitGraph(out,history_[1],L,248,plotW,75,500,1000,Aqua);
        }
        const auto& temps=history_[3];
        // Only compare actual observations from the same uninterrupted feed.
        // Oil can arrive much less often than speed, so some bins are empty.
        const History::Bucket* first=nullptr;
        unsigned span=0;
        for (unsigned i=0;i<History::Capacity;++i) {
            const unsigned back=500*i;
            if (now_<back) break;
            const auto* b=temps.at(now_-back,500);
            if (!b) continue;
            if (b->source!=last_.oil_c.source) break;
            const uint64_t when=(b->time-1)*500+b->sample_offset_ms;
            if (when>last_.oil_c.sampled_ms) break;
            const uint64_t elapsed=last_.oil_c.sampled_ms-when;
            if (elapsed>30000) break;
            if (elapsed>=5000) { first=b; span=static_cast<unsigned>(elapsed); }
            if (!b->joins_previous) break;
        }
        strcpy(text,"No fresh reading");
        if (oilOK && first) {
            const int delta=int(round(degrees(last_.oil_c.value))-round(degrees(first->latest)));
            snprintf(text,sizeof text,"%s%d %s   /   %.1f s change",delta>0?"+":"",delta,tempUnit(),span/1000.);
        } else if (oilOK) strcpy(text,"Collecting history");
        pod(out,R,"Engine oil",oil,tempUnit(),text,Amber);
        cockpitGraph(out,temps,R,248,plotW,75,500,5,Amber);
    } else if (app_==App::Shift) {
        const unsigned target=ShiftViewState::target(selected_);
        const unsigned stage=ShiftViewState::stage(rpmOK?rpm:-1,selected_);
        cockpitBase(out,"Shift View",labels_[0],rpmOK && speedOK,"Turn for RPM trace    >");
        dial(out,fraction,rpmOK,0,factor,8,stage>=6?flame:ocean,target?target/(8000.*factor):-1.);
        strcpy(text,"Peak  --");
        if (shift_.peak()>=0) snprintf(text,sizeof text,"Peak  %d",shift_.peak());
        hub(out,"ENGINE",engine,"RPM",text,"Dial x 1,000",stage==8?Coral:Aqua);
        pod(out,L,"Road speed",road,speedUnit(),"Last 30 seconds",Aqua);
        cockpitGraph(out,history_[1],L,248,plotW,75,500,10,Aqua);
        strcpy(right,"--");
        if (target) snprintf(right,sizeof right,"%u",target);
        pod(out,R,"Shift point",right,"RPM",labels_[2],Gold);
        for (unsigned i=0;i<8;++i) {
            const uint32_t color=i<4 ? Aqua : i<6 ? Blue : i==6 ? Gold : Coral;
            slant(out,R+40*i,258,29,44,i<stage?color:Rule);
        }
        if (target && rpmOK) snprintf(text,sizeof text,"%u of 8 lights",stage);
        else strcpy(text,target?"No RPM signal":"Lights off");
        line(out,R,306,330,38,text,0,Muted);
        fill(out,L,419,337,43,Night);
        line(out,L,419,337,42,"Press for shift settings",0,Silver);
    } else if (app_==App::Warmup) {
        const DeckReading fluids[]={thermalReading(last_.oil_c),thermalReading(last_.coolant_c),thermalReading(last_.trans_c)};
        const char* trends[]={"Collecting","Rising","Steady","Cooling"};
        unsigned n=0;
        for (const auto& f: fluids) if (available(f,now_,BD_TEMP_STALE_MS)) ++n;
        const bool oilOnly=n==1 && oilOK;
        if (oilOnly) strcpy(text,"Only oil data available");
        else snprintf(text,sizeof text,"%u of 3 live   /   %s",n,n?sourceName(last_.transport):"Waiting");
        cockpitBase(out,"Warm-up View",text,n==3,"Turn for thermal history    >");
        const int scale=metric()?30:50;
        const int minTemp=-40;
        dial(out,(degrees(oilOK?fluids[0].value:0)-minTemp)/(scale*8),oilOK,minTemp,scale,8,flame);
        const auto& capture=thermal_capture_[0][thermal_source_[0]];
        strcpy(text,"Peak  --");
        if (capture.sampled) snprintf(text,sizeof text,"Peak  %.0f %s",degrees(capture.peak_c),tempUnit());
        hub(out,"ENGINE OIL",oil,tempUnit(),oilOnly?"Oil only":text,oilOK?trends[trends_[0].result()]:"No signal",Amber);
        if (oilOnly && capture.sampled) {
            // Retain useful information without suggesting the missing sensors
            // are present. The initial reading and peak share the oil source.
            snprintf(left,sizeof left,"%.0f",degrees(capture.first_c));
            snprintf(right,sizeof right,"%.0f",degrees(capture.peak_c));
            pod(out,L,"Oil at start",left,tempUnit(),"2 min oil history",Aqua);
            cockpitGraph(out,history_[0],L,248,plotW,75,2000,8,Aqua);
            pod(out,R,"Oil peak",right,tempUnit(),"Change since start",Amber);
            const int delta=int(round(degrees(fluids[0].value))-round(degrees(capture.first_c)));
            snprintf(text,sizeof text,"%s%d %s",delta>0?"+":"",delta,tempUnit());
            fill(out,R,241,330,1,Rule);
            line(out,R,260,330,62,text,2,Amber);
            fill(out,R,326,330,1,Rule);
            return;
        }
        for (int i=1;i<=2;++i) {
            const int x=i==1?L:R;
            const uint32_t ink=i==1?Aqua:Iris;
            const bool live=available(fluids[i],now_,BD_TEMP_STALE_MS);
            strcpy(left,"--");
            if (live) snprintf(left,sizeof left,"%.0f",degrees(fluids[i].value));
            const auto& c=thermal_capture_[i][thermal_source_[i]];
            if (live && c.sampled) snprintf(text,sizeof text,"%s   /   Peak %.0f %s",trends[trends_[i].result()],degrees(c.peak_c),tempUnit());
            else strcpy(text,images_[80+i]==59035?"Diagnostics only":"No fresh reading");
            pod(out,x,i==1?"Coolant":"Transmission",left,tempUnit(),text,ink);
            cockpitGraph(out,history_[i],x,248,plotW,75,2000,8,ink);
        }
    } else {
        const char* states[]={"Waiting for speed","Awaiting standstill","Armed at standstill","Measuring",
                              "Complete","New best","Interrupted","Speed stale","Unsaved"};
        const unsigned state=images_[51]-kSprintStatus;
        cockpitBase(out,"Sprint Timer",state<=Unsaved ? states[state] : states[0],
                    speedOK && state!=Unsaved && state!=Aborted,"Turn for run review    >");
        const bool done=timer_.state==LT_DONE;
        const bool running=timer_.state==LT_RUNNING;
        const unsigned ms=lt_elapsed(&timer_,now_);
        const double mph=speedOK ? last_.speed_kph.value*.621371 : 0;
        dial(out,done?1:mph/60.,done || (speedOK && (running || timer_.state==LT_ARMED)),0,10,6,ocean);
        strcpy(left,"--");
        if (done || (speedOK && (running || timer_.state==LT_ARMED))) lt_format_seconds(ms,left,sizeof left);
        snprintf(text,sizeof text,"%s %s",road,speedUnit());
        hub(out,"0-60 MPH",left,"seconds",text,"Estimated",Aqua);
        const unsigned split=running || done ? timer_.split30_ms : review_.split;
        const unsigned last=done || running ? timer_.result_ms : review_.elapsed;
        strcpy(left,"--"); strcpy(right,"--");
        if (split) lt_format_seconds(split,left,sizeof left);
        if (records_.best_ms) lt_format_seconds(records_.best_ms,right,sizeof right);
        strcpy(text,"30-60 mph    --");
        if (split && last>split) {
            char value[16]; lt_format_seconds((last/10-split/10)*10,value,sizeof value);
            snprintf(text,sizeof text,"30-60 mph    %s s",value);
        }
        pod(out,L,running || done ? "0-30 mph" : "Last 0-30 mph",left,"s",text,Aqua);
        strcpy(text,"Latest    --");
        if (records_.last_ms) {
            char value[16]; lt_format_seconds(records_.last_ms,value,sizeof value);
            snprintf(text,sizeof text,"Latest    %s s",value);
        }
        pod(out,R,"Personal best",right,"s",text,Gold);
        line(out,L,254,334,48,"Closed course only",1,Muted);
        if (records_.best_ms && records_.last_ms>=records_.best_ms) {
            const unsigned delta=records_.last_ms/10-records_.best_ms/10;
            snprintf(text,sizeof text,"Vs. best   +%u.%02u s",delta/100,delta%100);
            line(out,R,254,334,48,text,1,Muted);
        }
        fill(out,L,326,327,1,Rule);
        fill(out,R,326,327,1,Rule);
    }
}
