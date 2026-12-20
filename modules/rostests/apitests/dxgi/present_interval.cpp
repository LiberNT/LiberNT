/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which windowed presents with a sync interval wait for the display
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dkmthk.h>
#include <assert.h>
#include "../../../../dll/directx/wine/dxgi/swapchain_rules.h"

#define SHOWN_REFRESHES 60
#define IDLE_REFRESHES 24

typedef NTSTATUS (APIENTRY *WAIT_FOR_VBLANK)(CONST D3DKMT_WAITFORVERTICALBLANKEVENT *);

typedef BOOL (WINAPI *QUERY_COUNTER)(LARGE_INTEGER *);

typedef BOOL (WINAPI *ENUM_SETTINGS)(LPCWSTR, DWORD, DEVMODEW *);
typedef NTSTATUS (APIENTRY *GET_DEVICE_STATE)(D3DKMT_GETDEVICESTATE *);
typedef HMONITOR (WINAPI *MONITOR_FROM_WINDOW)(HWND, DWORD);
typedef BOOL (WINAPI *GET_MONITOR_INFO)(HMONITOR, MONITORINFO *);

static WAIT_FOR_VBLANK WaitForVBlank;
static ENUM_SETTINGS EnumSettings;
static GET_DEVICE_STATE GetDeviceState;
static DWORD Hertz;
static UINT SampleRefreshes;
static LONGLONG SampleTime;
static QUERY_COUNTER QueryCounter;
static LARGE_INTEGER Frozen;
static LONG Waits;
static bool Hooked;
static MONITOR_FROM_WINDOW FromWindow;
static GET_MONITOR_INFO MonitorInfo;
static HMONITOR Real, Moved;

static NTSTATUS APIENTRY CountedWait(CONST D3DKMT_WAITFORVERTICALBLANKEVENT *Wait)
{
    InterlockedIncrement(&Waits);
    return Frozen.QuadPart ? 0 : WaitForVBlank(Wait);
}

static BOOL WINAPI FrozenCounter(LARGE_INTEGER *Counter)
{
    if (!Frozen.QuadPart)
        return QueryCounter(Counter);
    *Counter = Frozen;
    return TRUE;
}

static BOOL WINAPI ModeOfTest(LPCWSTR Device, DWORD Index, DEVMODEW *Mode)
{
    BOOL Result = EnumSettings(Device, Index, Mode);

    if (Result && Hertz)
        Mode->dmDisplayFrequency = Hertz;
    return Result;
}

static NTSTATUS APIENTRY StateOfTest(D3DKMT_GETDEVICESTATE *State)
{
    if (!SampleRefreshes || State->StateType != D3DKMT_DEVICESTATE_PRESENT)
        return GetDeviceState(State);
    State->PresentState.PresentStats.SyncRefreshCount = SampleRefreshes;
    State->PresentState.PresentStats.SyncQPCTime.QuadPart = SampleTime;
    return 0;
}

static HMONITOR WINAPI MonitorOfTest(HWND Window, DWORD Flags)
{
    return Moved ? Moved : FromWindow(Window, Flags);
}

static BOOL WINAPI InfoOfTest(HMONITOR Monitor, MONITORINFO *Info)
{
    return MonitorInfo(Moved && Monitor == Moved ? Real : Monitor, Info);
}

static bool ReplaceImport(HMODULE Module, void *Old, void *New)
{
    BYTE *Base = reinterpret_cast<BYTE *>(Module);
    IMAGE_NT_HEADERS *Headers = reinterpret_cast<IMAGE_NT_HEADERS *>(Base + reinterpret_cast<IMAGE_DOS_HEADER *>(Base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY &Directory = Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];

    bool Found = false;

    if (!Directory.VirtualAddress)
        return false;
    for (IMAGE_IMPORT_DESCRIPTOR *Import = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(Base + Directory.VirtualAddress); Import->Name; ++Import)
    {
        for (void **Slot = reinterpret_cast<void **>(Base + Import->FirstThunk); *Slot; ++Slot)
        {
            DWORD Protection;

            if (*Slot != Old || !VirtualProtect(Slot, sizeof(*Slot), PAGE_READWRITE, &Protection))
                continue;
            *Slot = New;
            Found = true;
            VirtualProtect(Slot, sizeof(*Slot), Protection, &Protection);
        }
    }
    return Found;
}

static void TestRefreshes(void)
{
    static const struct { LONGLONG VBlank, Then, Now; UINT Count; } Cases[] =
    {
        { 1000, 1010, 1090, 0 },
        { 1000, 1010, 1101, 1 },
        { 1100, 1010, 1101, 1 },
        { 1100, 1090, 1101, 1 },
        { 1100, 1101, 1199, 0 },
        { 1100, 1101, 1200, 1 },
        { 1000, 1010, 1310, 3 },
        { 1300, 1010, 1310, 3 },
        { 1000, 1010, 1010, 0 },
    };

    for (const auto &Case : Cases)
        ok(DxgiRefreshesBetween(Case.VBlank, 100, Case.Then, Case.Now) == Case.Count,
           "refresh at %ld, %ld to %ld: %u refreshes, expected %u\n", (LONG)Case.VBlank, (LONG)Case.Then, (LONG)Case.Now,
           DxgiRefreshesBetween(Case.VBlank, 100, Case.Then, Case.Now), Case.Count);
}

/* A frame is shown at the first refresh after its present, never at one whose interrupt had come before it */
static void TestShown(void)
{
    static const struct { UINT Refreshes; LONGLONG VBlank, Presented; UINT Known, Shown; } Cases[] =
    {
        { 131, 1000, 950, 129, 131 },
        { 131, 1000, 900, 129, 130 },
        { 131, 1000, 850, 129, 130 },
        { 131, 1000, 750, 128, 129 },
        { 131, 1000, 880, 0, 130 },
        { 2, 1000, 500, 0, 1 },
        /* The interrupt of the last refresh came late, and the clock puts the frame one refresh early */
        { 131, 1000, 880, 130, 131 },
        { 437, 5000, 4780, 436, 437 },
        { 437, 5000, 4680, 436, 437 },
    };

    for (const auto &Case : Cases)
        ok(DxgiShownRefresh(Case.Refreshes, Case.VBlank, 100, Case.Presented, Case.Known) == Case.Shown,
           "refresh %u at %ld, present at %ld after refresh %u: shown at %u, expected %u\n", Case.Refreshes, (LONG)Case.VBlank,
           (LONG)Case.Presented, Case.Known, DxgiShownRefresh(Case.Refreshes, Case.VBlank, 100, Case.Presented, Case.Known), Case.Shown);
}

static void TestWaits(void)
{
    static const struct { bool Flip; UINT Held, Interval, Refreshes; LONGLONG VBlank, Then, Now; UINT Count; } Cases[] =
    {
        /* A flip frame keeps its own interval, whatever the next one has */
        { true, 3, 1, 50, 1000, 1010, 1020, 3 },
        { true, 3, 1, 51, 1100, 1010, 1120, 2 },
        { true, 3, 1, 53, 1300, 1010, 1310, 0 },
        { true, 1, 3, 50, 1000, 1010, 1020, 1 },
        { true, 1, 3, 51, 1100, 1010, 1120, 0 },
        { true, 0, 1, 50, 1000, 1010, 1020, 0 },
        { true, 4, 0, 50, 1000, 1010, 1020, 0 },
        /* A copied frame waits for its own */
        { false, 3, 1, 50, 1000, 1010, 1020, 1 },
        { false, 1, 3, 50, 1000, 1010, 1020, 3 },
        { false, 1, 3, 51, 1100, 1010, 1120, 2 },
        { false, 0, 1, 50, 1000, 1010, 1020, 1 },
        { false, 4, 0, 50, 1000, 1010, 1020, 0 },
        /* The display gives no sample */
        { true, 1, 1, 0, 0, 1090, 1110, 1 },
        { true, 1, 1, 0, 0, 1090, 1190, 0 },
        { false, 1, 2, 0, 0, 1090, 1190, 1 },
        /* The refresh at 200 passed but its interrupt has not come, and the wait counts it */
        { true, 3, 1, 51, 100, 10, 201, 2 },
        { true, 3, 1, 52, 200, 10, 201, 1 },
        { false, 1, 2, 51, 100, 10, 199, 1 },
        { false, 1, 2, 51, 100, 10, 201, 0 },
        { true, 1, 1, 50, 1000, 1010, 1150, 0 },
        { true, 1, 1, 50, 1000, 1010, 1099, 1 },
        /* The last frame came after a refresh whose interrupt is still to come */
        { true, 1, 1, 50, 1000, 1150, 1160, 2 },
        { true, 4, 1, 50, 1000, 1390, 1395, 7 },
        /* The clock reads before the last reported refresh */
        { true, 4, 2, 60, 2000, 1000, 1000, 4 },
        /* The sample is four refreshes old, and older */
        { true, 1, 1, 50, 1000, 1390, 1400, 0 },
        { true, 1, 1, 50, 999, 1390, 1400, 1 },
        { true, 2, 1, 50, 1000, 9010, 9105, 2 },
        { true, 2, 1, 50, 1000, 9010, 9110, 1 },
    };

    for (const auto &Case : Cases)
    {
        UINT Count = DxgiRefreshesToWait(Case.Flip, Case.Held, Case.Interval, Case.Refreshes, Case.VBlank, 100, Case.Then, Case.Now, 0);

        ok(Count == Case.Count, "flip %d, %u then %u, sample %u at %ld, %ld to %ld: %u refreshes to wait, expected %u\n", Case.Flip,
           Case.Held, Case.Interval, Case.Refreshes, (LONG)Case.VBlank, (LONG)Case.Then, (LONG)Case.Now, Count, Case.Count);
    }
}

/* The last frame came after the interrupt of refresh Known, which the clock can place earlier */
static void TestWaitsAfterKnown(void)
{
    static const struct { UINT Held, Refreshes; LONGLONG VBlank, Then, Now; UINT Known, Count; } Cases[] =
    {
        { 3, 25, 1000, 880, 1010, 24, 2 },
        { 3, 26, 1100, 880, 1110, 24, 1 },
        { 3, 27, 1300, 880, 1310, 24, 0 },
        { 3, 25, 1000, 950, 1010, 24, 2 },
        { 3, 25, 1000, 880, 1010, 0, 1 },
        { 1, 25, 1000, 880, 1010, 24, 0 },
        /* The clock reads before the last reported refresh, and the interrupt of refresh Known came before now */
        { 4, 60, 2000, 1000, 1000, 58, 4 },
        /* A count above the last one reported is from another display */
        { 3, 25, 1000, 880, 1010, 26, 1 },
    };

    for (const auto &Case : Cases)
    {
        UINT Count = DxgiRefreshesToWait(true, Case.Held, 1, Case.Refreshes, Case.VBlank, 100, Case.Then, Case.Now, Case.Known);

        ok(Count == Case.Count, "%u held, sample %u at %ld, present at %ld after refresh %u, now %ld: %u refreshes to wait, expected %u\n",
           Case.Held, Case.Refreshes, (LONG)Case.VBlank, (LONG)Case.Then, Case.Known, (LONG)Case.Now, Count, Case.Count);
    }
}

static void TestQueue(void)
{
    static const struct { UINT Intervals[4], Refreshes, Count; } Cases[] =
    {
        { { 1, 1, 1 }, 0, 3 },
        { { 1, 1, 1 }, 1, 2 },
        { { 1, 1, 1 }, 3, 0 },
        { { 1, 1, 1 }, UINT_MAX, 0 },
        { { 4, 1, 2 }, 3, 3 },
        { { 4, 1, 2 }, 4, 2 },
        { { 4, 1, 2 }, 5, 1 },
        { { 4, 1, 2 }, 6, 1 },
        { { 4, 1, 2 }, 7, 0 },
        { { 0 }, 0, 0 },
    };

    for (const auto &Case : Cases)
    {
        DxgiFrameQueue Queue;

        for (UINT i = 0; Case.Intervals[i]; ++i)
            Queue.Add(Case.Intervals[i]);
        Queue.Pass(Case.Refreshes);
        ok(Queue.Count() == Case.Count, "%u, %u, %u after %u refreshes: %u frames left, expected %u\n", Case.Intervals[0],
           Case.Intervals[1], Case.Intervals[2], Case.Refreshes, Queue.Count(), Case.Count);
    }
    DxgiFrameQueue Queue;
    Queue.Add(4);
    Queue.Add(1);
    Queue.Pass(3);
    Queue.Pass(1);
    ok(Queue.Count() == 1, "4 and 1 after 3 and 1 refreshes: %u frames left\n", Queue.Count());
    Queue.Add(0);
    ok(Queue.Count() == 0, "a frame without an interval leaves %u frames\n", Queue.Count());
}

/* A program presents without a pause, on a display whose refreshes take Real and are expected every 100 */
static void TestQueueRate(void)
{
    static const struct { LONGLONG Real, Delay; bool Sampled; } Cases[] =
    {
        { 100, 0, true }, { 102, 0, true }, { 98, 0, true }, { 100, 7, true }, { 103, 5, true }, { 100, 0, false },
    };

    for (const auto &Case : Cases)
    {
        DxgiFrameQueue Queue(1000);
        UINT Accepted = 0;

        for (LONGLONG Now = 1000; Now < 1000 + 200 * Case.Real; ++Now)
        {
            LONGLONG Refresh = (Now - Case.Delay) / Case.Real;
            DxgiFrameQueue Next = Queue;

            Next.Advance(Case.Sampled ? (UINT)Refresh : 0, Case.Sampled ? Refresh * Case.Real + Case.Delay : 0, 100, Now);
            if (Next.Count() >= 3)
                continue;
            Next.Add(1);
            Queue = Next;
            ++Accepted;
        }
        ok(Accepted >= 200 && Accepted <= 204, "refreshes of %ld with a delay of %ld, sampled %d: %u frames in 200 refreshes\n",
           (LONG)Case.Real, (LONG)Case.Delay, Case.Sampled, Accepted);
    }

    DxgiFrameQueue Queue(1000);
    Queue.Advance(50, 1000, 100, 1010);
    for (UINT i = 0; i < 3; ++i)
        Queue.Add(1);
    Queue.Advance(51, 9000, 100, 9010);
    ok(Queue.Count() == 0, "a display that was idle leaves %u frames\n", Queue.Count());
}

/* A frame presented after the interrupt of refresh 130 is shown at 131, whose interrupt came more than a period late */
static void TestLateInterrupt(HWND Window, LONGLONG Start, LONGLONG Period)
{
    DxgiFrameStatistics Statistics;
    DXGI_FRAME_STATISTICS Stats;
    HRESULT Hr;

    Hertz = 60;
    SampleRefreshes = 130;
    SampleTime = Start - Period / 2;
    Frozen.QuadPart = Start;
    Statistics.Start(true);
    Statistics.Presented(1, true, 1);
    Statistics.RefreshesToWait(Window, true, 1);
    Statistics.Presented(2, true, 1);
    SampleRefreshes = 131;
    SampleTime = Start + Period * 6 / 5;
    Frozen.QuadPart = SampleTime + 1;
    Hr = Statistics.Query(Window, true, &Stats);
    ok(Hr == S_OK || Hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT, "the statistics %#lx\n", Hr);
    ok(Stats.PresentCount == 2, "the last frame shown is %u\n", Stats.PresentCount);
    ok(Stats.PresentRefreshCount == 131, "a frame presented after refresh 130 was shown at %u\n", Stats.PresentRefreshCount);
    ok(Stats.SyncRefreshCount == 131, "the last refresh is %u\n", Stats.SyncRefreshCount);
}

/* A frame with interval 3 presented after the interrupt of refresh 24 holds the display until refresh 27, although the
 * clock places it before refresh 24 once the interrupt of refresh 25 came late */
static void TestLateWait(HWND Window, LONGLONG Start, LONGLONG Period)
{
    DxgiFrameStatistics Statistics;
    UINT Count;

    Hertz = 60;
    SampleRefreshes = 24;
    SampleTime = Start - Period / 2;
    Frozen.QuadPart = Start;
    Statistics.Start(true);
    Statistics.Presented(1, true, 1);
    Statistics.RefreshesToWait(Window, true, 1);
    Statistics.Presented(2, true, 3);
    SampleRefreshes = 25;
    SampleTime = Start + Period * 6 / 5;
    Frozen.QuadPart = SampleTime + 1;
    Count = Statistics.RefreshesToWait(Window, true, 1);
    ok(Count == 2, "a frame with interval 3 presented after refresh 24 waits for %u refreshes after refresh 25\n", Count);
}

/* The window moves to a display that counts its refreshes from 12, and a frame is presented before the chain opens it */
static void TestMove(HWND Window, LONGLONG Start, LONGLONG Period)
{
    HMODULE Self = GetModuleHandleW(NULL);
    HMODULE User = GetModuleHandleW(L"user32.dll");
    DxgiFrameStatistics Statistics;
    DXGI_FRAME_STATISTICS Stats;
    HRESULT Hr;
    UINT Count;

    FromWindow = reinterpret_cast<MONITOR_FROM_WINDOW>(GetProcAddress(User, "MonitorFromWindow"));
    MonitorInfo = reinterpret_cast<GET_MONITOR_INFO>(GetProcAddress(User, "GetMonitorInfoW"));
    if (!FromWindow || !MonitorInfo)
    {
        skip("no monitor functions\n");
        return;
    }
    Real = FromWindow(Window, MONITOR_DEFAULTTOPRIMARY);
    ok(ReplaceImport(Self, reinterpret_cast<void *>(FromWindow), reinterpret_cast<void *>(MonitorOfTest)), "the monitor of the window is not replaced\n");
    ok(ReplaceImport(Self, reinterpret_cast<void *>(MonitorInfo), reinterpret_cast<void *>(InfoOfTest)), "the monitor information is not replaced\n");
    Hertz = 60;
    SampleRefreshes = 100;
    SampleTime = Start - Period / 2;
    Frozen.QuadPart = Start;
    Statistics.Start(true);
    Statistics.Presented(1, true, 1);
    Statistics.RefreshesToWait(Window, true, 1);
    Statistics.Presented(2, true, 1);
    SampleRefreshes = 101;
    SampleTime = Start + Period / 2;
    Frozen.QuadPart = Start + Period;
    Statistics.Presented(3, true, 1);
    Moved = reinterpret_cast<HMONITOR>(&Moved);
    SampleRefreshes = 12;
    SampleTime = Start + Period * 3 / 2;
    Frozen.QuadPart = SampleTime + 1;
    Hr = Statistics.Query(Window, true, &Stats);
    ok(Hr == S_OK || Hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT, "the statistics after the move %#lx\n", Hr);
    ok(Stats.PresentCount == 3, "after the move the last frame shown is %u\n", Stats.PresentCount);
    ok(Stats.PresentRefreshCount == 12, "after the move the last frame was shown at %u\n", Stats.PresentRefreshCount);
    ok(Stats.SyncRefreshCount == 12, "after the move the last refresh is %u\n", Stats.SyncRefreshCount);

    SampleRefreshes = 39;
    SampleTime = Start + Period * 2;
    Frozen.QuadPart = SampleTime + Period / 2;
    Statistics.Presented(4, true, 3);
    Moved = NULL;
    SampleRefreshes = 40;
    SampleTime = Frozen.QuadPart + Period * 6 / 5;
    Frozen.QuadPart = SampleTime + 1;
    Count = Statistics.RefreshesToWait(Window, true, 1);
    ok(Count == 1, "after a move back the refresh of another display makes a frame wait for %u refreshes\n", Count);
    Real = NULL;
}

/* The display changes from 60 to 120 Hz while a chain is open, and its refreshes get shorter */
static void TestModeChange(HWND Window)
{
    HMODULE Self = GetModuleHandleW(NULL);
    LARGE_INTEGER Frequency, Start;
    DxgiFrameStatistics Statistics, Fresh;
    LONGLONG Period;
    UINT Count;

    EnumSettings = reinterpret_cast<ENUM_SETTINGS>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "EnumDisplaySettingsW"));
    GetDeviceState = reinterpret_cast<GET_DEVICE_STATE>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTGetDeviceState"));
    if (!EnumSettings || !GetDeviceState)
    {
        skip("no display functions\n");
        return;
    }
    ok(ReplaceImport(Self, reinterpret_cast<void *>(EnumSettings), reinterpret_cast<void *>(ModeOfTest)), "the mode query is not replaced\n");
    ok(ReplaceImport(Self, reinterpret_cast<void *>(GetDeviceState), reinterpret_cast<void *>(StateOfTest)), "the device state is not replaced\n");
    ok(ReplaceImport(Self, reinterpret_cast<void *>(QueryCounter), reinterpret_cast<void *>(FrozenCounter)), "the clock of the test is not replaced\n");
    QueryPerformanceFrequency(&Frequency);
    QueryCounter(&Start);
    Period = Frequency.QuadPart / 120;
    Hertz = 60;
    SampleRefreshes = 100;
    SampleTime = Start.QuadPart - Period / 2;
    Frozen = Start;
    Statistics.Presented(1, true, 1);
    Count = Statistics.RefreshesToWait(Window, true, 1);
    if (Count != 1)
        skip("the display of the window cannot be opened: %u\n", Count);
    else
    {
        Hertz = 120;
        Frozen.QuadPart = Start.QuadPart;
        Fresh.Presented(1, true, 1);
        Frozen.QuadPart = Start.QuadPart + Period;
        Count = Statistics.RefreshesToWait(Window, true, 1);
        ok(Count == 0, "at 120 Hz an open chain waits for %u refreshes\n", Count);
        Count = Fresh.RefreshesToWait(Window, true, 1);
        ok(Count == 0, "at 120 Hz a new chain waits for %u refreshes\n", Count);
        TestLateInterrupt(Window, Start.QuadPart, Frequency.QuadPart / 60);
        TestLateWait(Window, Start.QuadPart, Frequency.QuadPart / 60);
        TestMove(Window, Start.QuadPart, Frequency.QuadPart / 60);
    }
    Hertz = 0;
    SampleRefreshes = 0;
    Frozen.QuadPart = 0;
}

static bool WaitRefreshes(UINT Count)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    D3DKMT_WAITFORVERTICALBLANKEVENT Wait = {};
    D3DKMT_CLOSEADAPTER Close = {};
    MONITORINFOEXW Info = {};
    NTSTATUS Status = 0;

    Info.cbSize = sizeof(Info);
    GetMonitorInfoW(MonitorFromPoint(POINT(), MONITOR_DEFAULTTOPRIMARY), reinterpret_cast<MONITORINFO *>(&Info));
    lstrcpynW(Open.DeviceName, Info.szDevice, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return false;
    Wait.hAdapter = Close.hAdapter = Open.hAdapter;
    Wait.VidPnSourceId = Open.VidPnSourceId;
    while (Count-- && Status >= 0)
        Status = WaitForVBlank(&Wait);
    D3DKMTCloseAdapter(&Close);
    return Status >= 0;
}

/* The refresh in which the last presented frame was shown */
enum SHOWN { Shown, NoRefreshCount, NotShown };

static SHOWN ShownAt(IDXGISwapChain1 *Chain, UINT *Refresh)
{
    DXGI_FRAME_STATISTICS Stats = {};
    UINT Last = 0;
    HRESULT Hr;

    Hr = Chain->GetLastPresentCount(&Last);
    ok(Hr == S_OK, "GetLastPresentCount %#lx\n", Hr);
    if (FAILED(Hr))
        return NotShown;
    for (UINT Refreshes = 0; Refreshes < SHOWN_REFRESHES; ++Refreshes)
    {
        Hr = Chain->GetFrameStatistics(&Stats);
        ok(Hr == S_OK || Hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT, "GetFrameStatistics %#lx\n", Hr);
        if (Hr == S_OK && Stats.PresentCount == Last)
        {
            *Refresh = Stats.PresentRefreshCount;
            trace("frame %u: present refresh %u, sync refresh %u at %I64d\n", Last, Stats.PresentRefreshCount,
                  Stats.SyncRefreshCount, Stats.SyncQPCTime.QuadPart);
            return Stats.SyncRefreshCount ? Shown : NoRefreshCount;
        }
        if (FAILED(Hr) && Hr != DXGI_ERROR_FRAME_STATISTICS_DISJOINT)
            return NotShown;
        if (!WaitRefreshes(1))
            return NotShown;
    }
    return NotShown;
}

static void TestMixed(IDXGISwapChain1 *Chain, DXGI_SWAP_EFFECT Effect)
{
    DXGI_FRAME_STATISTICS Stats = {};
    UINT First = 0, Second = 0;
    SHOWN Shown;
    HRESULT Hr;

    Hr = Chain->Present(4, 0);
    ok(Hr == S_OK, "effect %d: present with interval 4 %#lx\n", Effect, Hr);
    Waits = 0;
    Hr = Chain->Present(0, 0);
    ok(Hr == S_OK, "effect %d: present with interval 0 %#lx\n", Effect, Hr);
    ok(Waits == 0, "effect %d: a present with interval 0 waited for %ld refreshes\n", Effect, Waits);
    if (!DxgiIsFlipEffect(Effect))
        return;
    Hr = Chain->Present(3, 0);
    ok(Hr == S_OK, "effect %d: present with interval 3 %#lx\n", Effect, Hr);
    Shown = ShownAt(Chain, &First);
    if (Shown == NoRefreshCount)
    {
        skip("effect %d: this display counts no refreshes\n", Effect);
        return;
    }
    ok(Shown == ::Shown, "effect %d: the first frame is not in the statistics\n", Effect);
    if (Shown != ::Shown)
        return;
    Waits = 0;
    Hr = Chain->Present(1, 0);
    ok(Hr == S_OK, "effect %d: present with interval 1 %#lx\n", Effect, Hr);
    Hr = Chain->GetFrameStatistics(&Stats);
    ok(Hr == S_OK || Hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT, "effect %d: GetFrameStatistics after the present %#lx\n", Effect, Hr);
    ok(ShownAt(Chain, &Second) == ::Shown, "effect %d: the second frame is not in the statistics\n", Effect);
    trace("effect %d: interval 3 shown at refresh %u, the next frame at %u, after %ld waits that ended at refresh %u\n", Effect,
          First, Second, Waits, Stats.SyncRefreshCount);
    ok(Second - First >= 3, "effect %d: a frame with interval 3 was replaced after %u refreshes, the present returned at refresh %u\n",
       Effect, Second - First, Stats.SyncRefreshCount);
}

/* A flip chain refuses a frame that may not wait once its queue is full */
static void TestFullQueue(ID3D11Device *Device, IDXGISwapChain1 *Chain, DXGI_SWAP_EFFECT Effect, UINT Latency)
{
    IDXGIDevice1 *Dxgi = NULL;
    UINT Limit = Latency ? Latency : 3, Accepted = 0;
    HRESULT Hr;

    Hr = Device->QueryInterface(IID_PPV_ARGS(&Dxgi));
    ok(Hr == S_OK, "IDXGIDevice1: %#lx\n", Hr);
    if (!Dxgi)
        return;
    Hr = Dxgi->SetMaximumFrameLatency(Latency);
    ok(Hr == S_OK, "SetMaximumFrameLatency(%u): %#lx\n", Latency, Hr);
    if (!WaitRefreshes(IDLE_REFRESHES))
    {
        skip("no vertical blank on this display\n");
        Dxgi->SetMaximumFrameLatency(0);
        Dxgi->Release();
        return;
    }
    QueryCounter(&Frozen);
    Waits = 0;
    while (Accepted <= Limit && (Hr = Chain->Present(4, DXGI_PRESENT_DO_NOT_WAIT)) == S_OK)
        ++Accepted;
    ok(Hr == DXGI_ERROR_WAS_STILL_DRAWING, "effect %d, latency %u: %#lx after %u frames that may not wait\n", Effect, Latency, Hr, Accepted);
    ok(Waits == 0, "effect %d, latency %u: frames that may not wait waited for %ld refreshes\n", Effect, Latency, Waits);
    ok(Accepted == Limit, "effect %d, latency %u: %u frames that may not wait accepted\n", Effect, Latency, Accepted);
    Frozen.QuadPart = 0;
    Dxgi->SetMaximumFrameLatency(0);
    Dxgi->Release();
}

/* The clock of the runtime stands still, so every refresh of the last frame is still to come */
static void TestOutstanding(IDXGISwapChain1 *Chain, DXGI_SWAP_EFFECT Effect)
{
    RECT Outside = { 0, 0, 65, 48 };
    DXGI_PRESENT_PARAMETERS Parameters = { 1, &Outside, NULL, NULL };
    LONG Expected = !Hooked ? 0 : DxgiIsFlipEffect(Effect) ? 4 : 2;
    HRESULT Hr;

    QueryCounter(&Frozen);
    Hr = Chain->Present(4, 0);
    ok(Hr == S_OK, "effect %d: present with interval 4 %#lx\n", Effect, Hr);
    Waits = 0;
    Hr = Chain->Present(1, DXGI_PRESENT_ALLOW_TEARING);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "effect %d: tearing with an interval %#lx\n", Effect, Hr);
    ok(Waits == 0, "effect %d: a refused tearing present waited for %ld refreshes\n", Effect, Waits);
    Waits = 0;
    Hr = Chain->Present1(1, 0, &Parameters);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "effect %d: dirty rectangle outside the buffer %#lx\n", Effect, Hr);
    ok(Waits == 0, "effect %d: a refused dirty rectangle waited for %ld refreshes\n", Effect, Waits);
    Waits = 0;
    Hr = Chain->Present(1, DXGI_PRESENT_DO_NOT_WAIT);
    ok(Hr == S_OK || Hr == DXGI_ERROR_WAS_STILL_DRAWING, "effect %d: present that may not wait %#lx\n", Effect, Hr);
    ok(Waits == (Hooked && !DxgiIsFlipEffect(Effect) && Hr == S_OK), "effect %d: a present that may not wait waited for %ld refreshes\n", Effect, Waits);
    trace("effect %d: a present that may not wait returned %#lx\n", Effect, Hr);
    Hr = Chain->Present(4, 0);
    ok(Hr == S_OK, "effect %d: second present with interval 4 %#lx\n", Effect, Hr);
    Waits = 0;
    Hr = Chain->Present(2, 0);
    ok(Hr == S_OK, "effect %d: present with interval 2 %#lx\n", Effect, Hr);
    ok(Waits == Expected, "effect %d: a present with interval 2 after 4 waited for %ld refreshes, expected %ld\n", Effect, Waits, Expected);
    Frozen.QuadPart = 0;
}

static void TestPresents(ID3D11Device *Device, IDXGIFactory2 *Factory, HWND Window, DXGI_SWAP_EFFECT Effect, UINT Buffers)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 64, 48, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                   Buffers, DXGI_SCALING_STRETCH, Effect, DXGI_ALPHA_MODE_UNSPECIFIED, 0 };
    IDXGISwapChain1 *Chain = NULL;
    HRESULT Hr;

    Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "effect %d: CreateSwapChainForHwnd %#lx\n", Effect, Hr);
    if (!Chain)
        return;
    Waits = 0;
    Hr = Chain->Present(1, 0);
    ok(Hr == S_OK, "effect %d: first present %#lx\n", Effect, Hr);
    ok(Waits == 0, "effect %d: the first present waited for %ld refreshes\n", Effect, Waits);
    if (WaitRefreshes(2))
    {
        Waits = 0;
        Hr = Chain->Present(1, 0);
        ok(Hr == S_OK, "effect %d: late present %#lx\n", Effect, Hr);
        ok(Waits == 0, "effect %d: a present after its refresh waited for %ld more\n", Effect, Waits);
    }
    else
        skip("no vertical blank on this display\n");
    TestMixed(Chain, Effect);
    TestOutstanding(Chain, Effect);
    /* TODO: with more buffers the compositor can still hold the next one, and a frame is refused before the limit */
    if (DxgiIsFlipEffect(Effect) && Buffers == 2)
    {
        TestFullQueue(Device, Chain, Effect, 3);
        TestFullQueue(Device, Chain, Effect, 1);
        TestFullQueue(Device, Chain, Effect, 0);
    }
    Chain->Release();
}

START_TEST(present_interval)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    ID3D11Device *Device = NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    HWND Window;
    HRESULT Hr;

    TestRefreshes();
    TestWaits();
    TestWaitsAfterKnown();
    TestQueue();
    TestQueueRate();
    TestShown();
    WaitForVBlank = reinterpret_cast<WAIT_FOR_VBLANK>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTWaitForVerticalBlankEvent"));
    QueryCounter = reinterpret_cast<QUERY_COUNTER>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueryPerformanceCounter"));
    if (!Create || !WaitForVBlank || !QueryCounter)
    {
        skip("Direct3D 11 is unavailable\n");
        return;
    }
    Hr = Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(Hr))
        Hr = Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Hr == S_OK, "D3D11CreateDevice: %#lx\n", Hr);
    /* Windows 11 has no such import: its presents never wait this way, and the count stays 0 */
    Hooked = ReplaceImport(Runtime, reinterpret_cast<void *>(WaitForVBlank), reinterpret_cast<void *>(CountedWait));
    if (Hooked)
        ok(ReplaceImport(Runtime, reinterpret_cast<void *>(QueryCounter), reinterpret_cast<void *>(FrozenCounter)), "the runtime's clock is not replaced\n");
    Window = CreateWindowW(L"static", L"present_interval", WS_POPUP | WS_VISIBLE, 0, 0, 64, 48, NULL, NULL, NULL, NULL);
    if (Device && Window && SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)) &&
        SUCCEEDED(Adapter->GetParent(IID_PPV_ARGS(&Factory))))
    {
        TestPresents(Device, Factory, Window, DXGI_SWAP_EFFECT_FLIP_DISCARD, 3);
        TestPresents(Device, Factory, Window, DXGI_SWAP_EFFECT_FLIP_DISCARD, 2);
        TestPresents(Device, Factory, Window, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 2);
        TestPresents(Device, Factory, Window, DXGI_SWAP_EFFECT_DISCARD, 1);
    }
    if (Window)
        TestModeChange(Window);
    if (Factory) Factory->Release();
    if (Adapter) Adapter->Release();
    if (Dxgi) Dxgi->Release();
    if (Device) Device->Release();
    if (Window) DestroyWindow(Window);
}
