// clang++ -std=c++20 -Iruntime tests/fgauto_time_test.cpp -o fgauto_time_test && ./fgauto_time_test
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

#include "fgauto_time.h"

// Two seconds of a game at fps (its frames up to jitter ns early or late) on a display at hz: how many pictures, and the
// longest and shortest time between two
static void run(double hz, double fps, int64_t jitter, double want, double gap_lo, double gap_hi) {
    int64_t period = (int64_t)(1e9 / hz), next = 0, last = 0, shown = 0, lo = INT64_MAX, hi = 0;
    int n_all = 0;
    for (int i = 1; i <= (int)(2 * fps); i++) {
        int64_t now = (int64_t)(i * 1e9 / fps) + (i % 2 ? jitter : -jitter), at[5];
        float t[5];
        int n = auto_slots(last, now, period, next, t, at, 5);
        for (int k = 0; k < n; k++) {
            assert(t[k] > 0 && t[k] <= 1 && at[k] > last && at[k] <= now);
            if (i > 4) lo = std::min(lo, at[k] - shown), hi = std::max(hi, at[k] - shown), n_all++;
            shown = at[k];
        }
        last = now;
    }
    double rate = n_all / (2 - 4 / fps);
    printf("%.0f Hz, game %.0f: %.1f shown a second, %.2f to %.2f periods apart\n", hz, fps, rate, lo / (double)period, hi / (double)period);
    assert(rate > want * 0.97 && rate < want * 1.03 && lo > gap_lo * period && hi < gap_hi * period);
}

// Pictures at `rate` a second, off by up to jitter, on a display at hz whose refreshes are seen a little unevenly: how many
// refreshes got two of them, or none where one was due
static void refreshes(double hz, double rate, int64_t jitter) {
    const int64_t period = (int64_t)(1e9 / hz);
    int64_t last = 0, was = 0, left = 0, uneven = 0;
    const int n = 20000, step = (int)(hz / rate + 0.5);
    for (int i = 1; i <= n; i++) {
        const int64_t due = 1000000000 + (int64_t)(i * 1e9 / rate) + (i * 7919 % 101 - 50) * jitter / 50;
        const int64_t vb = 5000 + (due / period) * period + i * 31 % 7 * 10000;
        const int64_t at = on_refresh(due, was, last, vb, period);
        was = due;
        if (!at) { left++; continue; }
        const int64_t k = (at - 5000) / period - (last - 5000) / period;
        assert(k >= 1);                                                    // never two in one refresh
        if (last && k != step) uneven++;
        assert(std::abs(at - due) < 2 * period);
        last = at;
    }
    printf("%.3f Hz, %.0f pictures a second: %d left out, %d uneven of %d\n", hz, rate, (int)left, (int)uneven, n);
    assert(left + uneven < n / 500);
}

int main(void) {
    refreshes(239.964, 240, 300000);
    refreshes(239.964, 240, 1000000);
    refreshes(240, 239.6, 500000);
    refreshes(239.964, 120, 1000000);
    refreshes(143.998, 144, 500000);
    run(240, 60, 0, 240, 0.9, 1.1);
    run(240, 60, 500000, 240, 0.6, 1.4);
    run(239.964, 60, 0, 240, 0.7, 1.3);
    run(239.964, 60, 2500000, 240, 0.2, 1.95);               // (with four pictures an interval at most: 226)
    run(144, 60, 0, 144, 0.6, 1.4);
    run(120, 60, 500000, 120, 0.7, 1.3);
    run(60, 60, 500000, 60, 0.9, 1.1);
    run(120, 30, 0, 120, 0.9, 1.1);
    int64_t next = 0, at[4];
    float t[4];
    assert(auto_slots(100, 100, 10, next, t, at, 4) == 0);   // no time went by: nothing
    int64_t e = 0;
    const int64_t ms = 1000000, frame = 16666667;
    for (int i = 0; i < 40; i++) e = pace_delay(e, 5 * ms, frame);
    assert(e > 4 * ms && e <= 5 * ms);                       // up to what the GPU needs
    assert(pace_delay(e, 100 * ms, frame) == e);             // a hitch does not count
    for (int i = 0; i < 1500; i++) e = pace_delay(e, -5 * ms, frame);
    assert(e == 0);                                          // and back down
    assert(pace_delay(frame, 3 * frame, frame) == frame);    // a game frame at the most
    puts("fgauto_time: ok");
}
