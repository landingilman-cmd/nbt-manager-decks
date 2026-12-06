// Exercise the real collector shutdown with a stalled worker and injected failures.
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>
#include <time.h>
#include "nbt/app/diag.hpp"
#include "nbt/app/log.hpp"

static bool fail_clock = false, fail_wait = false, fail_attr = false;
static int wait_calls = 0;
static clockid_t selected_clock = CLOCK_REALTIME;
static int test_clock_gettime(clockid_t clock, timespec *value) {
    if (fail_clock && clock == CLOCK_MONOTONIC) { errno = EINVAL; return -1; }
    const int rc = clock_gettime(clock, value);
    // Simulate a wall-clock rollback between obtaining a deadline and waiting.
    if (!rc && clock == CLOCK_REALTIME) value->tv_sec += 3;
    return rc;
}
static int test_condattr_setclock(pthread_condattr_t *attr, clockid_t clock) {
    selected_clock = clock;
    return fail_attr ? EINVAL : pthread_condattr_setclock(attr, clock);
}
static int test_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex, const timespec *until) {
    ++wait_calls;
    if (fail_wait) return wait_calls < 4 ? EINVAL : ETIMEDOUT;
    return pthread_cond_timedwait(cond, mutex, until);
}
#define clock_gettime test_clock_gettime
#define pthread_condattr_setclock test_condattr_setclock
#define pthread_cond_timedwait test_cond_timedwait
#include "../collector.cpp"
#undef clock_gettime
#undef pthread_condattr_setclock
#undef pthread_cond_timedwait

namespace nbt { namespace app {
Diag::Diag() {}
Diag::~Diag() {}
bool Diag::init() { return false; }
void Diag::cancel() {}
Diag::Status Diag::request(uint8_t, const uint8_t*, size_t, uint8_t*, size_t, size_t*, unsigned) { return kNoChannel; }
void log_info(const char*, ...) {}
} }

static DeckCollector *stalled() {
    DeckCollector *c = deck_telemetry_start(DECK_DRIVE);
    assert(c && selected_clock == CLOCK_MONOTONIC);
    c->has_worker = 1; // No worker signals done: exercise the timeout fallback.
    return c;
}
static void discard(DeckCollector *c) {
    pthread_cond_destroy(&c->done_cond);
    pthread_mutex_destroy(&c->mutex);
    delete c;
}
static void *finish_worker(void *arg) {
    DeckCollector *c = static_cast<DeckCollector *>(arg);
    pthread_mutex_lock(&c->mutex);
    c->done = 1;
    pthread_cond_signal(&c->done_cond);
    pthread_mutex_unlock(&c->mutex);
    return NULL;
}
int main() {
    fail_attr = true;
    assert(deck_telemetry_start(DECK_DRIVE) == NULL);
    fail_attr = false;

    DeckCollector *c = stalled();
    timespec before, after;
    clock_gettime(CLOCK_MONOTONIC, &before);
    assert(deck_telemetry_stop(c) == 0);
    clock_gettime(CLOCK_MONOTONIC, &after);
    double elapsed = after.tv_sec - before.tv_sec + (after.tv_nsec - before.tv_nsec) / 1e9;
    assert(elapsed >= 1.0 && elapsed < 2.8);
    discard(c);

    c = stalled();
    fail_wait = true; wait_calls = 0;
    assert(deck_telemetry_stop(c) == 0 && wait_calls == 1);
    fail_wait = false;
    discard(c);

    c = stalled();
    fail_clock = true; wait_calls = 0;
    assert(deck_telemetry_stop(c) == 0 && wait_calls == 0);
    fail_clock = false;
    discard(c);

    c = deck_telemetry_start(DECK_DRIVE);
    assert(c && deck_telemetry_stop(c) == 1);
    c = deck_telemetry_start(DECK_DRIVE);
    assert(c && pthread_create(&c->worker, NULL, finish_worker, c) == 0);
    c->has_worker = 1;
    assert(deck_telemetry_stop(c) == 1);
    std::puts("collector shutdown: monotonic timeout and failure paths passed");
}
