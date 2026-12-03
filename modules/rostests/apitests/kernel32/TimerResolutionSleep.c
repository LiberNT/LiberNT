/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a one-millisecond timer resolution request makes the clock and a short sleep that fine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/kefuncs.h>

#define SLEEP_SAMPLES 10
#define SLEEP_ROUNDS 5

typedef UINT (WINAPI *PFN_TIME_PERIOD)(UINT);

static
double
AverageSleepMs(VOID)
{
    LARGE_INTEGER Frequency, Start, End;
    ULONG Sample;

    QueryPerformanceFrequency(&Frequency);
    Sleep(1);
    QueryPerformanceCounter(&Start);
    for (Sample = 0; Sample < SLEEP_SAMPLES; Sample++)
        Sleep(1);
    QueryPerformanceCounter(&End);

    return (End.QuadPart - Start.QuadPart) * 1000.0 / Frequency.QuadPart / SLEEP_SAMPLES;
}

static
double
MedianMs(
    _Inout_updates_(SLEEP_ROUNDS) double *Samples)
{
    ULONG Index, Next;
    double Value;

    for (Index = 1; Index < SLEEP_ROUNDS; Index++)
    {
        Value = Samples[Index];
        for (Next = Index; Next > 0 && Samples[Next - 1] > Value; Next--)
            Samples[Next] = Samples[Next - 1];
        Samples[Next] = Value;
    }
    return Samples[SLEEP_ROUNDS / 2];
}

START_TEST(TimerResolutionSleep)
{
    PFN_TIME_PERIOD pTimeBeginPeriod, pTimeEndPeriod;
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    ULONG Coarsest, Finest, Before, During = 0, After, Round;
    double Coarse[SLEEP_ROUNDS], Fine[SLEEP_ROUNDS], CoarseMs, FineMs;
    NTSTATUS Status;

    pTimeBeginPeriod = (PFN_TIME_PERIOD)GetProcAddress(Kernel32, "timeBeginPeriod");
    pTimeEndPeriod = (PFN_TIME_PERIOD)GetProcAddress(Kernel32, "timeEndPeriod");
    if (!pTimeBeginPeriod || !pTimeEndPeriod)
    {
        skip("timeBeginPeriod is not exported by kernel32\n");
        return;
    }

    Status = NtQueryTimerResolution(&Coarsest, &Finest, &Before);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (Finest > 10000)
    {
        skip("The clock cannot run at a millisecond (finest %lu)\n", Finest);
        return;
    }

    /* The two resolutions alternate so that a change in the host load falls on both */
    for (Round = 0; Round < SLEEP_ROUNDS; Round++)
    {
        Coarse[Round] = AverageSleepMs();

        ok_eq_uint(pTimeBeginPeriod(1), 0);

        if (Round == 0)
        {
            /* The granted period is reported, and a millisecond request gets one, or the finest the clock has */
            Status = NtQueryTimerResolution(&Coarsest, &Finest, &During);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(During <= 10000 && During >= Finest, "current resolution %lu after timeBeginPeriod(1), finest %lu\n", During, Finest);
        }

        Fine[Round] = AverageSleepMs();

        ok_eq_uint(pTimeEndPeriod(1), 0);
    }
    CoarseMs = MedianMs(Coarse);
    FineMs = MedianMs(Fine);

    /* Both sleeps run on the same machine, so the finer clock must show whatever its speed */
    if (Before >= 4 * During)
        ok(FineMs * 2 <= CoarseMs, "Sleep(1) took %.2f ms on average with a %lu resolution and %.2f ms with %lu\n",
           FineMs, During, CoarseMs, Before);
    else
        skip("The clock already ran at %lu before the request\n", Before);

    /* Letting go of the request gives back the resolution there was before it */
    Status = NtQueryTimerResolution(&Coarsest, &Finest, &After);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_eq_ulong(After, Before);
}
