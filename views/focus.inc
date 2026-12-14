// Included by view.cpp. The live display uses the same signals and freshness
// windows as the original instruments. Cockpit shares this digit bank.
namespace {
struct Digit { unsigned width, height, start; };
#include "digits.inc"

constexpr uint32_t Ice = 0xfffff8efu;
constexpr uint32_t Muted = 0xffc8b39cu;
constexpr uint32_t Blue = 0xffff9e32u;
constexpr uint32_t Mint = 0xffcbe364u;
constexpr uint32_t Coral = 0xff7164ffu;
constexpr uint32_t Base = 0xff100b07u;
constexpr uint32_t Rule = 0xff43301fu;

const Digit& digitShape(char ch, int size) {
    return digits[12 * size + (ch >= '0' && ch <= '9' ? ch - '0' : ch == '.' ? 10 : 11)];
}

// Use only whole strikes so a long reading cannot overrun its unit label.
int number(uint32_t* out, int x, int cy, int width, const char* text, int size, uint32_t color) {
    int total;
    do {
        total = 0;
        for (const char* c = text; *c; ++c) total += digitShape(*c, size).width;
        if (total <= width) break;
        --size;
    } while (size >= 0);
    if (size < 0 || x < 0 || x + total > View::Width) return x;
    for (const char* c = text; *c; ++c) {
        const Digit& g = digitShape(*c, size);
        const int top = cy - int(g.height / 2);
        if (top < 0 || top + int(g.height) > View::Height) return x;
        uint32_t* row = out + top * View::Width + x;
        const unsigned char* p = masks + g.start;
        for (unsigned y = 0; y < g.height; ++y, row += View::Width) {
            for (unsigned i = 0; i < g.width;) {
                const unsigned n = *p++, a = *p++;
                const uint32_t ink = (a << 24) | (color & 0xffffffu);
                if (a) for (unsigned j = i; j < i + n; ++j) row[j] = over(row[j], ink);
                i += n;
            }
        }
        x += g.width;
    }
    return x;
}

void slant(uint32_t* out, int x, int y, int w, int h, uint32_t color) {
    for (int i = 0; i < h; ++i) fill(out, x + (h - i - 1) / 3, y+i, w, 1, color);
}

void header(uint32_t* out, const char* title, const char* state, bool live, const char* action) {
    for (int y = 0; y < View::Height; ++y) {
        const unsigned shade = (y < 274 ? y : 480-y) / 22;
        fill(out, 0, y, View::Width, 1, Base + shade * 0x020101u);
    }
    slant(out, 52, 23, 11, 22, Cyan);
    slant(out, 67, 23, 11, 22, Blue);
    slant(out, 82, 23, 11, 22, Coral);
    line(out, 122, 8, 358, 51, title, 2, Ice);
    fill(out, 500, 29, 10, 10, live ? Mint : Gold);
    line(out, 524, 10, 442, 47, state, 0, live ? Mint : Gold);
    line(out, 998, 10, 246, 47, action, 0, Muted);
    fill(out, 52, 65, 1176, 1, Rule);
    fill(out, 52, 418, 1176, 1, Rule);
}

void strip(uint32_t* out, int col, const char* title, const char* value,
           const char* unit, uint32_t color) {
    const int x = 54 + col * 405;
    if (col) fill(out, x-26, 297, 1, 99, Rule);
    fill(out, x, 288, 44, 3, color);
    line(out, x, 297, 356, 35, title, 0, Muted);
    const int end = number(out, x, 365, 270, value, 0, *value == '-' && value[1] == '-' ? Muted : Ice);
    line(out, end+14, 351, 92, 43, unit, 1, color);
}

void speedDial(uint32_t* out, int x, const char* label, const char* value,
               const char* unit, int width) {
    line(out, x, 78, width, 42, label, 1, Cyan);
    const int end = number(out, x, 191, width-118, value, 2, Ice);
    line(out, end+18, 198, 103, 54, unit, 2, Muted);
}
}

void View::displayInput(Input action) {
    dirty_ = true;
    display_failed_ = false;
    if (!display_menu_) {
        layout_cursor_ = (layout_ + 2) % 7;
        display_menu_ = true;
    } else if (action == Input::Back || action == Input::Options) display_menu_ = false;
    else if (action == Input::Up && layout_cursor_) --layout_cursor_;
    else if (action == Input::Down && layout_cursor_ + 1 < layoutCount()) ++layout_cursor_;
    else if (action == Input::Select) {
        const unsigned choice = layoutAt(layout_cursor_);
        const unsigned char bytes[] = {'G', 1, static_cast<unsigned char>(choice), 0};
        if (*display_path_ && choice != layout_ &&
            !savePersistentBytes(display_path_, bytes, sizeof bytes)) {
            display_failed_ = true;
            return;
        }
        layout_ = choice;
        display_menu_ = false;
    }
}

void View::drawDisplayMenu(uint32_t* out) const {
    const char* const titles[] = {"Drive View", "Sprint Timer", "Warm-up View", "Shift View"};
    const char* const names[] = {"Focus", "Focus", "Classic", "Boost first", "Boost first", "Cockpit", "Cockpit"};
    header(out, titles[unsigned(app_)], "Display settings", true, "Back   /   Cancel");
    line(out, 52, 90, 420, 56, "Layout and units", 2);
    line(out, 52, 164, 414, 40, "Turn to choose a layout.", 1, Muted);
    line(out, 52, 208, 414, 40, *display_path_ ? "Press to save for this app." : "Press to use for this session.", 1, Muted);
    const char* note = app_ == App::Sprint ? "Sprint timing stays at 0-60 mph." :
        app_ == App::Drive ? "Boost uses diagnostics." :
        app_ == App::Shift ? "Shift points always use RPM." : "Temperatures use a shared scale.";
    line(out, 52, 306, 420, 55, note, 0, Cyan);
    for (unsigned i = 0; i < layoutCount(); ++i) {
        const int spacing = layoutCount() == 7 ? 48 : 64;
        const int y = (layoutCount() == 7 ? 75 : 88) + spacing * i;
        const unsigned choice = layoutAt(i);
        const bool si = choice == FocusMetric || choice == BoostMetric || choice == CockpitMetric;
        const char* units = app_ == App::Drive ? (si ? "km/h   bar   C" : "mph   psi   F") :
            app_ == App::Warmup ? (si ? "Celsius" : "Fahrenheit") : (si ? "km/h" : "mph");
        const bool active = layout_cursor_ == i;
        const int height = spacing-4;
        fill(out, 500, y, 728, height, active ? 0xff50321cu : Card);
        if (active) fill(out, 500, y, 5, height, Cyan);
        line(out, 528, y, 238, height, names[choice], 1, active ? Ice : Muted);
        line(out, 776, y, 260, height, units, 1);
        if (layout_ == choice) line(out, 1094, y, 115, height, "Current", 0, Mint);
    }
    line(out, 52, 427, 1176, 42, display_failed_ ?
         "Could not save. Press to retry or Back to keep the current layout." :
         "Classic restores the original dashboard and US units.", 0, display_failed_ ? Gold : Muted);
}

void View::drawFocus(uint32_t* out) const {
    const bool movingData = available(last_.speed_kph, now_, DRIVE_STALE_MS) &&
                            last_.speed_kph.value >= 0 && last_.speed_kph.value <= 255;
    const bool engine = available(last_.rpm, now_, DRIVE_STALE_MS);
    char road[20] = "--", rpm[20] = "--", buf[72];
    if (movingData) snprintf(road, sizeof road, "%.0f", speed(last_.speed_kph.value));
    if (engine) snprintf(rpm, sizeof rpm, "%.0f", floor(last_.rpm.value+.5));
    const char* hint = "Turn for live traces  >";
    const char* note = "30 s history";
    const char* menu = "Options   /   Display";

    if (app_ == App::Drive) {
        const bool boost = available(last_.boost_psi, now_, 2500);
        const bool oil = available(thermalReading(last_.oil_c), now_, BD_TEMP_STALE_MS);
        header(out, "Drive View", labels_[3], movingData && engine && boost && oil, menu);
        const bool boostFirst = layout_ == BoostUS || layout_ == BoostMetric;
        char psi[20] = "--", peak[20] = "--", temp[20] = "--";
        auto formatBoost = [&](char* dest, double value) {
            const double p = pressure(value);
            snprintf(dest, 20, metric() ? "%.2f" : "%.1f", fabs(p) < (metric() ? .005 : .05) ? 0.0 : p);
        };
        if (boost) formatBoost(psi, last_.boost_psi.value);
        if (peak_.boost.valid) formatBoost(peak, peak_.boost.value);
        if (oil) snprintf(temp, sizeof temp, "%.0f", degrees(last_.oil_c.value));
        speedDial(out, 54, boostFirst ? "Boost pressure" : "Road speed",
                  boostFirst ? psi : road, boostFirst ? boostUnit() : speedUnit(), 518);
        fill(out, 580, 96, 1, 152, Rule);
        line(out, 620, 81, 295, 38, "Engine speed", 1, Muted);
        const int end = number(out, 620, 161, 349, rpm, 1, Ice);
        line(out, end+12, 148, 116, 49, "RPM", 1, Muted);
        // 8 divisions of 1,000 RPM. Extend instead of clipping high readings.
        const int limit = engine && last_.rpm.value > 16000 ? 24000 :
                          engine && last_.rpm.value > 8000 ? 16000 : 8000;
        for (int i = 0; i < 64; ++i) {
            const bool lit = engine && last_.rpm.value * 64 >= (i+1)*limit;
            slant(out, 619 + 9*i + 4*(i/8), 215, 7, 20, lit ? (i < 36 ? Blue : Cyan) : Rule);
        }
        for (int i = 0; i <= 8; i += 2) {
            snprintf(buf, sizeof buf, "%d", i * limit / 8000);
            line(out, 615 + 75*i - (i == 8 ? 11 : 0), 238, 38, 30, buf, 0, Muted);
        }
        strip(out, 0, boostFirst ? "Road speed" : "Boost", boostFirst ? road : psi,
              boostFirst ? speedUnit() : boostUnit(), Cyan);
        strip(out, 1, "Peak boost", peak, boostUnit(), Violet);
        strip(out, 2, "Engine oil", temp, tempUnit(), Gold);
        note = !boost ? "Boost needs fresh diagnostics   /   Scale x 1,000 RPM" : "Engine scale x 1,000 RPM";
    } else if (app_ == App::Shift) {
        const unsigned target = ShiftViewState::target(selected_);
        const unsigned stage = ShiftViewState::stage(engine ? int(last_.rpm.value + .5) : -1, selected_);
        header(out, "Shift View", labels_[0], movingData && engine, menu);
        speedDial(out, 54, "Engine speed", rpm, "RPM", 612);
        fill(out, 685, 96, 1, 152, Rule);
        speedDial(out, 731, "Road speed", road, speedUnit(), 490);
        for (unsigned i = 0; i < 8; ++i) {
            const uint32_t ink = i < 4 ? Cyan : i < 6 ? Blue : i == 6 ? Gold : Coral;
            slant(out, 54 + i * 147, 282, 126, 48, i < stage ? ink : Rule);
        }
        line(out, 54, 351, 315, 48, target ? labels_[1] : "Shift lights off", 2, Cyan);
        line(out, 375, 351, 414, 48, !target ? "Press to set a target" : labels_[2], 1,
             stage == 8 ? Coral : Ice);
        snprintf(buf, sizeof buf, "Session high   %s", labels_[3]);
        line(out, 846, 351, 384, 48, buf, 1, Muted);
        hint = "Turn for RPM trace  >";
        note = "Press for shift settings";
    } else if (app_ == App::Warmup) {
        const DeckReading readings[] = {thermalReading(last_.oil_c), thermalReading(last_.coolant_c),
                                        thermalReading(last_.trans_c)};
        const char* names[] = {"Engine oil", "Coolant", "Transmission"};
        const uint32_t colors[] = {Gold, Cyan, Violet};
        const char* const trends[] = {"Collecting", "Rising", "Steady", "Cooling"};
        unsigned count = 0;
        for (auto& r : readings) if (available(r, now_, BD_TEMP_STALE_MS)) ++count;
        snprintf(buf, sizeof buf, "%u / 3 live    %s", count, count ? labels_[0] : "");
        header(out, "Warm-up View", count ? buf : "No fresh readings", count == 3, menu);
        for (unsigned i = 0; i < 3; ++i) {
            const int x = 53 + 405*i;
            if (i) fill(out, x-26, 98, 1, 290, Rule);
            const bool live = available(readings[i], now_, BD_TEMP_STALE_MS);
            fill(out, x, 98, 47, 4, colors[i]);
            line(out, x, 114, 359, 47, names[i], 2);
            strcpy(buf, "--");
            if (live) snprintf(buf, sizeof buf, "%.0f", degrees(readings[i].value));
            int end = number(out, x, 221, 276, buf, 1, live ? Ice : Muted);
            line(out, end+12, 216, 57, 49, tempUnit(), 2, colors[i]);
            const char* state = live ? trends[trends_[i].result()] : images_[80+i] == 59035 ?
                "Diagnostics only" : images_[80+i] == 59036 ? "Signal stale" : "Unavailable";
            line(out, x, 275, 346, 43, state, 1, live ? colors[i] : Muted);
            const auto& capture = thermal_capture_[i][thermal_source_[i]];
            strcpy(buf,"Peak   --");
            if (capture.sampled) snprintf(buf,sizeof buf,"Peak   %.0f %s    %s",
                degrees(capture.peak_c), tempUnit(), sourceName(thermal_source_[i]));
            line(out, x, 340, 356, 43, buf, 1, Muted);
        }
        hint = "Turn for thermal history  >";
        note = "Trend window   8-24 s";
    } else {
        const char* const states[] = {"Waiting for speed", "Awaiting standstill", "Armed at standstill",
            "Measuring", "Run complete", "New best", "Run interrupted", "Speed stale", "Result unsaved"};
        const unsigned state = images_[51] - kSprintStatus;
        header(out, "Sprint Timer", state <= Unsaved ? states[state] : states[Waiting],
               movingData && state != Unsaved && state != Aborted, menu);
        char elapsed[20] = "--";
        if (timer_.state == LT_DONE || (movingData && (timer_.state == LT_ARMED || timer_.state == LT_RUNNING)))
            lt_format_seconds(lt_elapsed(&timer_, now_), elapsed, sizeof elapsed);
        speedDial(out, 54, "0-60 mph   /   Estimated", elapsed, "s", 600);
        fill(out, 680, 96, 1, 152, Rule);
        speedDial(out, 730, "Road speed", road, speedUnit(), 482);
        const unsigned values[] = {records_.best_ms, records_.last_ms, records_.previous_ms};
        const char* names[] = {"Personal best", "Latest", "Previous"};
        for (int i = 0; i < 3; ++i) {
            strcpy(buf,"--");
            if (values[i]) lt_format_seconds(values[i],buf,sizeof buf);
            strip(out,i,names[i],buf,"s",i == 0 ? Gold : i == 1 ? Cyan : Violet);
        }
        hint = "Turn for run review  >";
        note = "Closed course only";
    }
    fill(out, 52, 274, 1176, 1, Rule);
    line(out, 53, 424, 711, 46, note, 0, Muted);
    line(out, 925, 424, 320, 46, hint, 0, Cyan);
}
