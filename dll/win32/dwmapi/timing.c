/*
 * PROJECT:     LiberNT Desktop Window Manager API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Refresh timing of the composed desktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <assert.h>
#include <dwmapi.h>
#include <d3dkmthk.h>
#include "timing.h"

#ifndef MILERR_MISMATCHED_SIZE
#define MILERR_MISMATCHED_SIZE _HRESULT_TYPEDEF_(0x88980090)
#endif

/* TimingDisplay holds one reference, every wait another; the last one closes the handles */
typedef struct _DWMP_DISPLAY
{
    volatile LONG References;
    WCHAR Name[CCHDEVICENAME];
    D3DKMT_HANDLE Adapter;
    D3DKMT_HANDLE Device;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID Source;
} DWMP_DISPLAY;

static SRWLOCK TimingLock = SRWLOCK_INIT;
static DWMP_DISPLAY *TimingDisplay;
static LONGLONG TimingVBlank;
static ULONGLONG TimingRefreshes;

static void
DwmpReleaseDisplay(DWMP_DISPLAY *Display)
{
    const LONG References = InterlockedDecrement(&Display->References);
    D3DKMT_DESTROYDEVICE Destroy = { Display->Device };
    D3DKMT_CLOSEADAPTER Close = { Display->Adapter };

    assert(References >= 0);
    if (References)
        return;
    if (Destroy.hDevice)
        D3DKMTDestroyDevice(&Destroy);
    if (Close.hAdapter)
        D3DKMTCloseAdapter(&Close);
    HeapFree(GetProcessHeap(), 0, Display);
}

static void
DwmpCloseDisplay(void)
{
    DWMP_DISPLAY *Display = TimingDisplay;

    TimingDisplay = NULL;
    if (Display)
        DwmpReleaseDisplay(Display);
}

static BOOL
DwmpOpenDisplay(const WCHAR *Name)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CREATEDEVICE Create;

    if (TimingDisplay && !lstrcmpW(TimingDisplay->Name, Name))
        return TRUE;
    DwmpCloseDisplay();
    ZeroMemory(&Open, sizeof(Open));
    lstrcpynW(Open.DeviceName, Name, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    TimingDisplay = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*TimingDisplay));
    if (!TimingDisplay)
    {
        D3DKMT_CLOSEADAPTER Close = { Open.hAdapter };

        D3DKMTCloseAdapter(&Close);
        return FALSE;
    }
    TimingDisplay->References = 1;
    TimingDisplay->Adapter = Open.hAdapter;
    TimingDisplay->Source = Open.VidPnSourceId;
    lstrcpynW(TimingDisplay->Name, Name, ARRAYSIZE(TimingDisplay->Name));
    ZeroMemory(&Create, sizeof(Create));
    Create.hAdapter = Open.hAdapter;
    if (D3DKMTCreateDevice(&Create) < 0)
    {
        DwmpCloseDisplay();
        return FALSE;
    }
    TimingDisplay->Device = Create.hDevice;
    return TRUE;
}

/* The last vertical blank the display reported, and how many it reported so far; both 0 when it reports none. */
static void
DwmpLastVBlank(LONGLONG *VBlank, ULONGLONG *Refreshes)
{
    D3DKMT_GETDEVICESTATE State;

    *VBlank = 0;
    *Refreshes = 0;
    ZeroMemory(&State, sizeof(State));
    State.hDevice = TimingDisplay->Device;
    State.StateType = D3DKMT_DEVICESTATE_PRESENT;
    State.PresentState.VidPnSourceId = TimingDisplay->Source;
    if (D3DKMTGetDeviceState(&State) < 0)
    {
        DwmpCloseDisplay();
        return;
    }
    *VBlank = State.PresentState.PresentStats.SyncQPCTime.QuadPart;
    *Refreshes = State.PresentState.PresentStats.SyncRefreshCount;
}

static LONGLONG
DwmpRefreshPeriod(LONGLONG Frequency, UINT WholeRate)
{
    D3DKMT_CURRENTDISPLAYMODE Mode;
    D3DKMT_QUERYADAPTERINFO Query;
    const D3DDDI_RATIONAL *Rate = &Mode.DisplayMode.RefreshRate;
    LONGLONG Period = Frequency / WholeRate;

    if (TimingDisplay)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.VidPnSourceId = TimingDisplay->Source;
        ZeroMemory(&Query, sizeof(Query));
        Query.hAdapter = TimingDisplay->Adapter;
        Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
        Query.pPrivateDriverData = &Mode;
        Query.PrivateDriverDataSize = sizeof(Mode);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0 && Rate->Numerator > Rate->Denominator && Rate->Denominator)
            Period = Frequency * Rate->Denominator / Rate->Numerator;
    }
    return Period > 0 ? Period : 1;
}

/* The display goes on refreshing while its interrupts are off, so whole periods are added to the last vertical blank it reported.
 * The count follows the vertical blanks handed out, because the display does not count those without an interrupt. */
static void
DwmpAdvanceTiming(LONGLONG Now, LONGLONG Period, LONGLONG VBlank, ULONGLONG Refreshes)
{
    LONGLONG Passed;

    assert(Period > 0);
    if (VBlank > Now)
        VBlank = Now;
    Passed = (Now - VBlank) / Period;
    VBlank += Passed * Period;
    if (TimingVBlank == 0)
    {
        TimingVBlank = VBlank;
        TimingRefreshes = Refreshes + Passed;
    }
    else if (VBlank - TimingVBlank > Period / 2)
    {
        TimingRefreshes += (VBlank - TimingVBlank + Period / 2) / Period;
        TimingVBlank = VBlank;
    }
    assert(TimingVBlank <= Now);
}

static void
DwmpPrimaryMonitor(MONITORINFOEXW *Monitor)
{
    const POINT Origin = { 0, 0 };

    ZeroMemory(Monitor, sizeof(*Monitor));
    Monitor->cbSize = sizeof(*Monitor);
    GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)Monitor);
}

BOOL
DwmpWaitForRefresh(void)
{
    D3DKMT_WAITFORVERTICALBLANKEVENT Wait;
    DWMP_DISPLAY *Display = NULL;
    MONITORINFOEXW Monitor;
    NTSTATUS Status;

    DwmpPrimaryMonitor(&Monitor);
    AcquireSRWLockExclusive(&TimingLock);
    if (DwmpOpenDisplay(Monitor.szDevice))
    {
        Display = TimingDisplay;
        InterlockedIncrement(&Display->References);
    }
    ReleaseSRWLockExclusive(&TimingLock);
    if (!Display)
        return FALSE;
    ZeroMemory(&Wait, sizeof(Wait));
    Wait.hAdapter = Display->Adapter;
    Wait.VidPnSourceId = Display->Source;
    Status = D3DKMTWaitForVerticalBlankEvent(&Wait);
    if (Status < 0)
    {
        /* The adapter may have restarted, so the next caller opens it again */
        AcquireSRWLockExclusive(&TimingLock);
        if (TimingDisplay == Display)
            DwmpCloseDisplay();
        ReleaseSRWLockExclusive(&TimingLock);
    }
    DwmpReleaseDisplay(Display);
    /* A wait that ran out saw no vertical blank */
    return Status == STATUS_SUCCESS;
}

/**********************************************************************
 *           DwmGetCompositionTimingInfo         (DWMAPI.@)
 */
HRESULT WINAPI
DwmGetCompositionTimingInfo(HWND Window, DWM_TIMING_INFO *Info)
{
    MONITORINFOEXW Monitor;
    LARGE_INTEGER Frequency, Now;
    LONGLONG VBlank = 0;
    ULONGLONG Refreshes = 0;
    UINT WholeRate = 60;
    DEVMODEW Mode;

    if (!Info)
        return E_INVALIDARG;
    if (Info->cbSize != sizeof(*Info))
        return MILERR_MISMATCHED_SIZE;
    if (Window)
        return E_INVALIDARG;

    DwmpPrimaryMonitor(&Monitor);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    if (EnumDisplaySettingsW(Monitor.szDevice[0] ? Monitor.szDevice : NULL, ENUM_CURRENT_SETTINGS, &Mode) &&
        Mode.dmDisplayFrequency > 1)
    {
        WholeRate = Mode.dmDisplayFrequency;
    }
    QueryPerformanceFrequency(&Frequency);

    /* TODO: the composition and frame counters stay 0 */
    ZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    Info->rateRefresh.uiNumerator = Info->rateCompose.uiNumerator = WholeRate;
    Info->rateRefresh.uiDenominator = Info->rateCompose.uiDenominator = 1;

    AcquireSRWLockExclusive(&TimingLock);
    if (DwmpOpenDisplay(Monitor.szDevice))
        DwmpLastVBlank(&VBlank, &Refreshes);
    Info->qpcRefreshPeriod = DwmpRefreshPeriod(Frequency.QuadPart, WholeRate);
    QueryPerformanceCounter(&Now);
    DwmpAdvanceTiming(Now.QuadPart, Info->qpcRefreshPeriod, VBlank, Refreshes);
    Info->qpcVBlank = TimingVBlank;
    Info->cRefresh = TimingRefreshes;
    ReleaseSRWLockExclusive(&TimingLock);
    return S_OK;
}
