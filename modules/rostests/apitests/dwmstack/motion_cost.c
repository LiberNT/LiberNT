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

START_TEST(motion_cost)
{
    WNDCLASSW Class = {0};
    IDLE_SAMPLE Before, After;
    LARGE_INTEGER Frequency;
    HWND Window;
    ULONG Frame;
    HRESULT Hr;

    QueryPerformanceFrequency(&Frequency);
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
    for (Frame = 0; Frame < MOTION_FRAMES; ++Frame)
    {
        SetWindowPos(Window, NULL, 64 + (LONG)(Frame % 60) * 6, 64 + (LONG)(Frame % 40) * 4, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        DwmFlush();
    }
    IdleSample(&After);
    ok(After.DwmFound, "dwm.exe exited during the move\n");
    MotionReport("move", &Before, &After, MOTION_FRAMES, Frequency.QuadPart);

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
}
