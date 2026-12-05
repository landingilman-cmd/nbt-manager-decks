#include "screen.hpp"
#include "art/bank.hpp"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace chassis {
namespace {
using art::Sprite;
constexpr uint32_t rgb(unsigned r,unsigned g,unsigned b) { return 0xff000000u | (b<<16) | (g<<8) | r; }
constexpr uint32_t ink=rgb(30,23,36), muted=rgb(80,64,94);
constexpr uint32_t paper=rgb(241,234,249), light=rgb(224,201,248), rule=rgb(179,162,192);
constexpr uint32_t bar=rgb(24,20,29);
struct Recorded { short wheel10, ay100, lf, lr; };
const Recorded recorded[] = {
#include "replay.inc"
};
constexpr int last = sizeof(recorded)/sizeof(recorded[0])-1;

int clamp(int v,int low,int high) { return v<low?low:v>high?high:v; }
uint32_t blend(uint32_t dst,uint32_t src,unsigned a) {
    if (a==255) return src|0xff000000u;
    const unsigned b=255-a;
    return rgb(((src&255)*a+(dst&255)*b+127)/255,
               (((src>>8&255)*a+(dst>>8&255)*b+127)/255),
               (((src>>16&255)*a+(dst>>16&255)*b+127)/255));
}
void rect(uint32_t* pixels,int x,int y,int w,int h,uint32_t color) {
    for(int row=clamp(y,0,Height);row<clamp(y+h,0,Height);++row) {
        uint32_t* at=pixels+row*Width+clamp(x,0,Width);
        uint32_t* end=pixels+row*Width+clamp(x+w,0,Width);
        while(at<end) *at++=color;
    }
}
uint32_t pixelOver(const Sprite& s,int x,int y,uint32_t dst,unsigned opacity) {
    if(x<0 || y<0 || x>=s.w || y>=s.h) return dst;
    const uint32_t src=s.palette[s.pixels[y*s.w+x]];
    const unsigned alpha=((src>>24)*opacity+127)/255;
    return alpha?blend(dst,src,alpha):dst;
}
// Sample a rotating edge against the actual panel to preserve its translucent boundary.
uint32_t rotatedPixel(const Sprite& s,double u,double v,uint32_t dst,unsigned opacity) {
    const int x=(int)floor(u),y=(int)floor(v);
    const unsigned a=(unsigned)((u-x)*255+.5),b=(unsigned)((v-y)*255+.5);
    const uint32_t top=blend(pixelOver(s,x,y,dst,opacity),pixelOver(s,x+1,y,dst,opacity),a);
    const uint32_t bottom=blend(pixelOver(s,x,y+1,dst,opacity),pixelOver(s,x+1,y+1,dst,opacity),a);
    return blend(top,bottom,b);
}
// Inverse rotation keeps the source art aligned with a fixed pivot (screen coordinates).
void sprite(uint32_t* frame,const Sprite& s,int x,int y,double ax=0,double ay=0,
            double rad=0,unsigned opacity=255) {
    const double sn=sin(rad), cs=cos(rad);
    const double cx=x+ax,cy=y+ay;
    const double midx=cx+cs*(s.w*.5-ax)-sn*(s.h*.5-ay);
    const double midy=cy+sn*(s.w*.5-ax)+cs*(s.h*.5-ay);
    const double spanx=(fabs(cs)*s.w+fabs(sn)*s.h)*.5;
    const double spany=(fabs(sn)*s.w+fabs(cs)*s.h)*.5;
    const int left=clamp((int)floor(midx-spanx),0,Width),right=clamp((int)ceil(midx+spanx),0,Width);
    const int top=clamp((int)floor(midy-spany),0,Height),bottom=clamp((int)ceil(midy+spany),0,Height);
    for(int row=top;row<bottom;++row) {
        double u=ax+cs*(left+.5-cx)+sn*(row+.5-cy);
        double v=ay-sn*(left+.5-cx)+cs*(row+.5-cy);
        for(int col=left;col<right;++col,u+=cs,v-=sn) {
            if(u<0 || v<0 || u>=s.w || v>=s.h) continue;
            uint32_t& dst=frame[row*Width+col];
            dst=rad==0?pixelOver(s,(int)u,(int)v,dst,opacity):rotatedPixel(s,u-.5,v-.5,dst,opacity);
        }
    }
}
enum Align { Left, Center, Right };
// The common baseline is baked into every 60-pixel glyph. Text has no platform font dependency.
void text(uint32_t* frame,int x,int y,int size,uint32_t color,const char* s,Align align=Left) {
    const double scale=size/60.0;
    double pen=x, length=0;
    for(const unsigned char* p=(const unsigned char*)s;*p;++p) length+=art::glyph(*p).advance*scale;
    if(align!=Left) pen-=align==Right?length:length*.5;
    for(const unsigned char* p=(const unsigned char*)s;*p;++p) {
        const art::Glyph& g=art::glyph(*p);
        const int start=(int)round(pen),w=(int)round(g.w*scale),h=(int)round(g.h*scale);
        for(int row=0;row<h;++row) {
            if(y+row<0 || y+row>=Height) continue;
            const double fy=fmax(0,(row+.5)/scale-.5);
            const int sy=clamp((int)fy,0,g.h-1), ny=clamp(sy+1,0,g.h-1);
            const double wy=fmin(1,fy-sy);
            for(int col=0;col<w;++col) {
                if(start+col<0 || start+col>=Width) continue;
                const double fx=fmax(0,(col+.5)/scale-.5);
                const int sx=clamp((int)fx,0,g.w-1),nx=clamp(sx+1,0,g.w-1);
                const double wx=fmin(1,fx-sx);
                const double top=g.alpha[sy*g.w+sx]*(1-wx)+g.alpha[sy*g.w+nx]*wx;
                const double bottom=g.alpha[ny*g.w+sx]*(1-wx)+g.alpha[ny*g.w+nx]*wx;
                const unsigned a=(unsigned)(top*(1-wy)+bottom*wy+.5);
                if(a) { uint32_t& dst=frame[(y+row)*Width+start+col]; dst=blend(dst,color,a); }
            }
        }
        pen+=g.advance*scale;
    }
}
bool changed(const Reading& a,const Reading& b) {
    return a.valid!=b.valid || (a.valid && a.value!=b.value);
}
void value(uint32_t* frame,int x,int y,int size,const Reading& r,const char* fmt,const char* missing) {
    char label[48];
    if(r.valid) snprintf(label,sizeof label,fmt,r.value);
    else snprintf(label,sizeof label,"%s",missing);
    text(frame,x,y,r.valid?size:23,r.valid?ink:muted,label,Center);
}
void render(uint32_t* frame,const Signals& data,bool replay,bool playing,int index,bool grant) {
    for(int y=0;y<Height;++y) {
        const uint32_t upper=rgb(237,228,247),lower=rgb(224,211,238);
        const uint32_t color=(y<72||y>=416)?bar:blend(upper,lower,(y-72)*255/344);
        rect(frame,0,y,Width,1,color);
    }
    rect(frame,0,70,Width,2,rgb(150,121,179));
    text(frame,38,12,39,paper,"Chassis View");
    rect(frame,288,20,1,30,rgb(104,90,115));
    text(frame,311,22,21,light,"F36 \xb7 440i Gran Coup\xe9");
    text(frame,1242,7,25,paper,replay?"Laguna Seca":"Live telemetry",Right);
    text(frame,1242,41,17,light,replay?"1963 Corvette Grand Sport  /  Replay":"BMW F36  /  NBT Manager",Right);
    rect(frame,431,93,1,300,rule); rect(frame,848,93,1,300,rule);
    text(frame,40,90,26,ink,"Steering angle");
    text(frame,456,90,26,ink,"Suspension travel");
    text(frame,875,90,26,ink,"Lateral acceleration");

    const double pi=3.141592653589793;
    for(int i=-12;i<=12;++i) {
        const double angle=i*pi/24;
        const int len=i%3==0?9:5;
        for(int r=75;r<75+len;++r)
            rect(frame,221+(int)round(sin(angle)*r),221-(int)round(cos(angle)*r),2,2,muted);
    }
    sprite(frame,art::wheel,221-art::wheel.w/2,221-art::wheel.h/2,
           art::wheel.w*.5,art::wheel.h*.5,data.steering_deg.valid?-data.steering_deg.value*pi/180:0,
           data.steering_deg.valid?255:100);
    if(replay && data.steering_deg.valid) {
        char label[40]; snprintf(label,sizeof label,"%.1f\xb0%s",fabs(data.steering_deg.value),
            data.steering_deg.value>0?" L":data.steering_deg.value<0?" R":"");
        text(frame,221,326,55,ink,label,Center);
    } else value(frame,221,data.steering_deg.valid?326:349,55,data.steering_deg,"%+.1f\xb0","No fresh value");

    // The replay plots the recorded left-side displacement with equal amplification at each axle.
    // Only a valid pair can pose the body; a missing axle never implies zero deflection.
    const bool travel=data.front_mm.valid && data.rear_mm.valid;
    const double f=travel?-data.front_mm.value*.925:0, r=travel?-data.rear_mm.value*.925:0;
    const double pitch=asin(fmax(-1.0,fmin(1.0,(r-f)/217.45)));
    const int carX=640-art::body.w/2,carY=141;
    const int shellY=carY+(int)round((f+r)*.5-9.6);
    rect(frame,carX+9,carY+146,374,1,rule);
    sprite(frame,art::wells,carX,shellY,190.83,122.78,pitch);
    sprite(frame,art::wheels,carX,carY);
    sprite(frame,art::body,carX,shellY,190.83,122.78,pitch);
    rect(frame,640,319,1,74,rule);
    text(frame,544,315,20,muted,"Left front",Center);
    text(frame,736,315,20,muted,"Left rear",Center);
    value(frame,544,348,36,data.front_mm,"%+.0f mm","Unavailable");
    value(frame,736,348,36,data.rear_mm,"%+.0f mm","Unavailable");

    const int meterX=1057-art::meter.w/2,meterY=159;
    sprite(frame,art::meter,meterX,meterY);
    if(data.lateral_g.valid) {
        const int offset=(int)round(-120*fmax(-1.0,fmin(1.0,data.lateral_g.value/2.0)));
        rect(frame,1057+(offset<0?offset:0),meterY+66,abs(offset),3,light);
        sprite(frame,art::carriage,1057+offset-art::carriage.w/2,meterY+66-art::carriage.h/2);
    }
    value(frame,1057,data.lateral_g.valid?326:349,54,data.lateral_g,"%+.2f g","No fresh value");
    rect(frame,0,415,Width,1,muted);
    if(replay) {
        text(frame,37,432,23,light,playing?"Push: pause":"Push: play");
        rect(frame,200,446,674,4,muted);
        const int pos=index*674/last;
        rect(frame,200,446,pos,4,light); rect(frame,199+pos,438,4,19,paper);
        char clock[50]; snprintf(clock,sizeof clock,"%.1f / 15.0 s    |    Back: live",index*.1);
        text(frame,1242,434,20,paper,clock,Right);
    } else {
        text(frame,38,432,23,light,"Push: track replay");
        const int count=data.steering_deg.valid+data.lateral_g.valid+data.front_mm.valid+data.rear_mm.valid;
        char status[85];
        if(!grant) snprintf(status,sizeof status,"Car data not granted");
        else snprintf(status,sizeof status,"Car data    |    %d of 4 fresh",count);
        text(frame,1242,434,21,paper,status,Right);
    }
}
} // namespace

Screen::Screen():replay_(false),playing_(false),dirty_(true),prevGrant_(false),index_(0),startIndex_(0),paintedIndex_(-1),
                 started_(0),previous_{} {}
void Screen::seek(int index,uint64_t now) {
    index_=clamp(index,0,last); startIndex_=index_; started_=now; dirty_=true;
}
bool Screen::input(Key key,uint64_t now) {
    if(key==Key::Back || key==Key::Options) {
        if(!replay_) return key==Key::Back;
        replay_=playing_=false; dirty_=true; return false;
    }
    if(!replay_) {
        if(key==Key::Select) { replay_=playing_=true; seek(0,now); }
    } else if(key==Key::Select) {
        playing_=!playing_; seek(index_==last && playing_?0:index_,now);
    } else if(key==Key::Next || key==Key::Previous) {
        playing_=false; seek(index_+(key==Key::Next?10:-10),now);
    }
    return false;
}
bool Screen::paint(uint32_t* pixels,const Signals& live,bool carData,uint64_t now) {
    if(!pixels) return false;
    Signals data=live;
    if(replay_) {
        if(playing_) {
            const uint64_t elapsed=now>=started_?now-started_:0;
            const int i=startIndex_+int((elapsed>15000?15000:elapsed)/100);
            index_=clamp(i,0,last);
            if(index_==last) { playing_=false; dirty_=true; }
        }
        const Recorded& s=recorded[index_];
        data.steering_deg={s.wheel10*.1,now,true}; data.lateral_g={s.ay100/980.665,now,true};
        data.front_mm={double(s.lf),now,true}; data.rear_mm={double(s.lr),now,true};
        // The replay clock also changes when readings happen to repeat.
        if(paintedIndex_!=index_) dirty_=true;
    }
    if(!dirty_ && carData==prevGrant_ && !changed(data.steering_deg,previous_.steering_deg) &&
       !changed(data.lateral_g,previous_.lateral_g) && !changed(data.front_mm,previous_.front_mm) &&
       !changed(data.rear_mm,previous_.rear_mm)) return false;
    render(pixels,data,replay_,playing_,index_,carData);
    previous_=data; prevGrant_=carData; paintedIndex_=replay_?index_:-1; dirty_=false;
    return true;
}
}
