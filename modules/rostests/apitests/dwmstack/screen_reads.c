/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that reading an unchanged screen composes no new frame and that a read sees every change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <tlhelp32.h>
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

static VOID
CheckDraw(HDC Screen, HWND Window, COLORREF Color, PCSTR When)
{
    COLORREF Pixel;

    Paint(Window, Color);
    Pixel = GetPixel(Screen, 250, 250);
    ok(Pixel == Color, "%s, the screen shows 0x%06lx after the window drew 0x%06lx\n", When, Pixel, Color);
}

static VOID
CheckFrames(HDC Screen, COLORREF Color)
{
    static DPT_SNAPSHOT Snapshot;
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_PROFILE_START ProfileStart = Profiler ? (PFN_PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_PROFILE_STOP ProfileStop = Profiler ? (PFN_PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    ULONG Session = 0;
    COLORREF Pixel = CLR_INVALID;
    HRESULT Hr;
    UINT i;

    if (!ProfileStart || !ProfileStop)
    {
        skip("The compositor profiler is not available\n");
        return;
    }
    Hr = ProfileStart(&Session);
    ok(Hr == S_OK, "The compositor profile could not be started: %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    for (i = 0; i < READS; i++)
    {
        /* A flush makes the compositor look for a new frame and find nothing to draw */
        Hr = DwmFlush();
        Pixel = GetPixel(Screen, 250, 250);
        if (Hr != S_OK || Pixel != Color)
            break;
    }
    ok(i == READS, "Read %u of the unchanged screen gave 0x%06lx, DwmFlush %#lx\n", i, Pixel, Hr);
    Hr = ProfileStop(Session, &Snapshot, sizeof(Snapshot));
    ok(Hr == S_OK && (Snapshot.Available & 1), "The compositor profile could not be read: %#lx\n", Hr);
    if (Hr == S_OK && (Snapshot.Available & 1))
        ok(Snapshot.Domain[0].Counter[DPT_FRAME].Entered == 0, "%I64u frames were composed for %u reads of an unchanged screen\n",
           Snapshot.Domain[0].Counter[DPT_FRAME].Entered, READS);
}

static HANDLE
OpenCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Process = NULL, Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Session, Own;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE || !ProcessIdToSessionId(GetCurrentProcessId(), &Own))
        return NULL;
    for (More = Process32FirstW(Snapshot, &Entry); More && !Process; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, L"dwm.exe") && ProcessIdToSessionId(Entry.th32ProcessID, &Session) && Session == Own)
            Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Entry.th32ProcessID);
    }
    CloseHandle(Snapshot);
    return Process;
}

static VOID
CheckRestart(HDC Screen, HWND Window)
{
    HANDLE Process = OpenCompositor();
    BOOL Ended, Composed = FALSE;

    if (!Process)
    {
        skip("The compositor can't be ended, error %lu\n", GetLastError());
        return;
    }
    Ended = TerminateProcess(Process, 1);
    ok(Ended, "The compositor could not be ended, error %lu\n", GetLastError());
    if (Ended)
    {
        WaitForSingleObject(Process, INFINITE);
        while (SUCCEEDED(DwmIsCompositionEnabled(&Composed)) && !Composed)
            SwitchToThread();
        ok(Composed, "The desktop is not composed after the compositor ended\n");
        CheckDraw(Screen, Window, RGB(255, 255, 0), "After a compositor restart");
        CheckDraw(Screen, Window, RGB(0, 255, 255), "After a compositor restart");
    }
    CloseHandle(Process);
}

START_TEST(screen_reads)
{
    /* A desktop of its own: no other window draws there */
    HDESK Own = GetThreadDesktop(GetCurrentThreadId()), Desktop = CreateDesktopW(L"ScreenReads", NULL, NULL, 0, GENERIC_ALL, NULL);
    BOOL Switched;
    HWND Window;
    HDC Screen;

    ok(Desktop != NULL, "The desktop could not be created, error %lu\n", GetLastError());
    if (!Desktop)
        return;
    Switched = SetThreadDesktop(Desktop) && SwitchDesktop(Desktop);
    ok(Switched, "The desktop could not be shown, error %lu\n", GetLastError());
    if (Switched)
    {
        Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 200, 200,
                                 100, 100, NULL, NULL, NULL, NULL);
        Screen = GetDC(NULL);
        ok(Window && Screen, "The window or the screen DC is missing, error %lu\n", GetLastError());
        if (Window && Screen)
        {
            ShowWindow(Window, SW_SHOWNOACTIVATE);
            UpdateWindow(Window);
            /* The first frame shows the new desktop and the window */
            ok(DwmFlush() == S_OK, "DwmFlush failed\n");
            CheckDraw(Screen, Window, RGB(255, 0, 0), "At first");
            CheckDraw(Screen, Window, RGB(0, 255, 0), "After a read");
            ok(DwmFlush() == S_OK, "DwmFlush failed\n");
            ok(GetPixel(Screen, 250, 250) == RGB(0, 255, 0), "The screen lost its picture\n");
            CheckDraw(Screen, Window, RGB(0, 0, 255), "After a flush and a read");
            ok(DwmFlush() == S_OK, "DwmFlush failed\n");
            GetPixel(Screen, 250, 250);
            CheckFrames(Screen, RGB(0, 0, 255));
            CheckDraw(Screen, Window, RGB(255, 0, 255), "After reads of the unchanged screen");
            CheckRestart(Screen, Window);
        }
        if (Screen)
            ReleaseDC(NULL, Screen);
        if (Window)
            DestroyWindow(Window);
    }
    ok(SwitchDesktop(Own), "The first desktop could not be shown again, error %lu\n", GetLastError());
    ok(SetThreadDesktop(Own), "The thread could not go back to its desktop, error %lu\n", GetLastError());
    CloseDesktop(Desktop);
}
