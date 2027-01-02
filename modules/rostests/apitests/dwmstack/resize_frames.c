/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that resizing or destroying windows while the compositor works fails no frame
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#include <libernt/dwmprof.h>
#include <libernt/dwmpresenttracenames.h>

#define RESIZE_STEPS 240

typedef HRESULT (WINAPI *RESIZE_START)(ULONG *);
typedef HRESULT (WINAPI *RESIZE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

static const WCHAR ResizeClass[] = L"DwmStackResizeFrames";

static LRESULT CALLBACK
ResizeWndProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        RECT Client;

        GetClientRect(Window, &Client);
        FillRect(Dc, &Client, (HBRUSH)(COLOR_HIGHLIGHT + 1));
        EndPaint(Window, &Paint);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
ResizePump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
FramesCheck(_In_ RESIZE_STOP Stop, _In_ ULONG Session)
{
    static DPT_SNAPSHOT Snapshot;
    ULONG Metric;
    HRESULT Hr;

    ZeroMemory(&Snapshot, sizeof(Snapshot));
    Hr = Stop(Session, &Snapshot, sizeof(Snapshot));
    ok(SUCCEEDED(Hr), "DwmProfileStopCapture failed, hr %#lx\n", Hr);
    ok(Snapshot.Available & 1, "No compositor counters, available %#lx\n", Snapshot.Available);
    if (FAILED(Hr) || !(Snapshot.Available & 1))
        return;
    ok(Snapshot.Domain[0].Counter[DPT_FRAME].Completed != 0, "No frame was composed\n");
    for (Metric = 0; Metric < DPT_METRIC_COUNT; ++Metric)
    {
        const DPT_COUNTER *Counter = &Snapshot.Domain[0].Counter[Metric];

        if (Counter->Entered != 0)
            trace("stage %s: entered %I64u, completed %I64u, failed %I64u\n", DptMetricName(Metric),
                  Counter->Entered, Counter->Completed, Counter->Failed);
        ok(Counter->Failed == 0, "Stage %s failed %I64u of %I64u times\n",
           DptMetricName(Metric), Counter->Failed, Counter->Completed);
    }
}

START_TEST(destroy_frames)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    RESIZE_START Start = Profiler ? (RESIZE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    RESIZE_STOP Stop = Profiler ? (RESIZE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    WNDCLASSW Class = {0};
    ULONG Session = 0, Step;
    HRESULT Hr;

    if (!Start || !Stop)
    {
        skip("The compositor profiler is unavailable\n");
        if (Profiler) FreeLibrary(Profiler);
        return;
    }
    Class.lpfnWndProc = ResizeWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ResizeClass;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    DwmFlush();
    Hr = Start(&Session);
    ok(SUCCEEDED(Hr), "DwmProfileStartCapture failed, hr %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        /* Every window is shown with its own surface and destroyed again, faster than frames compose. */
        for (Step = 0; Step < RESIZE_STEPS; ++Step)
        {
            HWND Window = CreateWindowExW(WS_EX_TOOLWINDOW, ResizeClass, L"destroy frames", WS_POPUP | WS_VISIBLE,
                                          96 + (LONG)(Step % 16) * 8, 96, 200 + (LONG)(Step % 24) * 4, 150,
                                          NULL, NULL, Class.hInstance, NULL);

            if (Window == NULL)
                continue;
            UpdateWindow(Window);
            ResizePump();
            DestroyWindow(Window);
        }
        DwmFlush();
        DwmFlush();
        FramesCheck(Stop, Session);
    }
    UnregisterClassW(ResizeClass, Class.hInstance);
    FreeLibrary(Profiler);
}

START_TEST(resize_frames)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    RESIZE_START Start = Profiler ? (RESIZE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    RESIZE_STOP Stop = Profiler ? (RESIZE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    WNDCLASSW Class = {0};
    ULONG Session = 0, Step;
    HWND Window;
    HRESULT Hr;

    if (!Start || !Stop)
    {
        skip("The compositor profiler is unavailable\n");
        if (Profiler) FreeLibrary(Profiler);
        return;
    }
    Class.lpfnWndProc = ResizeWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ResizeClass;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, ResizeClass, L"resize frames", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             64, 64, 320, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
    {
        FreeLibrary(Profiler);
        return;
    }
    UpdateWindow(Window);
    DwmFlush();
    Hr = Start(&Session);
    ok(SUCCEEDED(Hr), "DwmProfileStartCapture failed, hr %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        /* Every size gives the window a new surface, faster than frames compose. */
        for (Step = 0; Step < RESIZE_STEPS; ++Step)
        {
            SetWindowPos(Window, NULL, 0, 0, 320 + (LONG)(Step % 48) * 8, 240 + (LONG)(Step % 32) * 6,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            ResizePump();
        }
        DwmFlush();
        DwmFlush();
        FramesCheck(Stop, Session);
    }
    DestroyWindow(Window);
    UnregisterClassW(ResizeClass, Class.hInstance);
    FreeLibrary(Profiler);
}

static ULONG BetweenFlushes;

/* The first message after a new size comes before anything drew: a frame composed here has the size without its picture */
static LRESULT CALLBACK
BetweenWndProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCPAINT || Message == WM_ERASEBKGND)
    {
        ok_hr(DwmFlush(), S_OK);
        BetweenFlushes++;
    }
    return ResizeWndProc(Window, Message, WParam, LParam);
}

START_TEST(resize_between)
{
    static const SIZE Sizes[] = {{420, 300}, {200, 150}, {500, 160}, {220, 400}, {640, 440}};
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    RESIZE_START Start = Profiler ? (RESIZE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    RESIZE_STOP Stop = Profiler ? (RESIZE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    WNDCLASSW Class = {0};
    ULONG Session = 0, Step;
    HWND Window;
    HRESULT Hr;

    if (!Start || !Stop)
    {
        skip("The compositor profiler is unavailable\n");
        if (Profiler) FreeLibrary(Profiler);
        return;
    }
    Class.lpfnWndProc = BetweenWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmStackResizeBetween";
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"resize between", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             64, 64, 320, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window)
    {
        UpdateWindow(Window);
        DwmFlush();
        Hr = Start(&Session);
        ok(SUCCEEDED(Hr), "DwmProfileStartCapture failed, hr %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            for (Step = 0; Step < ARRAYSIZE(Sizes); ++Step)
            {
                BetweenFlushes = 0;
                SetWindowPos(Window, NULL, 0, 0, Sizes[Step].cx, Sizes[Step].cy,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                ok(BetweenFlushes != 0, "Step %lu: no message came before the drawing\n", Step);
                ResizePump();
            }
            DwmFlush();
            FramesCheck(Stop, Session);
        }
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    FreeLibrary(Profiler);
}
