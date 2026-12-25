/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DwmFlush waits for the display when nothing of the caller is outstanding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <dwmapi.h>
#include <d3dkmthk.h>
#include <ndk/rtlfuncs.h>
#include <apitest_iathook.h>
#include <libernt/dwmframe.h>

typedef DWORD_PTR (NTAPI *PFN_CALL_ONE_PARAM)(DWORD_PTR Param, DWORD Routine);

static PFN_CALL_ONE_PARAM CallCompositor;
static NTSTATUS (APIENTRY *RealCloseAdapter)(const D3DKMT_CLOSEADAPTER *Close);
static NTSTATUS FlushStatus, WaitStatus, StateStatus;
static UINT Flushes, Waits, Delays, WaitSource, Closes, ClosesInWait;
static D3DKMT_HANDLE WaitAdapter;
static LONGLONG LastDelay, PinnedNow, PinnedVBlank;
static BOOL QueryInWait;

static DWORD_PTR NTAPI
AskCompositor(DWORD_PTR Param, DWORD Routine)
{
    if (Routine != DWM_ROUTINE_FLUSH)
        return CallCompositor(Param, Routine);
    Flushes++;
    return (DWORD_PTR)FlushStatus;
}

static NTSTATUS APIENTRY
WaitForDisplay(const D3DKMT_WAITFORVERTICALBLANKEVENT *Wait)
{
    DWM_TIMING_INFO Info = { sizeof(Info) };

    Waits++;
    WaitSource = Wait->VidPnSourceId;
    WaitAdapter = Wait->hAdapter;
    if (QueryInWait)
    {
        /* What another thread may do meanwhile: its query finds the device lost and gives the display up */
        StateStatus = STATUS_DEVICE_REMOVED;
        DwmGetCompositionTimingInfo(NULL, &Info);
        StateStatus = STATUS_SUCCESS;
        ClosesInWait = Closes;
    }
    return WaitStatus;
}

static NTSTATUS APIENTRY
CloseAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    Closes += WaitAdapter && Close->hAdapter == WaitAdapter;
    return RealCloseAdapter(Close);
}

static NTSTATUS APIENTRY
GetDeviceState(D3DKMT_GETDEVICESTATE *State)
{
    if (StateStatus != STATUS_SUCCESS)
        return StateStatus;
    State->PresentState.PresentStats.SyncQPCTime.QuadPart = PinnedVBlank;
    State->PresentState.PresentStats.SyncRefreshCount = 1000;
    return STATUS_SUCCESS;
}

static BOOL WINAPI
ReadClock(LARGE_INTEGER *Now)
{
    Now->QuadPart = PinnedNow;
    return TRUE;
}

static NTSTATUS NTAPI
DelayCaller(BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    Delays++;
    LastDelay = Interval->QuadPart;
    return STATUS_SUCCESS;
}

static void
Check(const char *Case, NTSTATUS Flush, NTSTATUS Wait, HRESULT Expected, UINT ExpectedWaits, UINT ExpectedDelays)
{
    DWM_TIMING_INFO Info = { sizeof(Info) };
    LARGE_INTEGER Frequency;
    LONGLONG Rest = 0;
    HRESULT Hr;

    FlushStatus = Flush;
    WaitStatus = Wait;
    Flushes = Waits = Delays = 0;
    LastDelay = 0;
    Hr = DwmFlush();
    ok(Hr == Expected, "%s: %#lx, expected %#lx\n", Case, Hr, Expected);
    ok(Flushes == 1, "%s: the compositor was asked %u times\n", Case, Flushes);
    ok(Waits == ExpectedWaits, "%s: %u waits for the display, expected %u\n", Case, Waits, ExpectedWaits);
    ok(Delays == ExpectedDelays, "%s: %u delays, expected %u\n", Case, Delays, ExpectedDelays);
    if (!ExpectedDelays)
        return;
    /* The clock stands still, so the rest of the refresh is known exactly */
    Hr = DwmGetCompositionTimingInfo(NULL, &Info);
    ok(Hr == S_OK, "%s: DwmGetCompositionTimingInfo returned %#lx\n", Case, Hr);
    QueryPerformanceFrequency(&Frequency);
    Rest = (PinnedNow - (LONGLONG)(Info.qpcVBlank + Info.qpcRefreshPeriod)) * 10000000 / Frequency.QuadPart;
    ok(Rest < 0, "%s: the refresh ended %I64d ago\n", Case, Rest);
    ok(LastDelay == Rest, "%s: a delay of %I64d, expected %I64d\n", Case, LastDelay, Rest);
}

static BOOL
TestReturn(void)
{
    BOOL Composed = FALSE;
    HRESULT Hr;

    Hr = DwmIsCompositionEnabled(&Composed);
    ok(Hr == S_OK, "DwmIsCompositionEnabled returned %#lx\n", Hr);
    Hr = DwmFlush();
    ok(Hr == (Composed ? S_OK : DWM_E_COMPOSITIONDISABLED), "DwmFlush returned %#lx, composition %d\n", Hr, Composed);
    return Composed;
}

START_TEST(flush_idle)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = { L"" };
    MONITORINFOEXW Monitor = { sizeof(Monitor) };
    ULONG_PTR RealWait = 0, RealDelay = 0, RealState = 0, RealClock = 0;
    DWM_TIMING_INFO Info = { sizeof(Info) };
    LARGE_INTEGER Now;
    const POINT Origin = { 0, 0 };
    HMODULE Dwmapi = GetModuleHandleW(L"dwmapi.dll");
    D3DKMT_CLOSEADAPTER Close;
    NTSTATUS Status;

    if (!TestReturn())
        return;
    if (!RedirectIat(Dwmapi, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)AskCompositor, (ULONG_PTR *)&CallCompositor))
        return;
    RedirectIat(Dwmapi, "gdi32.dll", "D3DKMTWaitForVerticalBlankEvent", (ULONG_PTR)WaitForDisplay, &RealWait);
    ok(RedirectIat(Dwmapi, "ntdll.dll", "NtDelayExecution", (ULONG_PTR)DelayCaller, &RealDelay), "Delays are not seen\n");
    RedirectIat(Dwmapi, "gdi32.dll", "D3DKMTGetDeviceState", (ULONG_PTR)GetDeviceState, &RealState);
    RedirectIat(Dwmapi, "gdi32.dll", "D3DKMTCloseAdapter", (ULONG_PTR)CloseAdapter, (ULONG_PTR *)&RealCloseAdapter);
    ok(DwmGetCompositionTimingInfo(NULL, &Info) == S_OK, "No refresh period\n");
    QueryPerformanceCounter(&Now);
    PinnedNow = Now.QuadPart;
    PinnedVBlank = PinnedNow - (LONGLONG)Info.qpcRefreshPeriod / 4;
    ok(RedirectIat(Dwmapi, "kernel32.dll", "QueryPerformanceCounter", (ULONG_PTR)ReadClock, &RealClock), "The clock goes on\n");
    ok(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Monitor), "No primary monitor\n");
    lstrcpynW(Open.DeviceName, Monitor.szDevice, _countof(Open.DeviceName));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    ok(Status == STATUS_SUCCESS, "The adapter of the display did not open: %#lx\n", Status);

    WaitSource = ~0u;
    Check("Nothing outstanding", STATUS_NOT_FOUND, STATUS_SUCCESS, S_OK, 1, 0);
    ok(WaitSource == Open.VidPnSourceId, "Waited for source %u, the primary is %u\n", WaitSource, Open.VidPnSourceId);
    Check("Again", STATUS_NOT_FOUND, STATUS_SUCCESS, S_OK, 1, 0);
    Check("A display without vertical blanks", STATUS_NOT_FOUND, STATUS_NOT_SUPPORTED, S_OK, 1, 1);
    Check("After the display failed once", STATUS_NOT_FOUND, STATUS_SUCCESS, S_OK, 1, 0);
    Check("No vertical blank came", STATUS_NOT_FOUND, STATUS_TIMEOUT, S_OK, 1, 1);
    Check("An update was shown", STATUS_SUCCESS, STATUS_SUCCESS, S_OK, 0, 0);
    Check("The compositor is stuck", STATUS_TIMEOUT, STATUS_SUCCESS, HRESULT_FROM_WIN32(ERROR_TIMEOUT), 0, 0);
    Check("No compositor", STATUS_DEVICE_NOT_READY, STATUS_SUCCESS, DWM_E_COMPOSITIONDISABLED, 0, 0);

    /* Whoever gives the display up during a wait must not close the adapter under it */
    QueryInWait = TRUE;
    Closes = ClosesInWait = 0;
    Check("A query during the wait", STATUS_NOT_FOUND, STATUS_SUCCESS, S_OK, 1, 0);
    QueryInWait = FALSE;
    ok(ClosesInWait == 0, "The adapter was closed %u times during the wait\n", ClosesInWait);
    ok(Closes == 1, "The adapter was closed %u times\n", Closes);
    WaitAdapter = 0;
    Check("After the query", STATUS_NOT_FOUND, STATUS_SUCCESS, S_OK, 1, 0);
    ok(WaitAdapter != 0, "Waited without an adapter\n");

    Close.hAdapter = Open.hAdapter;
    if (Status == STATUS_SUCCESS)
        D3DKMTCloseAdapter(&Close);
    RestoreIat(Dwmapi, "win32u.dll", "NtUserCallOneParam", (ULONG_PTR)CallCompositor);
    if (RealWait)
        RestoreIat(Dwmapi, "gdi32.dll", "D3DKMTWaitForVerticalBlankEvent", RealWait);
    if (RealDelay)
        RestoreIat(Dwmapi, "ntdll.dll", "NtDelayExecution", RealDelay);
    if (RealState)
        RestoreIat(Dwmapi, "gdi32.dll", "D3DKMTGetDeviceState", RealState);
    if (RealCloseAdapter)
        RestoreIat(Dwmapi, "gdi32.dll", "D3DKMTCloseAdapter", (ULONG_PTR)RealCloseAdapter);
    if (RealClock)
        RestoreIat(Dwmapi, "kernel32.dll", "QueryPerformanceCounter", RealClock);
}
