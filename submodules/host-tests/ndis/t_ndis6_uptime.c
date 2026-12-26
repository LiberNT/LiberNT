/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NdisGetSystemUpTimeEx returns milliseconds
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 *
 * NdisGetSystemUpTimeEx is documented to give the milliseconds that elapsed since the computer restarted.
 */
#include <stdio.h>
#include <stddef.h>

#define VOID void
#define NTAPI
#define _Out_
typedef unsigned int ULONG;
typedef union { long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

static long long Ticks;
static ULONG Increment;
static VOID KeQueryTickCount(PLARGE_INTEGER Count) { Count->QuadPart = Ticks; }
static ULONG KeQueryTimeIncrement(VOID) { return Increment; }

static int Failures;
static int Checks;

#include "ndis_uptime_code.h"

static VOID Check(const char *Name, long long TickCount, ULONG TimeIncrement, long long Milliseconds)
{
    LARGE_INTEGER UpTime = {-1};

    Ticks = TickCount;
    Increment = TimeIncrement;
    NdisGetSystemUpTimeEx(&UpTime);
    Checks++;
    if (UpTime.QuadPart != Milliseconds)
        Failures++;
    printf("%s %s: %lld ms, expected %lld\n", UpTime.QuadPart == Milliseconds ? "ok  " : "FAIL", Name, UpTime.QuadPart, Milliseconds);
}

int main(void)
{
    NdisGetSystemUpTimeEx(NULL);
    Check("zero_ticks", 0, 156250, 0);
    Check("one_tick_rounds_down", 1, 156250, 15);
    Check("one_second_at_64_hz", 64, 156250, 1000);
    Check("one_second_at_100_hz", 100, 100000, 1000);
    Check("result_above_32_bits", 552960000LL, 156250, 8640000000LL);
    Check("tick_count_above_32_bits", 0x100000001LL, 156250, 67108864015LL);
    printf("ndis uptime: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
