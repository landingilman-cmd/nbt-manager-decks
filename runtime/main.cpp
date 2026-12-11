#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/app/video.hpp"
#include "nbt/controller/input.hpp"
#include "../views/view.hpp"
#include "../telemetry/cds.hpp"
#include "screen_texture.hpp"

namespace {
using decks::App;
using decks::Input;
using decks::View;
using nbt::app::Lifecycle;

#if DECK_APPLICATION == 0
const App app = App::Drive;
const DeckProfile profile = DECK_DRIVE;
const char title[] = "Drive View";
#elif DECK_APPLICATION == 1
const App app = App::Sprint;
const DeckProfile profile = DECK_SPRINT;
const char title[] = "Sprint Timer";
#elif DECK_APPLICATION == 2
const App app = App::Warmup;
const DeckProfile profile = DECK_WARMUP;
const char title[] = "Warm-up View";
#elif DECK_APPLICATION == 3
const App app = App::Shift;
const DeckProfile profile = DECK_SHIFT;
const char title[] = "Shift View";
#else
#error Unsupported built-in app
#endif

static_assert(static_cast<int>(View::Width) == static_cast<int>(decks::ScreenTexture::Width) &&
              static_cast<int>(View::Height) == static_cast<int>(decks::ScreenTexture::Height),
              "Texture must match source layout");

struct Session {
    Lifecycle& bridge;
    View& view;
    void send(Input key) {
        if (!bridge.stopping() && view.input(key, nbt::app::monotonic_ms())) bridge.request_stop();
    }
};

void controller_event(void* context, const nbt_controller_wire_state&, const nbt::controller::Event& event) {
    Session& session = *static_cast<Session*>(context);
    if (event.pressed & NBT_CONTROLLER_BACK) {
        session.send(Input::Back);
        return;
    }
    if (event.pressed & (NBT_CONTROLLER_MENU | NBT_CONTROLLER_NAV | NBT_CONTROLLER_COM |
                         NBT_CONTROLLER_MEDIA | NBT_CONTROLLER_MAP)) {
        session.bridge.request_stop();
        return;
    }
    if (event.pressed & NBT_CONTROLLER_OPTION) session.send(Input::Options);
    if (event.pressed & NBT_CONTROLLER_TILT_UP) session.send(Input::Up);
    if (event.pressed & NBT_CONTROLLER_TILT_DOWN) session.send(Input::Down);
    // Coalesced knob detents can span several menu items. Bound a corrupt jump.
    int steps = event.rotation;
    if (steps > 8) steps = 8;
    if (steps < -8) steps = -8;
    while (steps > 0) { session.send(Input::Down); --steps; }
    while (steps < 0) { session.send(Input::Up); ++steps; }
    if (event.pressed & NBT_CONTROLLER_PUSH) session.send(Input::Select);
}

void host_events(nbt::app::VideoEgl& video, Session& session) {
    nbt::app::HostEvent event;
    while (video.poll_event(&event)) {
        if (event.type == nbt::app::HostEvent::kClose) session.bridge.request_stop();
        if (event.type != nbt::app::HostEvent::kKeyDown) continue;
        switch (event.key) {
        case nbt::app::kHostKeyEscape:
        case nbt::app::kHostKeyBackspace: session.send(Input::Back); break;
        case nbt::app::kHostKeyUp: session.send(Input::Up); break;
        case nbt::app::kHostKeyDown: session.send(Input::Down); break;
        case nbt::app::kHostKeyReturn: session.send(Input::Select); break;
        case 'o': session.send(Input::Options); break;
        default: break;
        }
    }
}

int check(Lifecycle& bridge, uint32_t* frame) {
    // Package health checks exercise the original artwork and empty-data view, with
    // no sockets, visible window, app settings or record files opened.
    nbt::app::log_stage("check");
    View view(app, "");
    DeckTelemetry empty = {};
    view.update(empty, nbt::app::monotonic_ms());
    if (!view.draw(frame) || !bridge.send_ready()) return 1;
    while (!bridge.stopping()) {
        bridge.tick(nbt::app::monotonic_ms(), 0, 0);
        usleep(50000);
    }
    return 0;
}

int display(Lifecycle& bridge, uint32_t* frame) {
#ifdef __QNXNTO__
    if (bridge.surface_id() <= 0 || bridge.controller_fd() < 0) {
        nbt::app::log_info("Launch from NBT Manager with display and controller grants.");
        return 1;
    }
#endif
    nbt::app::log_stage("video.init");
    nbt::app::VideoEgl video;
    nbt::app::VideoConfig config = {title, View::Width, View::Height};
    if (!video.init(bridge.surface_id(), &config)) return 1;
    decks::ScreenTexture texture;
    if (!texture.init()) return 1;
    View view(app, bridge.data_dir());
    DeckTelemetry current = {};
    view.update(current, nbt::app::monotonic_ms());
    if (!view.draw(frame)) return 1;
    texture.upload(frame);
    texture.present(video.window_width(), video.window_height());
    video.swap();
    if (!bridge.send_ready()) return 1;
    nbt::app::log_stage("running");

    DeckCollector* collector = deck_telemetry_start(profile);
    DeckCarData car_data(profile);
    nbt::controller::Input controller;
    Session session = {bridge, view};
    uint64_t last_present = nbt::app::monotonic_ms();
    uint64_t last_upload = last_present;
    uint64_t last_cds_poll = 0;
    while (!bridge.stopping()) {
        uint64_t now = nbt::app::monotonic_ms();
        controller.poll(bridge.controller_fd(), controller_event, &session);
        host_events(video, session);
        if (bridge.stopping()) break;
        if (collector) {
            // One read opens a bridge file for each topic. The controller can
            // run faster while CDS sampling stays bounded at 25 Hz.
            if (!last_cds_poll || now - last_cds_poll >= 40) {
                car_data.update(collector, now);
                last_cds_poll = now;
            }
            DeckTelemetry queue[16];
            // Service the controller and Manager even under sustained input.
            // Up to 64 events fit in the collector queue.
            for (unsigned batch = 0; batch < 4 && !bridge.stopping(); ++batch) {
                const size_t count = deck_telemetry_read(collector, queue, 16);
                now = nbt::app::monotonic_ms();
                for (size_t i = 0; i < count; ++i) {
                    current = queue[i];
                    view.update(current, now);
                    current.discontinuity = 0;
                }
                if (count < 16) break;
            }
        }
        // The view ages its last real readings even when no new frame arrives.
        view.update(current, now);
        // A full 1280x480 RGBA upload is 2.34 MiB. Sample all events while
        // coalescing visible changes to at most 30 frames per second.
        const bool refreshed = now - last_upload >= 34 && view.draw(frame);
        if (refreshed) {
            texture.upload(frame);
            last_upload = now;
        }
        const bool show = bridge.consume_show_requested();
        if (refreshed || show || now - last_present >= 500) {
            texture.present(video.window_width(), video.window_height());
            video.swap();
            last_present = now;
        }
        bridge.tick(now, title, 0);
        usleep(10000);
    }
    nbt::app::log_stage("closing");
    (void)bridge.send_ready();
    if (collector && !deck_telemetry_stop(collector)) {
        video.shutdown();
        bridge.close_fds();
        fflush(NULL);
        _exit(0);
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    nbt::app::log_init(title);
    Lifecycle bridge;
    int rc = bridge.init(argc, argv);
    if (rc != 0) return rc;
    nbt::app::log_install_crash_handlers();
    uint32_t* frame = static_cast<uint32_t*>(calloc(View::Width * View::Height, sizeof(uint32_t)));
    if (!frame) return 1;
    if (bridge.is_check_mode()) rc = check(bridge, frame);
    else if (bridge.is_user_mode()) rc = display(bridge, frame);
    else rc = 2;
    free(frame);
    bridge.close_fds();
    return rc;
}
