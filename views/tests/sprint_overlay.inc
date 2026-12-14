// Exercise the same view, persistence and framebuffer as the release program.
static void sprintOverlayTests(const char* dir) {
    char folder[620], path[720];
    assert(snprintf(folder, sizeof folder, "%s/overlay", dir) < int(sizeof folder));
    assert(snprintf(path, sizeof path, "%s/SprintTimer.records", folder) < int(sizeof path));
#ifdef _WIN32
    assert(_mkdir(folder) == 0);
#else
    assert(mkdir(folder, 0700) == 0);
#endif
    const auto run = [](View& view, unsigned start, unsigned offset, unsigned first, unsigned last) {
        DeckTelemetry data = {};
        speed(view, data, start, 0);
        for (unsigned i = 1; i <= 20; ++i) {
            const unsigned ms = i <= 10 ? i * first : 10 * first + (i - 10) * last;
            speed(view, data, start + offset + ms, int(i * 5));
        }
        assert(P::review(view).saved && P::review(view).launch_offset == offset);
    };
    {
        View first(App::Sprint, folder);
        run(first, 1000, 0, 250, 250);
        assert(P::review(first).best && P::bestRun(first).elapsed == 4828);
    }
    {
        // The prior L3 file contains a real PB trace. The second run is faster
        // to 30 mph but slower overall and starts later than its zero sample.
        View second(App::Sprint, folder);
        assert(P::bestRun(second).saved && P::bestRun(second).split == 2414);
        run(second, 10000, 200, 200, 400);
        assert(!P::review(second).best && P::review(second).elapsed == 5724);
        assert(P::review(second).split == 1931 && P::bestRun(second).elapsed == 4828);
    }
    {
        View reopened(App::Sprint, folder);
        assert(P::review(reopened).saved && P::review(reopened).launch_offset == 200);
        assert(P::bestRun(reopened).saved && P::bestRun(reopened).launch_offset == 0);
        assert(P::bestRun(reopened).trace.duration == 5000 && P::bestRun(reopened).split == 2414);
        assert(P::review(reopened).trace.duration == 6200 && P::review(reopened).split == 1931);
        reopened.input(Input::Down, 17000);
        render(reopened, dir, "SprintTimer-best-overlay");
        // The markers must align to the two estimated launches, independent
        // of the offsets. Check the actual painted positions of both splits.
        const auto marker = [](unsigned ms) {
            return pixels[1 + 263 * View::Width + 143 + ms * 614 / 6000];
        };
        assert(marker(2414) == 0xff6ecaefu && marker(1931) == 0xfff4cc66u);
    }

    unsigned char bytes[2048];
    FILE* f = fopen(path, "rb");
    assert(f);
    const size_t n = fread(bytes, 1, sizeof bytes, f);
    assert(fclose(f) == 0 && n > 80 && n < sizeof bytes && bytes[1] == 4);
    const size_t latest = unsigned(bytes[2]) | (unsigned(bytes[3]) << 8);
    assert(4 + latest + 40 < n);
    // Neither a truncated file nor a corrupt baseline may produce a mixed pair.
    assert(savePersistentBytes(path, bytes, n - 1));
    {
        View truncated(App::Sprint, folder);
        assert(!P::last(truncated) && !P::bestRun(truncated).elapsed);
    }
    bytes[n - 9] ^= 1;
    assert(savePersistentBytes(path, bytes, n));
    {
        View damaged(App::Sprint, folder);
        assert(!P::last(damaged) && !P::bestRun(damaged).elapsed);
    }
    bytes[n - 9] ^= 1;
    // An older file with a faster best time but no matching trace allows
    // a total-time comparison only. Never substitute the latest trace for it.
    assert(savePersistentBytes(path, bytes + 4, latest));
    {
        View legacy(App::Sprint, folder);
        assert(P::last(legacy) == 5724 && !P::bestRun(legacy).elapsed);
        legacy.input(Input::Down, 18000);
        render(legacy, dir, "SprintTimer-best-time-only");
        run(legacy, 20000, 0, 300, 300);
        assert(!P::bestRun(legacy).elapsed);
    }
    assert(savePersistentBytes(path, bytes, n));
    {
        View next(App::Sprint, folder);
        run(next, 30000, 100, 250, 250); // A tie keeps the original best trace.
        assert(!P::review(next).best && P::bestRun(next).launch_offset == 0);
        run(next, 40000, 100, 200, 200);
        assert(P::review(next).best && P::bestRun(next).elapsed == 3862);
        run(next, 50000, 0, 250, 250);
    }
    View replaced(App::Sprint, folder);
    assert(P::last(replaced) == 4828 && P::bestRun(replaced).elapsed == 3862);
    assert(P::bestRun(replaced).launch_offset == 100 && P::bestRun(replaced).saved);
}
