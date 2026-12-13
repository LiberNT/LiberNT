/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a software compositor copies the opaque part of a glass frame and blurs only the glass
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#include <libernt/dwmframe.h>
#include "frame_work.h"

#define REPAINTS 12
#define WIDTH    800
#define HEIGHT   440
#define CAPTION  40
#define TINT     RGB(238, 245, 254)

static PROFILE_START ProfileStart;
static PROFILE_STOP ProfileStop;

static VOID
Paint(HWND Window, const RECT *Rect, ULONG Step)
{
    HDC Dc = GetDC(Window);
    HBRUSH Brush = CreateSolidBrush((Step & 1) ? RGB(250, 250, 250) : RGB(10, 10, 10));

    FillRect(Dc, Rect, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    GdiFlush();
}

static ULONGLONG
ShadedPixels(HWND Window, const RECT *Rect, PCSTR Name)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Dwm = &Snapshot.Domain[0];
    ULONGLONG Shaded = MAXULONGLONG;
    ULONG Session = 0, Step;

    for (Step = 0; Step < REPAINTS; ++Step)
    {
        ULONGLONG Pixels;

        ok_hr(ProfileStart(&Session), S_OK);
        Paint(Window, Rect, Step);
        ok_hr(DwmFlush(), S_OK);
        ok_hr(ProfileStop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        ok(Snapshot.Available & 1, "The compositor returned no counters\n");
        ok(Dwm->Counter[DPT_BEGIN].Bytes != 0, "The compositor drew nothing for %s %lu\n", Name, Step);
        Pixels = Dwm->Counter[DPT_SHARED_COMPOSE].Bytes / sizeof(ULONG);
        trace("%I64u pixels shaded in %I64u draws, %I64u blurs and %I64u frames for %s %lu\n", Pixels,
              Dwm->Counter[DPT_SHARED_COMPOSE].Entered, Dwm->Counter[DPT_BLUR_FILTER].Entered,
              Dwm->Counter[DPT_BEGIN].Entered, Name, Step);
        Shaded = min(Shaded, Pixels);
    }
    /* Other windows can only add to a repaint, so the least of them is the repaint alone. */
    return Shaded;
}

START_TEST(glass_frame)
{
    const RECT Content = {0, CAPTION, WIDTH, HEIGHT}, Below = {100, 10, 116, 26};
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    BOOL Enabled = FALSE;
    ULONGLONG Shaded;
    HWND Back, Glass;
    ULONG Step;

    ProfileStart = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    ProfileStop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    if (!ProfileStart || !ProfileStop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return;
    }
    if (!SoftwareCompositor())
    {
        skip("Only a software compositor copies opaque layers\n");
        return;
    }
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
                           100, 60, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Glass = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP,
                            100, 60, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Back != NULL && Glass != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Back || !Glass)
        goto Done;
    SetPropW(Glass, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    SetPropW(Glass, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_NONCLIENT);
    SetPropW(Glass, DWM_PROP_BACKDROP_NC_EXTEND, (HANDLE)(ULONG_PTR)(CAPTION + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(166 + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(40, 170));
    ShowWindow(Glass, SW_SHOWNOACTIVATE);
    for (Step = 0; Step < 4; ++Step)
    {
        Paint(Glass, &Content, Step);
        DwmFlush();
    }

    Shaded = ShadedPixels(Glass, &Content, "content repaint");
    ok(Shaded < WIDTH * HEIGHT / 4, "Every repaint of the opaque content shaded at least %I64u pixels\n", Shaded);
    Shaded = ShadedPixels(Back, &Below, "repaint below the glass");
    ok(Shaded < WIDTH * HEIGHT / 3, "Every repaint below the caption shaded at least %I64u pixels\n", Shaded);

Done:
    if (Glass)
        DestroyWindow(Glass);
    if (Back)
        DestroyWindow(Back);
}
