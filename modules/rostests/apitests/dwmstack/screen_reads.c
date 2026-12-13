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

#define READS 32
/* Only a compositor that does not end or start again reaches this limit */
#define RESTART_LIMIT 60000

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

typedef struct _FRAME_PROFILE
{
    HMODULE Module;
    PFN_PROFILE_START Start;
    PFN_PROFILE_STOP Stop;
    HANDLE Begun, End;
    HRESULT StartResult, StopResult;
    DPT_SNAPSHOT Snapshot;
} FRAME_PROFILE;

/* The profiler looks for the compositor's window on the desktop of its thread, and only a new thread is on that one */
static DWORD WINAPI
ProfileThread(LPVOID Parameter)
{
    FRAME_PROFILE *Profile = Parameter;
    ULONG Session = 0;

    Profile->StopResult = E_FAIL;
    Profile->StartResult = Profile->Start(&Session);
    SetEvent(Profile->Begun);
    WaitForSingleObject(Profile->End, INFINITE);
    if (Profile->StartResult == S_OK)
        Profile->StopResult = Profile->Stop(Session, &Profile->Snapshot, sizeof(Profile->Snapshot));
    return 0;
}

/* The frames composed while the fixture draws, when it does, flushes and reads once */
static BOOL
CountFrames(FRAME_PROFILE *Profile, HDC Screen, HWND Window, COLORREF Color, BOOL Draw, ULONGLONG *Frames)
{
    HANDLE Thread = CreateThread(NULL, 0, ProfileThread, Profile, 0, NULL);
    COLORREF Pixel = CLR_INVALID;
    HRESULT Flush = E_FAIL;

    ok(Thread != NULL, "The profiler thread could not be started, error %lu\n", GetLastError());
    if (!Thread)
        return FALSE;
    WaitForSingleObject(Profile->Begun, INFINITE);
    ok(Profile->StartResult == S_OK, "The compositor profile could not be started: %#lx\n", Profile->StartResult);
    if (Profile->StartResult == S_OK)
    {
        if (Draw)
            Paint(Window, Color);
        /* A flush makes the compositor look for a new frame */
        Flush = DwmFlush();
        Pixel = GetPixel(Screen, 250, 250);
    }
    SetEvent(Profile->End);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    if (Profile->StartResult != S_OK)
        return FALSE;
    ok(Flush == S_OK && Pixel == Color, "DwmFlush gave %#lx and the read 0x%06lx, expected 0x%06lx\n", Flush, Pixel, Color);
    ok(Profile->StopResult == S_OK && (Profile->Snapshot.Available & 1), "The compositor profile could not be read: %#lx\n",
       Profile->StopResult);
    if (Flush != S_OK || Pixel != Color || Profile->StopResult != S_OK || !(Profile->Snapshot.Available & 1))
        return FALSE;
    *Frames = Profile->Snapshot.Domain[0].Counter[DPT_FRAME].Entered;
    return TRUE;
}

static VOID
CheckFrames(HDC Screen, HWND Window)
{
    static FRAME_PROFILE Profile;
    ULONGLONG Frames;
    COLORREF Color;
    UINT i;

    ZeroMemory(&Profile, sizeof(Profile));
    Profile.Module = LoadLibraryW(L"dwmprof.dll");
    Profile.Begun = CreateEventW(NULL, FALSE, FALSE, NULL);
    Profile.End = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Profile.Begun && Profile.End, "The events could not be created, error %lu\n", GetLastError());
    if (Profile.Module)
    {
        Profile.Start = (PFN_PROFILE_START)GetProcAddress(Profile.Module, "DwmProfileStartCapture");
        Profile.Stop = (PFN_PROFILE_STOP)GetProcAddress(Profile.Module, "DwmProfileStopCapture");
    }
    if (!Profile.Start || !Profile.Stop)
        skip("The compositor profiler is not available\n");
    else if (Profile.Begun && Profile.End)
    {
        for (i = 0; i < READS; i++)
        {
            Color = i & 1 ? RGB(255, 255, 0) : RGB(0, 0, 255);
            if (!CountFrames(&Profile, Screen, Window, Color, TRUE, &Frames))
                break;
            ok(Frames != 0, "Read %u after a paint composed no frame\n", i);
            if (!CountFrames(&Profile, Screen, Window, Color, FALSE, &Frames))
                break;
            ok(Frames == 0, "Read %u of the unchanged screen composed %I64u frames\n", i, Frames);
        }
    }
    if (Profile.End)
        CloseHandle(Profile.End);
    if (Profile.Begun)
        CloseHandle(Profile.Begun);
    if (Profile.Module)
        FreeLibrary(Profile.Module);
}

static DWORD
FindCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Session, Own, Found = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &Own))
    {
        for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
        {
            if (!_wcsicmp(Entry.szExeFile, L"dwm.exe") && ProcessIdToSessionId(Entry.th32ProcessID, &Session) &&
                Session == Own)
                Found = Entry.th32ProcessID;
        }
    }
    CloseHandle(Snapshot);
    return Found;
}

/* A compositor that attaches invalidates every window of the shown desktop, so this window is asked to paint */
static BOOL
WaitForRestart(HWND Window)
{
    UINT_PTR Watchdog = SetTimer(NULL, 0, RESTART_LIMIT, NULL);
    BOOL Presented = FALSE;
    MSG Message;

    ok(Watchdog != 0, "The watchdog could not be started, error %lu\n", GetLastError());
    while (Watchdog && !Presented && GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (!Message.hwnd && Message.message == WM_TIMER)
            break;
        DispatchMessageW(&Message);
        /* The exit of the old compositor asks for a paint too, and a flush fails until the new one is there */
        if (Message.hwnd == Window && Message.message == WM_PAINT)
            Presented = DwmFlush() == S_OK;
    }
    if (Watchdog)
        KillTimer(NULL, Watchdog);
    return Presented;
}

static VOID
CheckRestart(HDC Screen, HWND Window)
{
    DWORD Old = FindCompositor();
    HANDLE Process = Old ? OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Old) : NULL;
    BOOL Ended;

    if (!Process)
    {
        skip("The compositor can't be ended, error %lu\n", GetLastError());
        return;
    }
    Ended = TerminateProcess(Process, 1);
    ok(Ended, "The compositor could not be ended, error %lu\n", GetLastError());
    if (Ended)
    {
        Ended = WaitForSingleObject(Process, RESTART_LIMIT) == WAIT_OBJECT_0;
        ok(Ended, "The compositor did not exit\n");
    }
    CloseHandle(Process);
    if (!Ended)
        return;
    if (!WaitForRestart(Window))
    {
        ok(FALSE, "No new compositor presented a frame\n");
        return;
    }
    CheckDraw(Screen, Window, RGB(255, 255, 0), "After a compositor restart");
    CheckDraw(Screen, Window, RGB(0, 255, 255), "After a compositor restart");
}

static VOID
CheckReads(HDC Screen, HWND Window)
{
    CheckDraw(Screen, Window, RGB(255, 0, 0), "At first");
    CheckDraw(Screen, Window, RGB(0, 255, 0), "After a read");
    ok(DwmFlush() == S_OK, "DwmFlush failed\n");
    ok(GetPixel(Screen, 250, 250) == RGB(0, 255, 0), "The screen lost its picture\n");
    CheckDraw(Screen, Window, RGB(0, 0, 255), "After a flush and a read");
    CheckFrames(Screen, Window);
    CheckDraw(Screen, Window, RGB(255, 0, 255), "After reads of the unchanged screen");
}

static VOID
RunOnOwnDesktop(VOID (*Check)(HDC Screen, HWND Window))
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
            Check(Screen, Window);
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

START_TEST(screen_reads)
{
    RunOnOwnDesktop(CheckReads);
}

/* Ends the compositor of the session, so this one is for a LiberNT that can be thrown away */
START_TEST(screen_reads_restart)
{
    if (!is_reactos())
    {
        skip("Only LiberNT's compositor is ended\n");
        return;
    }
    RunOnOwnDesktop(CheckRestart);
}
