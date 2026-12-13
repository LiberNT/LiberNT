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

static HANDLE
BeginProfile(FRAME_PROFILE *Profile)
{
    HANDLE Thread = CreateThread(NULL, 0, ProfileThread, Profile, 0, NULL);

    ok(Thread != NULL, "The profiler thread could not be started, error %lu\n", GetLastError());
    if (!Thread)
        return NULL;
    WaitForSingleObject(Profile->Begun, INFINITE);
    ok(Profile->StartResult == S_OK, "The compositor profile could not be started: %#lx\n", Profile->StartResult);
    if (Profile->StartResult == S_OK)
        return Thread;
    SetEvent(Profile->End);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    return NULL;
}

static BOOL
EndProfile(FRAME_PROFILE *Profile, HANDLE Thread, ULONGLONG *Frames)
{
    BOOL Read;

    SetEvent(Profile->End);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    Read = Profile->StopResult == S_OK && (Profile->Snapshot.Available & 1);
    ok(Read, "The compositor profile could not be read: %#lx\n", Profile->StopResult);
    if (Read)
        *Frames = Profile->Snapshot.Domain[0].Counter[DPT_FRAME].Entered;
    return Read;
}

/* The frames composed while the fixture draws, when it does, flushes and reads once */
static BOOL
CountFrames(FRAME_PROFILE *Profile, HDC Screen, HWND Window, COLORREF Color, BOOL Draw, ULONGLONG *Frames)
{
    HANDLE Thread = BeginProfile(Profile);
    COLORREF Pixel;
    HRESULT Flush;

    if (!Thread)
        return FALSE;
    if (Draw)
        Paint(Window, Color);
    /* A flush makes the compositor look for a new frame */
    Flush = DwmFlush();
    Pixel = GetPixel(Screen, 250, 250);
    if (!EndProfile(Profile, Thread, Frames))
        return FALSE;
    ok(Flush == S_OK && Pixel == Color, "DwmFlush gave %#lx and the read 0x%06lx, expected 0x%06lx\n", Flush, Pixel, Color);
    return Flush == S_OK && Pixel == Color;
}

static DWORD FindCompositor(VOID);

typedef struct _HIDDEN_DRAW
{
    HANDLE Ready, Draw, Drawn, End;
    BOOL Shown;
    HANDLE Threads[64];
    UINT Count;
} HIDDEN_DRAW;

/* A new thread is on the first desktop, which the fixture hides */
static DWORD WINAPI
HiddenThread(LPVOID Parameter)
{
    HIDDEN_DRAW *Hidden = Parameter;
    HWND Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 200, 200, 100, 100, NULL,
                                  NULL, NULL, NULL);

    if (Window)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        Paint(Window, RGB(128, 0, 0));
        GdiFlush();
        Hidden->Shown = IsWindowVisible(Window);
    }
    SetEvent(Hidden->Ready);
    WaitForSingleObject(Hidden->Draw, INFINITE);
    if (Window)
    {
        Paint(Window, RGB(0, 128, 0));
        GdiFlush();
    }
    SetEvent(Hidden->Drawn);
    WaitForSingleObject(Hidden->End, INFINITE);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

static VOID
ResumeCompositor(HIDDEN_DRAW *Hidden)
{
    while (Hidden->Count)
    {
        Hidden->Count--;
        ResumeThread(Hidden->Threads[Hidden->Count]);
        CloseHandle(Hidden->Threads[Hidden->Count]);
    }
}

static BOOL
SuspendCompositor(HIDDEN_DRAW *Hidden)
{
    THREADENTRY32 Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    DWORD Compositor = FindCompositor();
    BOOL More, Suspended = Compositor != 0;
    CONTEXT Context;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return FALSE;
    for (More = Thread32First(Snapshot, &Entry); More && Suspended; More = Thread32Next(Snapshot, &Entry))
    {
        HANDLE Thread;

        if (Entry.th32OwnerProcessID != Compositor)
            continue;
        Thread = Hidden->Count < _countof(Hidden->Threads) ?
                     OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, Entry.th32ThreadID) : NULL;
        if (Thread && SuspendThread(Thread) != (DWORD)-1)
        {
            Hidden->Threads[Hidden->Count++] = Thread;
            /* The context can only be read once the thread has stopped */
            Context.ContextFlags = CONTEXT_CONTROL;
            Suspended = GetThreadContext(Thread, &Context);
        }
        else
        {
            if (Thread)
                CloseHandle(Thread);
            Suspended = FALSE;
        }
    }
    CloseHandle(Snapshot);
    if (!Suspended || !Hidden->Count)
    {
        ResumeCompositor(Hidden);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI
ResumeThreadProc(LPVOID Parameter)
{
    ResumeCompositor(Parameter);
    return 0;
}

/* Reads while the damage of a hidden window waits for the compositor. Both threads share one processor, so the idle one
 * lets the compositor go on only when the read waits for it. */
static COLORREF
ReadWithHiddenDamage(HIDDEN_DRAW *Hidden, HDC Screen)
{
    HANDLE Resumer = CreateThread(NULL, 0, ResumeThreadProc, Hidden, CREATE_SUSPENDED, NULL);
    DWORD_PTR Affinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    int Priority = GetThreadPriority(GetCurrentThread());
    COLORREF Pixel = CLR_INVALID;
    BOOL Pinned;

    Pinned = Resumer && Affinity && SetThreadAffinityMask(Resumer, 1) && SetThreadPriority(Resumer, THREAD_PRIORITY_IDLE) &&
             SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    ok(Pinned, "The threads could not be set up, error %lu\n", GetLastError());
    if (!Pinned)
        ResumeCompositor(Hidden);
    if (Resumer)
        ResumeThread(Resumer);
    if (Pinned)
        Pixel = GetPixel(Screen, 250, 250);
    SetThreadPriority(GetCurrentThread(), Priority);
    if (Resumer)
    {
        WaitForSingleObject(Resumer, INFINITE);
        CloseHandle(Resumer);
    }
    if (Affinity)
        SetThreadAffinityMask(GetCurrentThread(), Affinity);
    return Pixel;
}

static VOID
CheckHiddenDraw(FRAME_PROFILE *Profile, HDC Screen, HWND Window)
{
    static HIDDEN_DRAW Hidden;
    HANDLE Thread = NULL, Profiler;
    ULONGLONG Frames = 0;
    COLORREF Pixel = CLR_INVALID;
    BOOL Suspended;

    ZeroMemory(&Hidden, sizeof(Hidden));
    Hidden.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hidden.Draw = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hidden.Drawn = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hidden.End = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Hidden.Ready && Hidden.Draw && Hidden.Drawn && Hidden.End)
        Thread = CreateThread(NULL, 0, HiddenThread, &Hidden, 0, NULL);
    ok(Thread != NULL, "The hidden window's thread could not be started, error %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Hidden.Ready, INFINITE);
        ok(Hidden.Shown, "The hidden desktop has no window\n");
        CheckDraw(Screen, Window, RGB(0, 255, 255), "Before a hidden window draws");
        ok(DwmFlush() == S_OK, "DwmFlush failed\n");
        ok(GetPixel(Screen, 250, 250) == RGB(0, 255, 255), "The screen lost its picture\n");
        Profiler = Hidden.Shown ? BeginProfile(Profile) : NULL;
        if (Profiler)
        {
            Suspended = SuspendCompositor(&Hidden);
            SetEvent(Hidden.Draw);
            WaitForSingleObject(Hidden.Drawn, INFINITE);
            if (Suspended)
                Pixel = ReadWithHiddenDamage(&Hidden, Screen);
            if (EndProfile(Profile, Profiler, &Frames) && Suspended)
            {
                ok(Pixel == RGB(0, 255, 255), "The read gave 0x%06lx after a hidden window drew\n", Pixel);
                ok(Frames == 0, "A read composed %I64u frames after a hidden window drew\n", Frames);
            }
            if (!Suspended)
                skip("The compositor can't be suspended\n");
        }
        SetEvent(Hidden.Draw);
        SetEvent(Hidden.End);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (Hidden.End)
        CloseHandle(Hidden.End);
    if (Hidden.Drawn)
        CloseHandle(Hidden.Drawn);
    if (Hidden.Draw)
        CloseHandle(Hidden.Draw);
    if (Hidden.Ready)
        CloseHandle(Hidden.Ready);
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
        CheckHiddenDraw(&Profile, Screen, Window);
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
