// Inspect a stationary copy of the chart. Each cursor step is one time bin;
// show only samples actually recorded in it, without interpolating dropouts.
void View::drawInspection(uint32_t* out) const {
    const bool warm = app_ == App::Warmup;
    const bool drive = app_ == App::Drive;
    const unsigned interval = warm ? 2000 : 500;
    const unsigned rows = warm ? 3 : drive ? 4 : 2;
    const int step = 320 / rows;
    const bool pinned = anchor_ >= 0 && anchor_ < History::Capacity;
    const uint64_t back = offset_ * interval;
    const uint64_t pinBack = pinned ? unsigned(anchor_) * interval : 0;
    const char* const driveNames[] = {"Boost", "Engine speed", "Road speed", "Engine oil"};
    const char* const warmNames[] = {"Engine oil", "Coolant", "Transmission"};
    const uint32_t accents[] = {Cyan, Violet, Mint, Gold};
    char text[82];
    snprintf(text, sizeof text, "Frozen  /  %.1f s back", back * .001);
    header(out, warm ? "Thermal history" : drive ? "Drive history" : "Shift history",
           text, false, "Back or Options / Live");
    if (pinned) {
        fill(out, 764, 22, 10, 3, Ice);
        for (int y = 25; y < 45; y += 8) fill(out, 768, y, 2, 5, Ice);
        snprintf(text, sizeof text, "Pin  %.1f s back", pinBack * .001);
        line(out, 785, 10, 200, 47, text, 0, Ice);
    }
    const int x = 344, width = 591;
    const auto position = [&](unsigned offset) {
        return x + int(History::Capacity - 1 - offset) * width / (History::Capacity - 1);
    };
    const int cursor = position(offset_);
    const int pin = pinned ? position(unsigned(anchor_)) : 0;
    for (unsigned i = 0; i < rows; ++i) {
        const int row = 81 + int(i)*step;
        const int top = row + 13, h = step - 28;
        const unsigned ch = i + (!warm && !drive ? 1 : 0);
        const bool temp = warm || ch == 3;
        const bool boost = !warm && ch == 0;
        const double factor = temp ? (metric() ? 1.0 : 1.8) :
            boost ? pressure(1) : ch == 2 ? speed(1) : 1;
        const double bias = temp ? degrees(0) : 0;
        const char* unit = temp ? tempUnit() : boost ? boostUnit() : ch == 2 ? speedUnit() : "RPM";
        const uint32_t color = warm ? (i == 0 ? Gold : i == 1 ? Cyan : Violet) : accents[ch];
        const auto& series = frozen_[i];
        const auto* point = back > frozen_time_ ? nullptr : series.at(frozen_time_ - back, interval);
        const auto* reference = pinned && pinBack <= frozen_time_
            ? series.at(frozen_time_ - pinBack, interval) : nullptr;
        const int precision = boost ? (metric() ? 2 : 1) : 0;
        // Subtract the values shown on screen. This also cancels the Fahrenheit
        // offset and prevents a fractional change from producing a signed zero.
        const auto displayed = [&](double raw) {
            const double scale = precision == 2 ? 100.0 : precision ? 10.0 : 1.0;
            const double value = raw * factor + bias;
            const double magnitude = floor(fabs(value) * scale + .5) / scale;
            return magnitude && value < 0 ? -magnitude : magnitude;
        };
        fill(out, 52, row+2, 1176, step-5, Card);
        fill(out, 52, row+2, 4, step-5, color);
        const int middle = row + step/2;
        line(out, 72, middle-36, 203, 38, warm ? warmNames[i] : driveNames[ch], 1);
        if (pinned) {
            if (reference) snprintf(text, sizeof text, "Pin  %.*f %s", precision, displayed(reference->latest), unit);
            else snprintf(text, sizeof text, "Pin  -- %s", unit);
            line(out, 72, middle+2, 188, 29, text, 0, reference ? Ice : Muted);
        } else line(out, 72, middle+2, 169, 29, unit, 0, Muted);
        // Local range covers the entire capture, including sub-bin extrema.
        double low = 0, high = 0;
        bool any = false;
        for (unsigned k = 0; k < History::Capacity && k*interval <= frozen_time_; ++k) {
            const auto* b = series.at(frozen_time_ - k*interval, interval);
            if (!b) continue;
            if (!any || b->low < low) low = b->low;
            if (!any || b->high > high) high = b->high;
            any = true;
        }
        double minRange = (temp ? 5 : boost ? 2 : ch == 2 ? 10 : 500);
        if (high - low < minRange) {
            low = (low+high-minRange)/2;
            high = low+minRange;
        }
        const auto py = [&](double raw) { return top + h - int((raw-low) * h/(high-low) + .5); };
        for (int j=0; j<=4; ++j) fill(out, x+j*width/4, top, 1, h+1, Grid);
        fill(out, x, middle, width, 1, Grid);
        if (any) {
            const auto scale = [&](double raw, int y) {
                snprintf(text,sizeof text,"%.*f",precision,displayed(raw));
                line(out, 262, y, 74, 25, text, 0, Muted);
            };
            scale(high,top-12);
            scale(low,top+h-13);
            int px = 0, prev = 0;
            for (unsigned j = 0; j < History::Capacity; ++j) {
                const unsigned ago = (History::Capacity-1-j)*interval;
                const auto* b = ago > frozen_time_ ? nullptr : series.at(frozen_time_-ago,interval);
                if (!b) { px = 0; continue; }
                const int xx = x + j * width / (History::Capacity-1);
                const int yy = py(b->latest);
                if (px && b->joins_previous) traceLine(out,px,prev,xx,yy,color);
                traceLine(out,xx,py(b->high),xx,py(b->low),color);
                prev = yy;
                px = xx;
            }
        } else line(out,x+16,top,width-28,h,"No samples in this window",0,Muted);
        if (pinned) {
            // Opposite end caps remain visible when both cursors coincide.
            fill(out,pin-4,top-7,10,3,Ice);
            for (int y=top-4; y<top+h+4; y+=9) fill(out,pin,y,2,5,Ice);
            if (reference) {
                const int r = pin == cursor ? 7 : 5;
                const int y = py(reference->latest);
                fill(out,pin-r,y-r,2*r+2,2*r+2,Ice);
                fill(out,pin-r+2,y-r+2,2*r-2,2*r-2,Card);
            }
        }
        fill(out,cursor,top-4,2,h+9,Gold);
        fill(out,cursor-4,top+h+5,10,3,Gold);
        if (point) {
            fill(out,cursor-3,py(point->latest)-3,8,8,Gold);
            const double value = displayed(point->latest);
            snprintf(text,sizeof text,"%.*f %s",precision,value,unit);
            line(out,971,middle-36,251,39,text,2);
            const char* source = sourceName(point->source);
            const char* detail = source;
            uint32_t ink = color;
            if (pinned) {
                ink = Muted;
                if (!reference) detail = "No pin sample";
                else if (point->source != reference->source) detail = "Source changed";
                else if (!*source || point->source == DECK_LINK_MIXED) detail = "Source unclear";
                else {
                    const double delta = value - displayed(reference->latest);
                    snprintf(text, sizeof text, "%s%.*f %s  /  %s", delta > 0 ? "+" : "",
                             precision, delta, unit, source);
                    detail = text;
                    ink = Gold;
                }
            }
            line(out,971,middle+4,251,30,detail,0,ink);
        } else line(out,971,middle-21,251,42,"No sample",1,Muted);
    }
    char action[48];
    if (pinned && back != pinBack) {
        const bool earlier = back > pinBack;
        const double seconds = (earlier ? back - pinBack : pinBack - back) * .001;
        snprintf(action, sizeof action, "Turn to compare   /   %.1f s %s pin",
                 seconds, earlier ? "before" : "after");
    } else snprintf(action, sizeof action, "%s", pinned ? "Turn to compare with pin" : "Turn to inspect");
    snprintf(text, sizeof text, "%s   /   Last sample per %s s interval", action, warm ? "2" : "0.5");
    line(out,52,427,900,42,text,0,Muted);
    line(out,961,427,263,42,pinned ? "Press to clear pin" : "Press to pin this time",0,Cyan);
}
