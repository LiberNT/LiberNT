/*
 * PROJECT:     LiberNT Desktop Window Manager API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waiting for the desktop to show the caller's updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <dwmapi.h>
#include <ndk/kefuncs.h>
#include <ndk/rtlfuncs.h>
#include <libernt/dwmframe.h>
#include "timing.h"

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine);

/* Sleeps to the end of the current refresh, as far as the timing information knows it */
static void
DwmpSleepThroughRefresh(void)
{
    LARGE_INTEGER Frequency, Now, Delay;
    DWM_TIMING_INFO Info;

    Info.cbSize = sizeof(Info);
    if (FAILED(DwmGetCompositionTimingInfo(NULL, &Info)))
        return;
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Now);
    Delay.QuadPart = (Now.QuadPart - (LONGLONG)(Info.qpcVBlank + Info.qpcRefreshPeriod)) * 10000000 / Frequency.QuadPart;
    if (Delay.QuadPart < 0)
        NtDelayExecution(FALSE, &Delay);
}

/**********************************************************************
 *           DwmFlush         (DWMAPI.@)
 */
HRESULT WINAPI
DwmFlush(void)
{
    NTSTATUS Status;

    if (!GdiFlush())
        return E_FAIL;
    Status = (NTSTATUS)NtUserCallOneParam(0, DWM_ROUTINE_FLUSH);
    if (Status == STATUS_DEVICE_NOT_READY)
        return DWM_E_COMPOSITIONDISABLED;
    if (Status == STATUS_TIMEOUT)
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if (Status == STATUS_NOT_FOUND)
    {
        /* Nothing of the caller is outstanding; it still waits for a refresh, without making the compositor draw */
        if (!DwmpWaitForRefresh())
            DwmpSleepThroughRefresh();
        return S_OK;
    }
    return NT_SUCCESS(Status) ? S_OK : HRESULT_FROM_WIN32(RtlNtStatusToDosError(Status));
}
