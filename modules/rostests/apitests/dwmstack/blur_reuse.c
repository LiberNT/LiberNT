/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that repainting part of a blurred window draws only that part again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#include <libernt/dwmprof.h>

#define REPAINTS 12
#define WIDTH    360
#define HEIGHT   240

typedef HRESULT (WINAPI *PROFILE_START)(ULONG *);
typedef HRESULT (WINAPI *PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

static VOID
PaintSquare(HWND Window, ULONG Step)
{
    RECT Square = {20, 20, 24, 36};
    HDC Dc = GetDC(Window);
    HBRUSH Brush = CreateSolidBrush((Step & 1) ? RGB(250, 250, 250) : RGB(10, 10, 10));

    FillRect(Dc, &Square, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    GdiFlush();
}

START_TEST(blur_reuse)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Dwm = &Snapshot.Domain[0];
    DWM_BLURBEHIND Blur = {DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, NULL, FALSE};
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PROFILE_START Start = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PROFILE_STOP Stop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    ULONGLONG Filtered = MAXULONGLONG, Drawn = MAXULONGLONG;
    ULONG Session = 0, Step;
    BOOL Enabled = FALSE;
    HWND Window;

    if (!Start || !Stop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
                             200, 160, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ok_hr(DwmEnableBlurBehindWindow(Window, &Blur), S_OK);
    for (Step = 0; Step < 4; ++Step)
    {
        PaintSquare(Window, Step);
        DwmFlush();
    }

    for (Step = 0; Step < REPAINTS; ++Step)
    {
        ULONGLONG Pixels;

        ok_hr(Start(&Session), S_OK);
        PaintSquare(Window, Step);
        ok_hr(DwmFlush(), S_OK);
        ok_hr(Stop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        ok(Snapshot.Available & 1, "The compositor returned no counters\n");
        Pixels = Dwm->Counter[DPT_BEGIN].Bytes / sizeof(ULONG);
        ok(Pixels != 0, "The compositor drew nothing for repaint %lu\n", Step);
        trace("%I64u blurs filtered, %I64u reused and %I64u pixels drawn in %I64u frames for repaint %lu\n",
              Dwm->Counter[DPT_BLUR_FILTER].Entered, Dwm->Counter[DPT_BLUR_HIT].Entered, Pixels,
              Dwm->Counter[DPT_BEGIN].Entered, Step);
        Filtered = min(Filtered, Dwm->Counter[DPT_BLUR_FILTER].Entered);
        Drawn = min(Drawn, Pixels);
    }
    /* Other windows can only add to a repaint, so the least of them is the repaint alone. */
    ok(Filtered == 0, "Every repaint filtered at least %I64u blurs again\n", Filtered);
    ok(Drawn < WIDTH * HEIGHT / 32, "Every repaint of a 4x16 square drew at least %I64u pixels again\n", Drawn);
    DestroyWindow(Window);
}
