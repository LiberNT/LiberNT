/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A primary chain never draws into a buffer that is on the display or waits for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <windef.h>
#include <hostrt.h>
#include "drivers/directx/dxgkrnl/present_queue_core.h"
#include "dll/directx/wine/d3d11/primary_reuse.h"

enum { MaxBuffers = 8, MaxLatency = 6, Frames = 40 };

static DXGK_PRESENT_LIMIT_CORE Limit;
static UINT Queue[MaxLatency], Queued, Shown;

static void DisplayTakesOne(void)
{
    UINT Index;

    HOST_CHECK(Queued != 0);
    Shown = Queue[0];
    for (Index = 1; Index < Queued; ++Index)
        Queue[Index - 1] = Queue[Index];
    --Queued;
    DxgkPresentLimitCoreRelease(&Limit);
}

static BOOL InUse(UINT Buffer)
{
    UINT Index;

    for (Index = 0; Index < Queued; ++Index)
        if (Queue[Index] == Buffer)
            return TRUE;
    return Buffer == Shown;
}

/* The display takes each buffer as late as the queue limit lets it. */
static UINT DrawnInUse(UINT Buffers, UINT Latency, UINT *Waits)
{
    UINT Frame, Next = 0, Wrong = 0;

    DxgkPresentLimitCoreInitialize(&Limit, NATIVE_DEFAULT_LATENCY);
    HOST_CHECK(NT_SUCCESS(DxgkPresentLimitCoreSet(&Limit, Latency, NATIVE_DEFAULT_LATENCY, MaxLatency)));
    Queued = 0;
    Shown = MaxBuffers;
    for (Frame = 0; Frame < Frames; ++Frame)
    {
        if (Frame >= Buffers && NativePrimaryMayBeShown(Buffers, Latency))
        {
            ++*Waits;
            while (Queued != 0)
                DisplayTakesOne();
        }
        Wrong += InUse(Next);
        while (!DxgkPresentLimitCoreTryReserve(&Limit))
            DisplayTakesOne();
        Queue[Queued++] = Next;
        Next = (Next + 1) % Buffers;
    }
    while (Queued != 0)
        DisplayTakesOne();
    HOST_CHECK(DxgkPresentLimitCoreGetReserved(&Limit) == 0);
    return Wrong;
}

int main(void)
{
    UINT Buffers, Latency, Waits, Wrong;

    for (Buffers = 2; Buffers <= MaxBuffers; ++Buffers)
    {
        for (Latency = 1; Latency <= MaxLatency; ++Latency)
        {
            Waits = 0;
            Wrong = DrawnInUse(Buffers, Latency, &Waits);
            HOST_CHECK_MSG(Wrong == 0, "%u buffers, %u queued: %u frames drawn into a buffer in use", Buffers, Latency, Wrong);
            HOST_CHECK_MSG((Waits == 0) == (Buffers >= Latency + 2), "%u buffers, %u queued: %u waits", Buffers, Latency, Waits);
        }
    }
    Waits = 0;
    HOST_CHECK(DrawnInUse(NATIVE_SCANOUT_BUFFERS, NATIVE_DEFAULT_LATENCY, &Waits) == 0 && Waits == 0);
    return HOST_CHECK_DONE();
}
