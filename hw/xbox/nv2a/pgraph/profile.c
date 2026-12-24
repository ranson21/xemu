/*
 * QEMU Geforce NV2A profiling helpers
 *
 * Copyright (c) 2020-2024 Matt Borgerson
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

#include "hw/xbox/nv2a/nv2a_int.h"

NV2AStats g_nv2a_stats;

/*
 * Apex: the guest's frame rate, written down.
 *
 * xemu shows a frame rate in its own overlay and logs none, so a game that
 * stutters on a console nobody is sitting at with a keyboard leaves nothing
 * to read afterwards. With XEMU_FPS_LOG set, one line goes to stderr every
 * ten seconds: the average frames a second over those ten, the fewest in
 * any one of them, and the longest gap between two frames. Unset, this is
 * one branch a frame.
 */
static void nv2a_profile_log_frame(int64_t now)
{
    static int on = -1;
    static int64_t window_start, second_start, last;
    static int64_t frames, in_second, fewest, worst_us;

    if (on < 0) {
        on = getenv("XEMU_FPS_LOG") != NULL;
        window_start = second_start = last = now;
        fewest = INT64_MAX;
    }
    if (!on) {
        return;
    }

    int64_t gap = now - last;
    last = now;
    if (gap > worst_us) {
        worst_us = gap;
    }
    /* Whole seconds that have gone by; one with no frame in it counts as 0. */
    while (now - second_start >= 1000000) {
        if (in_second < fewest) {
            fewest = in_second;
        }
        in_second = 0;
        second_start += 1000000;
    }
    in_second++;
    frames++;

    if (now - window_start >= 10000000) {
        fprintf(stderr, "xemu-fps: avg=%.1f fewest=%" PRId64 " worst_ms=%.1f\n",
                frames * 1000000.0 / (now - window_start),
                fewest == INT64_MAX ? frames : fewest, worst_us / 1000.0);
        window_start = now;
        frames = 0;
        fewest = INT64_MAX;
        worst_us = 0;
    }
}

void nv2a_profile_increment(void)
{
    int64_t now = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
    const int64_t fps_update_interval = 250000;
    g_nv2a_stats.last_flip_time = now;

    static int64_t frame_count = 0;
    frame_count++;

    nv2a_profile_log_frame(now);

    static int64_t ts = 0;
    int64_t delta = now - ts;
    if (delta >= fps_update_interval) {
        g_nv2a_stats.increment_fps = frame_count * 1000000 / delta;
        ts = now;
        frame_count = 0;
    }
}

void nv2a_profile_flip_stall(void)
{
    int64_t now = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
    int64_t render_time = (now-g_nv2a_stats.last_flip_time)/1000;

    g_nv2a_stats.frame_working.mspf = render_time;
    g_nv2a_stats.frame_history[g_nv2a_stats.frame_ptr] =
        g_nv2a_stats.frame_working;
    g_nv2a_stats.frame_ptr =
        (g_nv2a_stats.frame_ptr + 1) % NV2A_PROF_NUM_FRAMES;
    g_nv2a_stats.frame_count++;
    memset(&g_nv2a_stats.frame_working, 0, sizeof(g_nv2a_stats.frame_working));
}

const char *nv2a_profile_get_counter_name(unsigned int cnt)
{
    const char *default_names[NV2A_PROF__COUNT] = {
        #define _X(x) stringify(x),
        NV2A_PROF_COUNTERS_XMAC
        #undef _X
    };

    assert(cnt < NV2A_PROF__COUNT);
    return default_names[cnt] + 10; /* 'NV2A_PROF_' */
}

int nv2a_profile_get_counter_value(unsigned int cnt)
{
    assert(cnt < NV2A_PROF__COUNT);
    unsigned int idx = (g_nv2a_stats.frame_ptr + NV2A_PROF_NUM_FRAMES - 1) %
                       NV2A_PROF_NUM_FRAMES;
    return g_nv2a_stats.frame_history[idx].counters[cnt];
}
