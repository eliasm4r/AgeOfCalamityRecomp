// The times of frame generation "auto" (vk_fgauto.cpp), apart from Vulkan: tests/fgauto_time_test.cpp.
// auto_slots is from Inhale (https://github.com/mario-ttide/Inhale @ 3330b3ab, v0.9.1, GPL-3.0-or-later),
// gpu/vk/vk_framegen.cpp. Copyright (C) 2026 the Inhale contributors, the Longshot contributors, NotRexed and the
// Hookshot contributors.
#pragma once

#include <stdint.h>

#include <algorithm>
#include <cstdlib>

namespace {

/// The display's refreshes in the game frame's interval (last, now], next the first not given a frame yet (moved past
/// them). Each one's place between the two game frames in t (1: this one) and its time in at; most of them at the most,
/// those past it skipped. A timeline outside the interval (the first frame, a hitch) starts again at now.
int auto_slots(int64_t last, int64_t now, int64_t period, int64_t &next, float *t, int64_t *at, int most) {
    if (now <= last || period <= 0) return 0;
    if (next <= last || next > now + period) next = now;
    int n = 0;
    for (; next <= now; next += period)
        if (n < most) t[n] = (float)(next - last) / (float)(now - last), at[n++] = next;
    // A refresh within a quarter period of the game's frame shows that frame itself: at the game's rate the frames come
    // a little early or late (jitter), and without this nearly every refresh got a made frame at t near 1 and some game
    // frames none (their neighbour two). The timeline is pulled an eighth of the way to the frame, so that a game at the
    // display's rate (or a whole fraction of it) stays on it while the two clocks drift apart, and other rates hardly
    // change how many frames the display is given
    const int64_t snap = period / 4;
    if (next - now < snap) {
        n = std::min(n + 1, most);
        t[n - 1] = 1.0f, at[n - 1] = now, next += period + (now - next) / 8;
    } else if (n > 0 && now - (next - period) < snap) {
        t[n - 1] = 1.0f, at[n - 1] = now, next += (now - (next - period)) / 8;
    }
    return n;
}

/// The GPU's delay that the sets are shown at, from what the last set needed: its own delay (extra) and how late
/// (negative: early) its first picture could be shown against its time, and a millisecond to spare. The set's pictures are
/// done with the game frame's GPU work, so shown at times that did not wait for it, they came past them and went out at
/// once. Up by half of what is missing, down by little, over seconds (a scene whose need goes
/// up and down moved everything on the screen with it); at most a game frame. A hitch (a need
/// past four game frames) is not the GPU's pace and leaves it as it was. (Inhale's rule for its fixed multipliers: its
/// Auto counts from the hand-over, later than the pacer's time here by the replay.)
int64_t pace_delay(int64_t extra, int64_t need, int64_t frame) {
    if (frame <= 0 || need > 4 * frame) return extra;
    extra += need > extra ? (need - extra) / 2 : (need - extra) / 256;
    return std::clamp<int64_t>(extra, 0, frame);
}

/// When to present a picture due at `due` (the one before it: was_due, presented at last), so that each refresh of the
/// display gets one: the middle between two refreshes (vb: when one began, period apart), as many of them after the last as
/// the two are apart. Two clocks are never the same: once it is off by nearly a refresh it takes the nearest one, or 0
/// when the last picture has that one (this one is left out).
int64_t on_refresh(int64_t due, int64_t was_due, int64_t last, int64_t vb, int64_t period) {
    auto middle = [&](int64_t t) {
        int64_t n = t - vb, k = n / period - (n % period < 0);   // the refresh before t
        return vb + k * period + period / 2;
    };
    const int64_t near = middle(due);
    if (!last || due - was_due > 8 * period || due <= was_due) return near > last ? near : 0;
    const int64_t n = std::max<int64_t>(1, (due - was_due + period / 2) / period), next = middle(last + n * period);
    if (std::abs(next - due) * 10 <= period * 9 && next > last) return next;
    return near > last + period / 2 ? near : 0;
}

}   // namespace
