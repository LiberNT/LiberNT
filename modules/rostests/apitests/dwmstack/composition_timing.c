/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DwmGetCompositionTimingInfo follows the vertical blanks of the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <d3dkmthk.h>

#define MILERR_MISMATCHED_SIZE_VALUE ((HRESULT)0x88980090)

static void
TestArguments(void)
{
    DWM_TIMING_INFO Info;
    HRESULT Hr;

    Hr = DwmGetCompositionTimingInfo(NULL, NULL);
    ok(Hr == E_INVALIDARG, "No structure: %#lx\n", Hr);
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info) - 1;
    Hr = DwmGetCompositionTimingInfo(NULL, &Info);
    ok(Hr == MILERR_MISMATCHED_SIZE_VALUE, "Wrong size: %#lx\n", Hr);
    Info.cbSize = sizeof(Info);
    Hr = DwmGetCompositionTimingInfo(GetDesktopWindow(), &Info);
    ok(Hr == E_INVALIDARG, "With a window: %#lx\n", Hr);
    Info.cbSize = sizeof(Info) - 1;
    Hr = DwmGetCompositionTimingInfo(GetDesktopWindow(), &Info);
    ok(Hr == MILERR_MISMATCHED_SIZE_VALUE, "Wrong size with a window: %#lx\n", Hr);
}

/* Any clock of the display's rate passes a boundary during the second and third of three refreshes */
static void
TestVerticalBlanks(void)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = { L"" };
    D3DKMT_WAITFORVERTICALBLANKEVENT Wait = { 0 };
    MONITORINFOEXW Monitor = { sizeof(Monitor) };
    D3DKMT_CLOSEADAPTER Close;
    DWM_TIMING_INFO First, Second;
    LARGE_INTEGER Before, After;
    const POINT Origin = { 0, 0 };
    NTSTATUS Status = 0;
    BOOL Composed = FALSE;
    HRESULT Hr;
    UINT i;

    Hr = DwmIsCompositionEnabled(&Composed);
    ok(Hr == S_OK, "DwmIsCompositionEnabled returned %#lx\n", Hr);
    if (!Composed)
    {
        skip("There is no compositor\n");
        return;
    }
    First.cbSize = Second.cbSize = sizeof(First);
    Hr = DwmGetCompositionTimingInfo(NULL, &First);
    ok(Hr == S_OK, "DwmGetCompositionTimingInfo returned %#lx\n", Hr);
    ok(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Monitor), "No primary monitor\n");
    lstrcpynW(Open.DeviceName, Monitor.szDevice, _countof(Open.DeviceName));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    ok(Status == 0, "The adapter of the display did not open: %#lx\n", Status);
    if (Hr != S_OK || Status != 0)
        return;
    Wait.hAdapter = Open.hAdapter;
    Wait.VidPnSourceId = Open.VidPnSourceId;
    QueryPerformanceCounter(&Before);
    for (i = 0; i < 3 && Status == 0; i++)
        Status = D3DKMTWaitForVerticalBlankEvent(&Wait);
    ok(Status == 0, "D3DKMTWaitForVerticalBlankEvent returned %#lx\n", Status);
    Hr = DwmGetCompositionTimingInfo(NULL, &Second);
    QueryPerformanceCounter(&After);
    ok(Hr == S_OK, "DwmGetCompositionTimingInfo returned %#lx\n", Hr);
    ok(Second.cRefresh > First.cRefresh, "Three refreshes later the refresh count went from %I64u to %I64u\n", First.cRefresh,
       Second.cRefresh);
    ok(Second.qpcVBlank >= (QPC_TIME)Before.QuadPart && Second.qpcVBlank <= (QPC_TIME)After.QuadPart,
       "The last vertical blank was at %I64u, the wait went from %I64u to %I64u\n", Second.qpcVBlank, Before.QuadPart,
       After.QuadPart);
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
}

START_TEST(composition_timing)
{
    TestArguments();
    TestVerticalBlanks();
}
