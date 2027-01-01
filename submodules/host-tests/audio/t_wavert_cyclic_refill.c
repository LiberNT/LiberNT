/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A WaveRT half is refilled only once the hardware has left it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "dll/win32/audioses/reactos_wavert.h"

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static BOOL Locate(UINT64 Play, UINT64 Write, BOOL Notified, struct reactos_wavert_position *Position)
{
    struct reactos_wavert_signals Signals = { 0 };

    memset(Position, 0xcc, sizeof(*Position));
    return reactos_wavert_cyclic_position(480, 4, 1, Notified ? REACTOS_WAVERT_WAKE_SIGNAL : REACTOS_WAVERT_WAKE_PRODUCER,
                                          FALSE, Play, Write, &Signals, Position);
}

int main(void)
{
    struct reactos_wavert_position Position;

    CHECK(Locate(3776, 193, FALSE, &Position) && !Position.writable && !Position.advanced && Position.playing == 1,
          "a check without a notification does not end a half the link is still playing");
    CHECK(Locate(3776, 193, TRUE, &Position) && Position.writable && Position.advanced &&
          Position.playing == 0 && Position.released == 1,
          "the notification of a fetched half ends it and releases it");
    CHECK(Locate(64, 321, FALSE, &Position) && Position.writable && Position.advanced &&
          Position.playing == 0 && Position.released == 1,
          "a check after the link left the half ends it");
    CHECK(Locate(2900, 3157, FALSE, &Position) && !Position.advanced && Position.playing == 1,
          "a check in the middle of a half changes nothing");
    CHECK(Locate(1856, 2113, FALSE, &Position) && Position.writable && !Position.advanced &&
          Position.playing == 1 && Position.released == 0,
          "a check after the notification of a fetched half can still fill it and does not step back into it");
    CHECK(!Locate(3840, 0, TRUE, &Position), "a cursor past the buffer is refused");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
