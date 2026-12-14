/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare what the compositor shows after a change with a full redraw
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include "frame_work.h"

#define REDRAW_WIDTH  800
#define REDRAW_HEIGHT 520

static struct
{
    PROFILE_START Start;
    PROFILE_STOP Stop;
    HANDLE OpenTransition;
    HWND Shield, Trigger;
    HBITMAP Bitmaps[2];
    DWORD *Pixels[2];
    HDC Dc;
} Redraw;

static inline VOID
RedrawPump(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static inline VOID
RedrawRead(ULONG Index)
{
    HDC Screen = GetDC(NULL);
    HGDIOBJ Old = SelectObject(Redraw.Dc, Redraw.Bitmaps[Index]);

    ok(BitBlt(Redraw.Dc, 0, 0, REDRAW_WIDTH, REDRAW_HEIGHT, Screen, 0, 0, SRCCOPY), "The screen could not be read\n");
    GdiFlush();
    SelectObject(Redraw.Dc, Old);
    ReleaseDC(NULL, Screen);
}

/* A blur request draws the whole screen again, whatever window it names */
static inline VOID
RedrawWhole(VOID)
{
    static DPT_SNAPSHOT Snapshot;
    DWM_BLURBEHIND Blur = {DWM_BB_ENABLE, FALSE};
    ULONG Session = 0;

    ok_hr(Redraw.Start(&Session), S_OK);
    ok_hr(DwmEnableBlurBehindWindow(Redraw.Trigger, &Blur), S_OK);
    ok_hr(DwmFlush(), S_OK);
    ok_hr(Redraw.Stop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
    ok(Snapshot.Domain[0].Counter[DPT_BEGIN].Bytes / sizeof(ULONG) >=
           (ULONGLONG)GetSystemMetrics(SM_CXSCREEN) * GetSystemMetrics(SM_CYSCREEN),
       "Only %I64u pixels were drawn again\n", Snapshot.Domain[0].Counter[DPT_BEGIN].Bytes / sizeof(ULONG));
}

#define RedrawCheck(Subject, Change) RedrawCheck_(__LINE__, Subject, Change)
static inline VOID
RedrawCheck_(int Line, PCSTR Subject, PCSTR Change)
{
    ULONG Index, Wrong = 0, First = 0;

    RedrawPump();
    ok_(__FILE__, Line)(DwmFlush() == S_OK, "%s, %s: DwmFlush failed\n", Subject, Change);
    RedrawRead(0);
    RedrawWhole();
    RedrawRead(1);
    for (Index = 0; Index < REDRAW_WIDTH * REDRAW_HEIGHT; ++Index)
    {
        if ((Redraw.Pixels[0][Index] ^ Redraw.Pixels[1][Index]) & 0xFFFFFF)
        {
            if (Wrong++ == 0)
                First = Index;
        }
    }
    ok_(__FILE__, Line)(Wrong == 0, "%s, %s: %lu pixels were left out, the first at (%lu,%lu) is 0x%06lx instead of 0x%06lx\n",
                        Subject, Change, Wrong, First % REDRAW_WIDTH, First / REDRAW_WIDTH,
                        Redraw.Pixels[0][First] & 0xFFFFFF, Redraw.Pixels[1][First] & 0xFFFFFF);
}

/* The pixel the last change showed at a window's client point, before the full redraw */
#define ok_pixel(Window, X, Y, Color, What) ok_pixel_(__LINE__, Window, X, Y, Color, What)
static inline VOID
ok_pixel_(int Line, HWND Window, LONG X, LONG Y, COLORREF Color, PCSTR What)
{
    POINT Point = {X, Y};
    DWORD Pixel, Expected = GetRValue(Color) << 16 | GetGValue(Color) << 8 | GetBValue(Color);

    ClientToScreen(Window, &Point);
    if (Point.x < 0 || Point.y < 0 || Point.x >= REDRAW_WIDTH || Point.y >= REDRAW_HEIGHT)
    {
        ok_(__FILE__, Line)(FALSE, "%s is at (%ld,%ld), outside the checked area\n", What, Point.x, Point.y);
        return;
    }
    Pixel = Redraw.Pixels[0][Point.y * REDRAW_WIDTH + Point.x] & 0xFFFFFF;
    ok_(__FILE__, Line)(Pixel == Expected, "%s shows 0x%06lx instead of 0x%06lx\n", What, Pixel, Expected);
}

static inline VOID
RedrawClose(VOID)
{
    if (Redraw.Trigger)
        DestroyWindow(Redraw.Trigger);
    if (Redraw.Shield)
        DestroyWindow(Redraw.Shield);
    if (Redraw.OpenTransition)
        SetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION, Redraw.OpenTransition);
    DeleteDC(Redraw.Dc);
    DeleteObject(Redraw.Bitmaps[0]);
    DeleteObject(Redraw.Bitmaps[1]);
}

/* Hides the desktop behind a still window, so that only the test changes the checked area */
static inline BOOL
RedrawOpen(VOID)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    BITMAPINFO Info = {{sizeof(Info.bmiHeader), REDRAW_WIDTH, -REDRAW_HEIGHT, 1, 32, BI_RGB}};
    BOOL Enabled = FALSE, Off = TRUE;
    ULONG Index;

    Redraw.Start = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    Redraw.Stop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    if (!Redraw.Start || !Redraw.Stop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return FALSE;
    }
    Redraw.Dc = CreateCompatibleDC(NULL);
    for (Index = 0; Index < ARRAYSIZE(Redraw.Bitmaps); ++Index)
    {
        Redraw.Bitmaps[Index] = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Redraw.Pixels[Index], NULL, 0);
        ok(Redraw.Bitmaps[Index] != NULL, "CreateDIBSection failed, error %lu\n", GetLastError());
        if (!Redraw.Bitmaps[Index])
            return FALSE;
    }
    Redraw.OpenTransition = RemovePropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION);
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) - 1, GetSystemMetrics(SM_CYSCREEN) / 2);
    Redraw.Shield = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP,
                                    0, 0, REDRAW_WIDTH + 100, REDRAW_HEIGHT + 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Redraw.Trigger = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL,
                                     GetModuleHandleW(NULL), NULL);
    ok(Redraw.Shield != NULL && Redraw.Trigger != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Redraw.Shield || !Redraw.Trigger)
        return FALSE;
    DwmSetWindowAttribute(Redraw.Shield, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
    ShowWindow(Redraw.Shield, SW_SHOWNOACTIVATE);
    UpdateWindow(Redraw.Shield);
    RedrawCheck("empty scene", "opened");
    return TRUE;
}
