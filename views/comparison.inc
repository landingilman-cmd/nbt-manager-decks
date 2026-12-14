// Included inside namespace decks in view.cpp. Keep the saved millisecond
// readings intact while making the two displayed splits add up to the total.
static constexpr unsigned finalSegment(unsigned elapsed, unsigned split) {
    return !split || split >= elapsed ? 0 : (elapsed / 10u - split / 10u) * 10u;
}
static_assert(finalSegment(1520, 589) == 940, "Displayed splits must add up to the total");
static_assert(!finalSegment(1520, 0) && !finalSegment(1520, 1521), "Reject unavailable splits");

void View::drawComparison(uint32_t* out) const {
    fill(out, 0, 0, Width, Height, Background);
    line(out, 52, 19, 275, 50, "Sprint Timer", 2);
    line(out, 334, 21, 465, 49, "Run comparison", 1);
    line(out, 930, 21, 302, 49, "Back  |  Run review", 0);
    fill(out, 52, 74, 1176, 2, Grid);

    // The original record formats have times but no review or trace.
    const unsigned runs[] = {records_.last_ms, records_.previous_ms, records_.third_ms};
    const char* const names[] = {"Latest", "Previous", "2 runs ago"};
    unsigned count = 0, sum = 0, fastest = LT_TIMEOUT_MS, slowest = 0;
    for (unsigned ms : runs) {
        if (!ms) continue;
        ++count;
        sum += ms / 10u;
        if (ms < fastest) fastest = ms;
        if (ms > slowest) slowest = ms;
    }
    const bool has_best = records_.best_ms && records_.best_ms <= fastest;
    const bool unsaved = review_.elapsed && !review_.saved;

    card(out, 52, 96, 752, 322, Cyan);
    line(out, 80, 112, 155, 40, "Run", 1);
    line(out, 254, 112, 163, 40, "0-60 mph", 1);
    line(out, 441, 112, 161, 40, "Vs. best", 1);
    line(out, 626, 112, 158, 40, "Vs. prior", 1);
    fill(out, 80, 158, 696, 1, Grid);
    char text[64];
    if (!count) {
        line(out, 80, 222, 696, 50, "No completed runs", 2);
        line(out, 80, 277, 696, 40, "Your last three 0-60 mph times will appear here.", 0);
    } else {
        for (unsigned i = 0; i < 3; ++i) {
            const int y = 166 + 81 * int(i);
            if (i) fill(out, 80, y - 4, 696, 1, Grid);
            if (!i && runs[i]) fill(out, 52, y + 10, 4, 51, Cyan);
            line(out, 80, y, 161, 71, names[i], 1);
            if (runs[i]) {
                lt_format_seconds(runs[i], text, sizeof text);
                strcat(text, " s");
            } else strcpy(text, "--");
            line(out, 254, y, 163, 71, text, 2);
            const unsigned references[] = {has_best ? records_.best_ms : 0u, i < 2 ? runs[i + 1] : 0u};
            for (unsigned j = 0; j < 2; ++j) {
                if (runs[i] && references[j]) {
                    const int delta = int(runs[i] / 10u) - int(references[j] / 10u);
                    const unsigned magnitude = unsigned(delta < 0 ? -delta : delta);
                    snprintf(text, sizeof text, "%s%u.%02u s", delta < 0 ? "-" : delta > 0 ? "+" : "",
                             magnitude / 100u, magnitude % 100u);
                } else strcpy(text, "--");
                line(out, 441 + 185 * int(j), y, 158, 71, text, 1);
            }
        }
    }

    card(out, 824, 96, 404, 322, Gold);
    // Use the same tabular digit artwork as the timer's record strip.
    const auto metric = [&](int y, unsigned hundredths) {
        snprintf(text, sizeof text, "%u.%02u", hundredths / 100u, hundredths % 100u);
        int x = 850;
        for (const char* ch = text; *ch; ++ch) {
            const Sprite digit = sprite(kSprintSmall + (*ch == '.' ? 10u : unsigned(*ch - '0')));
            blit(out, x, y, digit);
            x += int(digit.w);
        }
        line(out, x + 6, y + 6, 42, 39, "s", 1);
    };
    line(out, 852, 112, 354, 40, "Personal best", 1);
    if (has_best) metric(163, records_.best_ms / 10u);
    else line(out, 852, 163, 354, 43, "--", 2);
    fill(out, 852, 226, 348, 1, Grid);
    if (count >= 2) {
        snprintf(text, sizeof text, "Average of %u runs", count);
        line(out, 852, 239, 354, 40, text, 1);
        metric(287, (sum + count / 2u) / count);
        const unsigned spread = slowest / 10u - fastest / 10u;
        snprintf(text, sizeof text, "Time spread   %u.%02u s", spread / 100u, spread % 100u);
        line(out, 852, 354, 354, 38, text, 0);
    } else {
        line(out, 852, 239, 354, 40, "Recent average", 1);
        line(out, 852, 287, 354, 43, "--", 2);
        line(out, 852, 354, 354, 38, "Requires two completed runs", 0);
    }
    const char* footer = "Closed course only    |    Estimated times in seconds";
    if (unsaved) footer = path_[0]
        ? "Closed course only    |    Estimated times    |    Latest run unsaved. Retry in Run review."
        : "Closed course only    |    Estimated times    |    Latest run is in memory only.";
    else if (count >= 2) footer =
        "Closed course only    |    Estimated times in seconds    |    Negative differences mean faster runs";
    line(out, 52, 430, 1176, 40, footer, 0);
}
