/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that reading an unchanged screen composes no new frame and that a read sees every change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <libernt/dwmprof.h>

typedef HRESULT(WINAPI *PFN_PROFILE_START)(ULONG *);
typedef HRESULT(WINAPI *PFN_PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define READS 64

static VOID
Paint(HWND Window, COLORREF Color)
{
    RECT Client;
    HBRUSH Brush = CreateSolidBrush(Color);
    HDC Dc = GetDC(Window);

    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, Brush);
    ReleaseDC(Window, Dc);
    DeleteObject(Brush);
}

START_TEST(screen_reads)
{
    static const COLORREF Colors[] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255) };
    static DPT_SNAPSHOT Snapshot;
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_PROFILE_START ProfileStart = Profiler ? (PFN_PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_PROFILE_STOP ProfileStop = Profiler ? (PFN_PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    HWND Window;
    ULONG Session = 0;
    COLORREF Pixel;
    HDC Screen;
    UINT i;

    if (!ProfileStart || !ProfileStop)
    {
        skip("The compositor profiler is not available\n");
        return;
    }
    Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 200, 200, 100,
                             100, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The window could not be created, error %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    Screen = GetDC(NULL);
    for (i = 0; i < ARRAYSIZE(Colors); i++)
    {
        Paint(Window, Colors[i]);
        Pixel = GetPixel(Screen, 250, 250);
        ok(Pixel == Colors[i], "The screen shows 0x%06lx after the window drew 0x%06lx\n", Pixel, Colors[i]);
    }

    ok(SUCCEEDED(DwmFlush()), "DwmFlush failed\n");
    GetPixel(Screen, 250, 250);
    ok(SUCCEEDED(ProfileStart(&Session)), "The compositor profile could not be started\n");
    for (i = 0; i < READS; i++)
    {
        /* A flush makes the compositor look for a new frame and find nothing to draw */
        ok(SUCCEEDED(DwmFlush()), "DwmFlush %u failed\n", i);
        Pixel = GetPixel(Screen, 250, 250);
        if (Pixel != Colors[ARRAYSIZE(Colors) - 1])
            break;
    }
    ok(i == READS, "Read %u of the unchanged screen gave 0x%06lx\n", i, Pixel);
    if (Session && SUCCEEDED(ProfileStop(Session, &Snapshot, sizeof(Snapshot))) && (Snapshot.Available & 1))
        ok(Snapshot.Domain[0].Counter[DPT_FRAME].Entered < READS / 4, "%I64u frames were composed for %u reads of an unchanged screen\n",
           Snapshot.Domain[0].Counter[DPT_FRAME].Entered, READS);
    else
        ok(0, "The compositor profile could not be read\n");
    ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
}
