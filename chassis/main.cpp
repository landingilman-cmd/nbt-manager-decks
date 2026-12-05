#include "cds.hpp"
#include "screen.hpp"
#include "../runtime/screen_texture.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/app/video.hpp"
#include "nbt/controller/input.hpp"
#include <stdlib.h>
#include <unistd.h>

namespace {
using namespace chassis;
using nbt::app::Lifecycle;
using nbt::app::monotonic_ms;
const char title[]="Chassis View";
static_assert(Width==int(decks::ScreenTexture::Width) && Height==int(decks::ScreenTexture::Height),
              "The iDrive screen and texture must match.");

struct Session {
    Lifecycle& bridge;
    Screen screen;
    void key(Key action) {
        if(screen.input(action,monotonic_ms())) bridge.request_stop();
    }
};
void controller(void* context,const nbt_controller_wire_state&,const nbt::controller::Event& event) {
    Session& app=*static_cast<Session*>(context);
    if(event.pressed & (NBT_CONTROLLER_MENU|NBT_CONTROLLER_MAP|NBT_CONTROLLER_MEDIA|
                        NBT_CONTROLLER_NAV|NBT_CONTROLLER_COM)) { app.bridge.request_stop(); return; }
    if(event.pressed & NBT_CONTROLLER_BACK) { app.key(Key::Back); return; }
    if(event.pressed & NBT_CONTROLLER_OPTION) { app.key(Key::Options); return; }
    if(event.pressed & NBT_CONTROLLER_PUSH) app.key(Key::Select);
    for(int i=0;i<event.rotation && i<8;++i) app.key(Key::Next);
    for(int i=0;i>event.rotation && i>-8;--i) app.key(Key::Previous);
}

struct Observations {
    const char* name;
    unsigned count;
    uint64_t first,last;
    double low,high;
    void sample(const Reading& r) {
        if(!r.valid || (count && r.observed_ms==last)) return;
        if(!count) { low=high=r.value; first=r.observed_ms; }
        if(r.value<low) low=r.value;
        if(r.value>high) high=r.value;
        ++count; last=r.observed_ms;
    }
    void report() const {
        if(count) nbt::app::log_info("%s: %u fresh observations, first-to-last %.1f s, range %g to %g",
            name,count,(last-first)/1000.0,low,high);
        else nbt::app::log_info("%s: no fresh observation",name);
    }
};

int check(Session& app,uint32_t* frame) {
    // Self-test renders the empty live view without opening a display or a car-data channel.
    if(!app.screen.paint(frame,Signals{},false,monotonic_ms()) || !app.bridge.send_ready()) return 1;
    while(!app.bridge.stopping()) { app.bridge.tick(monotonic_ms(),0,0); usleep(50000); }
    return 0;
}
int display(Session& app,uint32_t* frame) {
    Lifecycle& bridge=app.bridge;
    if(bridge.surface_id()<=0 || bridge.controller_fd()<0) return 1;
    nbt::app::VideoEgl video;
    const nbt::app::VideoConfig config={title,Width,Height};
    if(!video.init(bridge.surface_id(),&config)) return 1;
    decks::ScreenTexture texture;
    if(!texture.init()) return 1;
    CarFeed feed;
    Signals live={};
    if(!app.screen.paint(frame,live,feed.ready(),monotonic_ms())) return 1;
    texture.upload(frame); texture.present(video.window_width(),video.window_height()); video.swap();
    if(!bridge.send_ready()) return 1;
    nbt::app::log_info("Car Data grant: %s. Left-front and left-rear travel: no verified live source.",
                       feed.ready()?"available":"absent");
    Observations steer={"steering angle (deg)",0,0,0,0,0},lat={"lateral acceleration (g)",0,0,0,0,0};
    nbt::controller::Input input;
    uint64_t poll=0,present=0,report=monotonic_ms();
    while(!bridge.stopping()) {
        const uint64_t now=monotonic_ms();
        input.poll(bridge.controller_fd(),controller,&app);
        nbt::app::HostEvent ev;
        while(video.poll_event(&ev)) {
            if(ev.type==nbt::app::HostEvent::kClose) bridge.request_stop();
            if(ev.type!=nbt::app::HostEvent::kKeyDown) continue;
            if(ev.key==nbt::app::kHostKeyEscape || ev.key==nbt::app::kHostKeyBackspace) app.key(Key::Back);
            else if(ev.key==nbt::app::kHostKeyReturn) app.key(Key::Select);
            else if(ev.key==nbt::app::kHostKeyUp) app.key(Key::Previous);
            else if(ev.key==nbt::app::kHostKeyDown) app.key(Key::Next);
        }
        if(bridge.stopping()) break;
        if(!poll || now-poll>=40) {
            feed.poll(now,live); poll=now;
            steer.sample(live.steering_deg); lat.sample(live.lateral_g);
        }
        const bool painted=app.screen.paint(frame,live,feed.ready(),now);
        if(painted) texture.upload(frame);
        const bool show=bridge.consume_show_requested();
        if(show || painted || now-present>=500) {
            texture.present(video.window_width(),video.window_height()); video.swap(); present=now;
        }
        if(now-report>=30000) { steer.report(); lat.report(); report=now; }
        bridge.tick(now,title,0);
        usleep(10000);
    }
    steer.report(); lat.report();
    return 0;
}
}

int main(int argc,char** argv) {
    nbt::app::log_init(title);
    Lifecycle bridge;
    const int init=bridge.init(argc,argv);
    if(init) return init;
    nbt::app::log_install_crash_handlers();
    Session app={bridge,Screen()};
    uint32_t* frame=static_cast<uint32_t*>(calloc(chassis::Width*chassis::Height,sizeof(uint32_t)));
    int result=1;
    if(frame && bridge.is_check_mode()) result=check(app,frame);
    else if(frame && bridge.is_user_mode()) result=display(app,frame);
    free(frame); bridge.close_fds();
    return result;
}
