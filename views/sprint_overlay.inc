// Both traces share a launch origin. The stored trace starts at the last
// standstill sample, which can precede the estimated launch by a different
// amount on each run.
void View::drawSprintReview(uint32_t* out) const {
    const bool has_best = records_.best_ms && records_.best_ms <= records_.last_ms;
    const bool overlay = review_.elapsed && !review_.best && has_best &&
                         best_run_.best && best_run_.elapsed == records_.best_ms;
    const unsigned latest = review_.elapsed ? review_.elapsed : records_.last_ms;
    char text[96];
    char seconds[16];
    if (latest) {
        lt_format_seconds(latest, seconds, sizeof seconds);
        snprintf(text, sizeof text, "Latest   %s s", seconds);
        fill(out, 80, 130, 26, 4, Cyan);
        line(out, 118, 110, 246, 42, text, 1, Cyan);
        if (review_.best) strcpy(text, "New personal best");
        else if (has_best) {
            lt_format_seconds(records_.best_ms, seconds, sizeof seconds);
            snprintf(text, sizeof text, "Personal best   %s s%s", seconds, overlay ? "" : "  (time only)");
        } else strcpy(text, "No personal best recorded");
        if (overlay) fill(out, 368, 130, 26, 4, Gold);
        line(out, 406, 110, 381, 42, text, 1, Gold);
    } else line(out, 80, 110, 670, 42, "Speed trace", 1);

    constexpr int X = 143, Y = 176, W = 614, H = 174;
    // End at the estimated 60 mph crossing, not at a later overshoot sample.
    const unsigned step = latest > 10000 ? 5000 : 1000;
    const unsigned window = latest ? ((latest + step - 1) / step) * step : 10000;
    const auto plotX = [&](unsigned ms) { return X + int(ms * W / window); };
    for (int i = 0; i <= 2; ++i) {
        const int y = Y + i * H / 2;
        fill(out, X, y, W + 1, 1, Grid);
        fill(out, X + W * i / 2, Y, 1, H + 1, Grid);
        snprintf(text, sizeof text, "%d", 60 - 30 * i);
        line(out, 92, y - 14, 42, 28, text, 0);
        const unsigned tick = window * unsigned(i) / 2;
        snprintf(text, sizeof text, "%u%s s", tick / 1000, tick % 1000 ? ".5" : "");
        line(out, X + (W - 40) * i / 2, 361, 77, 36, text, 0);
    }
    line(out, 73, 361, 62, 36, "mph", 0);

    const auto plot = [&](const RunReview& run, uint32_t color) {
        int px = X, py = Y + H;
        const auto segment = [&](unsigned ms, int y) {
            const int x = plotX(ms);
            traceLine(out, px, py, x, y, color);
            px = x;
            py = y;
        };
        bool split_pending = run.split && run.split < run.elapsed;
        for (const RunTrace::Sample& sample : run.trace.samples) {
            if (sample.milliseconds <= run.launch_offset) continue;
            const unsigned ms = sample.milliseconds - run.launch_offset;
            if (ms >= run.elapsed) break;
            if (split_pending && ms >= run.split) {
                segment(run.split, Y + H / 2);
                split_pending = false;
            }
            const int rise = (sample.kph * 1000 * H + LT_TARGET_MKPH / 2) / LT_TARGET_MKPH;
            segment(ms, Y + H - (rise > H ? H : rise));
        }
        if (split_pending) segment(run.split, Y + H / 2);
        segment(run.elapsed, Y);
        if (run.split) fill(out, plotX(run.split) - 4, Y + H / 2 - 4, 9, 9, color);
        fill(out, px - 4, py - 4, 9, 9, color);
    };
    if (review_.elapsed) {
        if (overlay) plot(best_run_, Gold);
        plot(review_, Cyan);
    } else {
        line(out, X + 20, Y + 19, W - 40, 48, latest ?
             "Older record contains the time only" : "Complete a run to see its trace", 1);
    }

    line(out, 845, 111, 92, 40, "mph", 0);
    line(out, 947, 111, 125, 40, "Latest", 1, Cyan);
    line(out, 1084, 111, 137, 40, "Vs. best", 1, Gold);
    fill(out, 845, 152, 362, 1, Grid);
    const char* const names[] = {"0-60", "0-30", "30-60"};
    const unsigned times[] = {latest, review_.split, finalSegment(review_.elapsed, review_.split)};
    const unsigned reference[] = {has_best && !review_.best ? records_.best_ms : 0,
        overlay ? best_run_.split : 0, overlay ? finalSegment(best_run_.elapsed, best_run_.split) : 0};
    for (unsigned i = 0; i < 3; ++i) {
        const int y = 161 + int(i) * 45;
        line(out, 845, y, 96, 41, names[i], 1);
        if (times[i]) {
            lt_format_seconds(times[i], seconds, sizeof seconds);
            snprintf(text, sizeof text, "%s s", seconds);
        } else strcpy(text, "--");
        line(out, 947, y, 130, 41, text, i == 0 ? 2 : 1);
        if (times[i] && reference[i]) {
            const int delta = int(times[i] / 10u) - int(reference[i] / 10u);
            const unsigned magnitude = unsigned(delta < 0 ? -delta : delta);
            snprintf(text, sizeof text, "%s%u.%02u s", delta < 0 ? "-" : delta > 0 ? "+" : "",
                     magnitude / 100u, magnitude % 100u);
        } else strcpy(text, "--");
        line(out, 1084, y, 136, 41, text, 1);
    }
    fill(out, 845, 302, 362, 1, Grid);
    if (review_.elapsed) {
        snprintf(text, sizeof text, "Peak %.0f mph  |  Max gap %u ms", review_.peak * .621371, review_.gap);
        line(out, 845, 312, 362, 39, text, 0);
        const char* source = sourceName(review_.source);
        snprintf(text, sizeof text, "%s%s%s", *source ? source : "Source unknown",
                 review_.best ? "  |  New best" : "", review_.saved ? "" : "  |  Unsaved");
        line(out, 845, 357, 362, 39, text, 0);
    } else if (latest) line(out, 845, 316, 362, 39, "Last saved result", 0);
    const char* footer = "Closed course   |   Estimated times from launch   |   Turn for comparison >";
    if (overlay) footer = "Closed course   |   From estimated launch   |   Minus means faster   |   Turn for comparison >";
    if (review_.elapsed && !review_.saved) footer = path_[0] ?
        "Closed course   |   Unsaved estimate   |   Press controller to retry saving" :
        "Closed course   |   Estimate in memory only   |   App storage unavailable";
    line(out, 52, 430, 1176, 40, footer, 0);
}
