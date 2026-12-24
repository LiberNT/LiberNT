/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A call lowers a stream at the rate measured on Windows 11, to silence too, and gives it back completely
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define RATE 48000

static float down, up;

static unsigned int frames_until(float *level, float target, unsigned int limit)
{
    unsigned int frame;

    for (frame = 0; *level != target && frame < limit; ++frame)
    {
        float next = step_duck_level(*level, target, down, up);

        HOST_CHECK(*level > target ? next < *level && next >= target : next > *level && next <= target);
        *level = next;
    }
    return frame;
}

int main(void)
{
    float level = 1.0f;
    unsigned int frames;

    down = powf(10.0f, -RENDER_DUCK_DB / (20.0f * RATE));
    up = powf(10.0f, RENDER_UNDUCK_DB / (20.0f * RATE));

    HOST_CHECK(step_duck_level(1.0f, 1.0f, down, up) == 1.0f);
    frames = frames_until(&level, 0.125893f, RATE);
    HOST_CHECK(level == 0.125893f && frames > RATE * 28 / 100 && frames < RATE * 32 / 100);
    frames = frames_until(&level, 1.0f, RATE);
    HOST_CHECK(level == 1.0f && frames < RATE / 25);
    frames = frames_until(&level, 0.0f, 2 * RATE);
    HOST_CHECK(level == 0.0f && frames < RATE * 14 / 10);
    HOST_CHECK(step_duck_level(0.0f, 0.0f, down, up) == 0.0f);
    frames = frames_until(&level, 1.0f, RATE);
    HOST_CHECK(level == 1.0f && frames < RATE / 5);
    return HOST_CHECK_DONE();
}
