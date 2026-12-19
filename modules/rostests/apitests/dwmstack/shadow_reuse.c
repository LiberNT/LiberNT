/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a repaint inside a window builds no shadow again, its own or that of a window it covers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#include "frame_work.h"

#define REPAINTS 12
#define WIDTH    1000
#define HEIGHT   600
/* A shadow table has two rows with one texel of two floats for each column, at least as wide as the window */
#define TABLE_BYTES (WIDTH * 2 * 2 * sizeof(FLOAT))

static VOID
PaintSquare(HWND Window, ULONG Step)
{
    RECT Square = {WIDTH / 2, HEIGHT / 2, WIDTH / 2 + 4, HEIGHT / 2 + 16};
    HDC Dc = GetDC(Window);
    HBRUSH Brush = CreateSolidBrush((Step & 1) ? RGB(250, 250, 250) : RGB(10, 10, 10));

    FillRect(Dc, &Square, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    GdiFlush();
}

static VOID
CheckRepaints(PROFILE_START Start, PROFILE_STOP Stop, HWND Window, const char *What)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Dwm = &Snapshot.Domain[0];
    ULONGLONG Uploaded = MAXULONGLONG;
    ULONG Session = 0, Step;

    for (Step = 0; Step < 4; ++Step)
    {
        PaintSquare(Window, Step);
        DwmFlush();
    }

    for (Step = 0; Step < REPAINTS; ++Step)
    {
        ULONGLONG Bytes;

        ok_hr(Start(&Session), S_OK);
        PaintSquare(Window, Step);
        ok_hr(DwmFlush(), S_OK);
        ok_hr(Stop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        ok(Snapshot.Available & 1, "The compositor returned no counters\n");
        ok(Dwm->Counter[DPT_BEGIN].Bytes != 0, "The compositor drew nothing for repaint %lu\n", Step);
        Bytes = Dwm->Counter[DPT_CPU_UPLOAD].Bytes;
        trace("%s: %I64u bytes in %I64u uploads and %I64u frames for repaint %lu\n", What, Bytes,
              Dwm->Counter[DPT_CPU_UPLOAD].Entered, Dwm->Counter[DPT_BEGIN].Entered, Step);
        Uploaded = min(Uploaded, Bytes);
    }
    /* Other windows can only add to a repaint, so the least of them is the repaint alone. */
    ok(Uploaded < TABLE_BYTES, "%s: every repaint of a 4x16 square uploaded at least %I64u bytes\n", What, Uploaded);
}

START_TEST(shadow_reuse)
{
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PROFILE_START Start = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PROFILE_STOP Stop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    BOOL Enabled = FALSE;
    POINT Pointer = { 0 };
    HWND Window, Covered;

    if (!Start || !Stop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"shadow reuse", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             40, 40, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    /* A pointer drawn by the compositor is repainted with every frame; over the window it uncovers no shadow. */
    ok(GetCursorPos(&Pointer), "GetCursorPos failed, error %lu\n", GetLastError());
    ok(SetCursorPos(40 + WIDTH / 4, 40 + HEIGHT / 2), "SetCursorPos failed, error %lu\n", GetLastError());
    CheckRepaints(Start, Stop, Window, "Alone");

    /* The left edge of this window, and the shadow beside it, pass under the square. */
    Covered = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"covered", WS_OVERLAPPEDWINDOW, 40 + WIDTH / 2 + 20,
                              60, WIDTH, HEIGHT - 40, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Covered != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Covered)
    {
        ShowWindow(Covered, SW_SHOWNOACTIVATE);
        CheckRepaints(Start, Stop, Window, "Over the shadow of another window");
        DestroyWindow(Covered);
    }
    DestroyWindow(Window);
    SetCursorPos(Pointer.x, Pointer.y);
}
