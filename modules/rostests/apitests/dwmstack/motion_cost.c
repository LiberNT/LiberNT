/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measures what the compositor spends per frame while a window moves or repaints
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#include <libernt/dwmprof.h>
#include <libernt/dwmpresenttracenames.h>

#include "idle_cost.h"

#define MOTION_FRAMES 120
#define MOTION_WIDTH  640
#define MOTION_HEIGHT 480

static const WCHAR MotionClass[] = L"DwmStackMotionCost";
static ULONG MotionPaints;

static LRESULT CALLBACK
MotionWndProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        RECT Band;
        LONG Y;

        for (Y = 0; Y < MOTION_HEIGHT; Y += 16)
        {
            HBRUSH Brush = CreateSolidBrush(RGB((Y + MotionPaints * 8) & 255, 96, 255 - (Y & 255)));

            SetRect(&Band, 0, Y, MOTION_WIDTH, Y + 16);
            FillRect(Dc, &Band, Brush);
            DeleteObject(Brush);
        }
        EndPaint(Window, &Paint);
        ++MotionPaints;
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
MotionReport(_In_ PCSTR Name, _In_ const IDLE_SAMPLE *Before, _In_ const IDLE_SAMPLE *After,
             _In_ ULONG Frames, _In_ LONGLONG Frequency)
{
    ULONGLONG ElapsedUs = ((After->Qpc - Before->Qpc) * 1000000ull) / (ULONGLONG)Frequency;
    ULONGLONG DwmUs = (After->DwmTime100ns - Before->DwmTime100ns) / 10;

    trace("%s %lu frames in %llu ms: dwm.exe %llu us CPU, %llu us CPU per frame, %llu us per frame\n",
          Name, Frames, ElapsedUs / 1000, DwmUs, DwmUs / Frames, ElapsedUs / Frames);
}

typedef HRESULT (WINAPI *MOTION_START)(ULONG *);
typedef HRESULT (WINAPI *MOTION_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);
static MOTION_START MotionStart;
static MOTION_STOP MotionStop;

/* The compositor's own stage costs, in microseconds per frame. */
static VOID
MotionStages(_In_ PCSTR Name, _In_ ULONG Session)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Domain = &Snapshot.Domain[0];
    ULONG Metric;

    ZeroMemory(&Snapshot, sizeof(Snapshot));
    if (!MotionStop || !Session || FAILED(MotionStop(Session, &Snapshot, sizeof(Snapshot))) ||
        !(Snapshot.Available & 1) || Domain->Frequency == 0)
        return;
    for (Metric = 0; Metric < DPT_METRIC_COUNT; ++Metric)
    {
        const DPT_COUNTER *Counter = &Domain->Counter[Metric];

        if (Counter->Entered != 0)
            trace("%s stage %s: %I64u calls, %I64u us per frame\n", Name, DptMetricName(Metric), Counter->Entered,
                  (Counter->Ticks * 1000000ull) / Domain->Frequency / MOTION_FRAMES);
    }
}

static VOID
MotionMove(_In_ HWND Window, _In_ PCSTR Name, _In_ LONGLONG Frequency)
{
    IDLE_SAMPLE Before, After;
    ULONG Frame, Session = 0;

    if (MotionStart && FAILED(MotionStart(&Session)))
        Session = 0;
    IdleSample(&Before);
    for (Frame = 0; Frame < MOTION_FRAMES; ++Frame)
    {
        SetWindowPos(Window, NULL, 64 + (LONG)(Frame % 60) * 6, 64 + (LONG)(Frame % 40) * 4, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        DwmFlush();
    }
    IdleSample(&After);
    ok(After.DwmFound, "dwm.exe exited during the move\n");
    MotionReport(Name, &Before, &After, MOTION_FRAMES, Frequency);
    MotionStages(Name, Session);
}

START_TEST(motion_cost)
{
    DWM_BLURBEHIND Blur = {DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, NULL, FALSE};
    DWORD Corner;
    DWORD Policy;
    HMODULE Profiler;
    WNDCLASSW Class = {0};
    IDLE_SAMPLE Before, After;
    LARGE_INTEGER Frequency;
    HWND Window;
    ULONG Frame;
    HRESULT Hr;

    QueryPerformanceFrequency(&Frequency);
    Profiler = LoadLibraryW(L"dwmprof.dll");
    if (Profiler)
    {
        MotionStart = (MOTION_START)GetProcAddress(Profiler, "DwmProfileStartCapture");
        MotionStop = (MOTION_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture");
    }
    Class.lpfnWndProc = MotionWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = MotionClass;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, MotionClass, L"motion cost", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             64, 64, MOTION_WIDTH, MOTION_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
        return;
    UpdateWindow(Window);
    Hr = DwmFlush();
    if (Hr == DWM_E_COMPOSITIONDISABLED)
    {
        skip("Composition is disabled\n");
        DestroyWindow(Window);
        return;
    }
    ok(SUCCEEDED(Hr), "DwmFlush failed, hr %#lx\n", Hr);

    IdleSample(&Before);
    if (!Before.DwmFound)
    {
        skip("dwm.exe is not running\n");
        DestroyWindow(Window);
        return;
    }
    MotionMove(Window, "move", Frequency.QuadPart);

    Hr = DwmEnableBlurBehindWindow(Window, &Blur);
    ok_hr(Hr, S_OK);
    if (SUCCEEDED(Hr))
    {
        ok_hr(DwmFlush(), S_OK);
        MotionMove(Window, "move with blur", Frequency.QuadPart);
        Blur.dwFlags = DWM_BB_ENABLE;
        Blur.fEnable = FALSE;
        ok_hr(DwmEnableBlurBehindWindow(Window, &Blur), S_OK);
    }

    Corner = DWMWCP_DONOTROUND;
    Hr = DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Corner, sizeof(Corner));
    ok(Hr == S_OK, "DWMWA_WINDOW_CORNER_PREFERENCE failed, hr %#lx\n", Hr);
    DwmFlush();
    MotionMove(Window, "move square", Frequency.QuadPart);

    Policy = DWMNCRP_DISABLED;
    Hr = DwmSetWindowAttribute(Window, DWMWA_NCRENDERING_POLICY, &Policy, sizeof(Policy));
    ok(Hr == S_OK, "DWMWA_NCRENDERING_POLICY failed, hr %#lx\n", Hr);
    DwmFlush();
    MotionMove(Window, "move without frame", Frequency.QuadPart);

    IdleSample(&Before);
    for (Frame = 0; Frame < MOTION_FRAMES; ++Frame)
    {
        InvalidateRect(Window, NULL, FALSE);
        UpdateWindow(Window);
        DwmFlush();
    }
    IdleSample(&After);
    ok(After.DwmFound, "dwm.exe exited during the repaint\n");
    MotionReport("repaint", &Before, &After, MOTION_FRAMES, Frequency.QuadPart);

    /* TODO: the compositor's cost per frame needs a non-timing check */
    DestroyWindow(Window);
    UnregisterClassW(MotionClass, Class.hInstance);
    if (Profiler)
        FreeLibrary(Profiler);
}
