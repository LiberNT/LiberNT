/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The refresh timing of the desktop computed from given vertical blanks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <dwmapi.h>
#include <d3dkmthk.h>

#define FREQUENCY 60000

static struct
{
    LONGLONG Now, VBlank;
    UINT Refreshes, Numerator, Denominator, WholeRate;
    BOOL NoDisplay, Removed;
    UINT Opened, Devices;
} Display;

static BOOL
StandInCounter(LARGE_INTEGER *Value)
{
    Value->QuadPart = Display.Now;
    return TRUE;
}

static BOOL
StandInFrequency(LARGE_INTEGER *Value)
{
    Value->QuadPart = FREQUENCY;
    return TRUE;
}

static BOOL
StandInSettings(LPCWSTR Name, DWORD Index, DEVMODEW *Mode)
{
    Mode->dmDisplayFrequency = Display.WholeRate;
    return TRUE;
}

static NTSTATUS
StandInOpen(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    if (Display.NoDisplay)
        return STATUS_UNSUCCESSFUL;
    Display.Opened++;
    Open->hAdapter = 0x40;
    Open->VidPnSourceId = 2;
    return 0;
}

static NTSTATUS
StandInCreate(D3DKMT_CREATEDEVICE *Create)
{
    ok(Create->hAdapter == 0x40, "A device on adapter %#x\n", Create->hAdapter);
    Create->hDevice = 0x80;
    Display.Devices++;
    return 0;
}

static NTSTATUS
StandInDestroy(const D3DKMT_DESTROYDEVICE *Destroy)
{
    ok(Destroy->hDevice == 0x80, "Device %#x destroyed\n", Destroy->hDevice);
    Display.Devices--;
    return 0;
}

static NTSTATUS
StandInClose(const D3DKMT_CLOSEADAPTER *Close)
{
    ok(Close->hAdapter == 0x40, "Adapter %#x closed\n", Close->hAdapter);
    return 0;
}

static NTSTATUS
StandInState(D3DKMT_GETDEVICESTATE *State)
{
    ok(State->hDevice == 0x80 && State->StateType == D3DKMT_DEVICESTATE_PRESENT && State->PresentState.VidPnSourceId == 2,
       "State %u of source %u was asked\n", State->StateType, State->PresentState.VidPnSourceId);
    if (Display.Removed)
        return STATUS_DEVICE_REMOVED;
    State->PresentState.PresentStats.SyncQPCTime.QuadPart = Display.VBlank;
    State->PresentState.PresentStats.SyncRefreshCount = Display.Refreshes;
    return 0;
}

static NTSTATUS
StandInQuery(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_CURRENTDISPLAYMODE *Mode = Query->pPrivateDriverData;

    ok(Query->Type == KMTQAITYPE_CURRENTDISPLAYMODE && Mode->VidPnSourceId == 2, "Query %u of source %u\n", Query->Type,
       Mode->VidPnSourceId);
    Mode->DisplayMode.RefreshRate.Numerator = Display.Numerator;
    Mode->DisplayMode.RefreshRate.Denominator = Display.Denominator;
    return 0;
}

#define DwmGetCompositionTimingInfo ComputedTiming
#define QueryPerformanceCounter StandInCounter
#define QueryPerformanceFrequency StandInFrequency
#define EnumDisplaySettingsW StandInSettings
#define D3DKMTOpenAdapterFromGdiDisplayName StandInOpen
#define D3DKMTCreateDevice StandInCreate
#define D3DKMTDestroyDevice StandInDestroy
#define D3DKMTCloseAdapter StandInClose
#define D3DKMTGetDeviceState StandInState
#define D3DKMTQueryAdapterInfo StandInQuery
#include "../../../../dll/win32/dwmapi/timing.c"

static void
Check(const char *Case, LONGLONG Now, LONGLONG VBlank, UINT Refreshes, QPC_TIME ExpectedVBlank, ULONGLONG ExpectedRefreshes,
      QPC_TIME ExpectedPeriod)
{
    DWM_TIMING_INFO Info;
    HRESULT Hr;

    Display.Now = Now;
    Display.VBlank = VBlank;
    Display.Refreshes = Refreshes;
    Info.cbSize = sizeof(Info);
    Hr = ComputedTiming(NULL, &Info);
    ok(Hr == S_OK, "%s: %#lx\n", Case, Hr);
    ok(Info.qpcVBlank == ExpectedVBlank, "%s: vertical blank at %I64u, expected %I64u\n", Case, Info.qpcVBlank, ExpectedVBlank);
    ok(Info.cRefresh == ExpectedRefreshes, "%s: %I64u refreshes, expected %I64u\n", Case, Info.cRefresh, ExpectedRefreshes);
    ok(Info.qpcRefreshPeriod == ExpectedPeriod, "%s: period %I64u, expected %I64u\n", Case, Info.qpcRefreshPeriod, ExpectedPeriod);
    ok(Info.rateRefresh.uiNumerator == Display.WholeRate && Info.rateRefresh.uiDenominator == 1, "%s: rate %u/%u\n", Case,
       Info.rateRefresh.uiNumerator, Info.rateRefresh.uiDenominator);
}

START_TEST(vblank_clock)
{
    Display.WholeRate = 60;
    Display.Numerator = 60;
    Display.Denominator = 1;
    Check("In the first refresh", 10900, 10300, 7, 10300, 7, 1000);
    Check("Again in the same refresh", 11200, 10300, 7, 10300, 7, 1000);
    Check("One refresh without an interrupt", 11400, 10300, 7, 11300, 8, 1000);
    Check("Three refreshes without an interrupt", 14100, 10300, 7, 13300, 10, 1000);
    Check("Interrupts are back, late by 5", 14500, 14305, 8, 14305, 11, 1000);
    Check("The same refresh, computed 5 early", 14600, 14300, 8, 14305, 11, 1000);
    Check("The next refresh, early by 15", 15290, 15290, 9, 15290, 12, 1000);
    ok(Display.Opened == 1 && Display.Devices == 1, "%u displays opened, %u devices\n", Display.Opened, Display.Devices);

    Display.WholeRate = 59;
    Display.Numerator = 60000;
    Display.Denominator = 1001;
    Check("A fractional rate", 16300, 16291, 10, 16291, 13, 1001);

    Display.Removed = TRUE;
    Check("The adapter restarts", 17000, 0, 0, 16291, 13, 1016);
    ok(Display.Devices == 0, "%u devices left on the old adapter\n", Display.Devices);
    Display.Removed = FALSE;
    Check("The new adapter counts from 0", 18400, 18290, 1, 18290, 15, 1001);
    ok(Display.Opened == 2 && Display.Devices == 1, "%u displays opened, %u devices\n", Display.Opened, Display.Devices);

    Display.WholeRate = 60;
    Display.Numerator = 0;
    Display.Denominator = 0;
    Check("A mode without a rate", 19500, 19290, 2, 19290, 16, 1000);
}
