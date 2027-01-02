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
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>
#include <libernt/dwmprof.h>

typedef HRESULT(WINAPI *PFN_PROFILE_START)(ULONG *);
typedef HRESULT(WINAPI *PFN_PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define READS 32
/* Only a thread or a compositor that is stuck reaches this limit */
#define GUARD_TIME 60000

/* Set when a read did not end or the compositor could not go on. Nothing reads the screen after that, and its DC and
 * desktop stay open for the thread that may still use them */
static BOOL ScreenStuck;

static BOOL
Paint(HWND Window, COLORREF Color)
{
    RECT Client;
    HBRUSH Brush = CreateSolidBrush(Color);
    HDC Dc = GetDC(Window);
    BOOL Painted = Brush && Dc && GetClientRect(Window, &Client) && !IsRectEmpty(&Client) && FillRect(Dc, &Client, Brush);

    if (Dc)
        ReleaseDC(Window, Dc);
    if (Brush)
        DeleteObject(Brush);
    return GdiFlush() && Painted;
}

static VOID
CheckDraw(HDC Screen, HWND Window, COLORREF Color, PCSTR When)
{
    COLORREF Pixel;

    ok(Paint(Window, Color), "%s, the window could not be drawn\n", When);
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
    /* A thread that did not end still uses the profile */
    BOOL Stuck;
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

static BOOL
EndThread(HANDLE Thread)
{
    BOOL Ended = WaitForSingleObject(Thread, GUARD_TIME) == WAIT_OBJECT_0;

    ok(Ended, "A thread of the test did not end\n");
    CloseHandle(Thread);
    return Ended;
}

static HANDLE
BeginProfile(FRAME_PROFILE *Profile)
{
    HANDLE Thread = CreateThread(NULL, 0, ProfileThread, Profile, 0, NULL);
    BOOL Begun;

    ok(Thread != NULL, "The profiler thread could not be started, error %lu\n", GetLastError());
    if (!Thread)
        return NULL;
    Begun = WaitForSingleObject(Profile->Begun, GUARD_TIME) == WAIT_OBJECT_0;
    ok(Begun, "The compositor profile did not start\n");
    if (Begun)
    {
        ok(Profile->StartResult == S_OK, "The compositor profile could not be started: %#lx\n", Profile->StartResult);
        if (Profile->StartResult == S_OK)
            return Thread;
    }
    SetEvent(Profile->End);
    Profile->Stuck = !EndThread(Thread);
    return NULL;
}

static BOOL
EndProfile(FRAME_PROFILE *Profile, HANDLE Thread, ULONGLONG *Frames)
{
    BOOL Read;

    SetEvent(Profile->End);
    Profile->Stuck = !EndThread(Thread);
    if (Profile->Stuck)
        return FALSE;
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
    BOOL Painted = TRUE;

    if (!Thread)
        return FALSE;
    if (Draw)
        Painted = Paint(Window, Color);
    /* A flush makes the compositor look for a new frame */
    Flush = DwmFlush();
    Pixel = GetPixel(Screen, 250, 250);
    if (!EndProfile(Profile, Thread, Frames))
        return FALSE;
    ok(Painted, "The window could not be drawn\n");
    ok(Flush == S_OK && Pixel == Color, "DwmFlush gave %#lx and the read 0x%06lx, expected 0x%06lx\n", Flush, Pixel, Color);
    return Painted && Flush == S_OK && Pixel == Color;
}

static DWORD FindCompositor(VOID);

typedef struct _HIDDEN_DRAW
{
    HANDLE Ready, Draw, Drawn, End;
    BOOL Shown, Painted;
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
        Hidden->Shown = Paint(Window, RGB(128, 0, 0)) && IsWindowVisible(Window);
    }
    SetEvent(Hidden->Ready);
    WaitForSingleObject(Hidden->Draw, INFINITE);
    Hidden->Painted = Window && Paint(Window, RGB(0, 128, 0));
    SetEvent(Hidden->Drawn);
    WaitForSingleObject(Hidden->End, INFINITE);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

static VOID
ResumeCompositor(HIDDEN_DRAW *Hidden)
{
    BOOL Resumed;
    DWORD Error;

    while (Hidden->Count)
    {
        Hidden->Count--;
        Resumed = ResumeThread(Hidden->Threads[Hidden->Count]) != (DWORD)-1;
        Error = GetLastError();
        /* A thread that has exited needs no resume */
        if (!Resumed)
            Resumed = WaitForSingleObject(Hidden->Threads[Hidden->Count], 0) == WAIT_OBJECT_0;
        ok(Resumed, "Thread %u of the compositor stays suspended, error %lu\n", Hidden->Count, Error);
        if (!Resumed)
            ScreenStuck = TRUE;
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
                     OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | SYNCHRONIZE, FALSE, Entry.th32ThreadID) :
                     NULL;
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

typedef struct _SCREEN_READ
{
    HDC Screen;
    COLORREF Pixel;
} SCREEN_READ;

static DWORD WINAPI
ReadThread(LPVOID Parameter)
{
    SCREEN_READ *Read = Parameter;

    Read->Pixel = GetPixel(Read->Screen, 250, 250);
    return 0;
}

static BOOL
IsThreadWaiting(PSYSTEM_PROCESS_INFORMATION Process, DWORD ThreadId)
{
    PSYSTEM_THREAD_INFORMATION Threads;
    ULONG Index;

    while (Process->UniqueProcessId != UlongToHandle(GetCurrentProcessId()))
    {
        if (!Process->NextEntryOffset)
            return FALSE;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
    Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
    for (Index = 0; Index < Process->NumberOfThreads; Index++)
    {
        if (Threads[Index].ClientId.UniqueThread == UlongToHandle(ThreadId))
            return Threads[Index].ThreadState == Waiting &&
                   (Threads[Index].WaitReason == Executive || Threads[Index].WaitReason == WrUserRequest);
    }
    return FALSE;
}

/* A screen read waits for the compositor as the driver or the window manager does. Returns FALSE when the read ends without one */
static BOOL
WaitForWaitingRead(HANDLE Thread, DWORD ThreadId)
{
    ULONG Size = 0x40000, Start = GetTickCount();
    PVOID Buffer = NULL;
    BOOL Found = FALSE;
    NTSTATUS Status;

    while (!Found && WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT && GetTickCount() - Start < GUARD_TIME)
    {
        if (!Buffer)
            Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            break;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
        if (Status == STATUS_INFO_LENGTH_MISMATCH)
        {
            HeapFree(GetProcessHeap(), 0, Buffer);
            Buffer = NULL;
            Size *= 2;
            continue;
        }
        if (!NT_SUCCESS(Status))
            break;
        Found = IsThreadWaiting(Buffer, ThreadId);
    }
    if (Buffer)
        HeapFree(GetProcessHeap(), 0, Buffer);
    return Found;
}

/*
 * Reads while the damage of a hidden window waits for the compositor, which goes on once the read waits for it. A read
 * that needs nothing from the compositor ends without a wait.
 */
static BOOL
ReadWithHiddenDamage(HIDDEN_DRAW *Hidden, HDC Screen, COLORREF *Pixel)
{
    static SCREEN_READ Read;
    DWORD ThreadId;
    HANDLE Thread;

    Read.Screen = Screen;
    Read.Pixel = CLR_INVALID;
    Thread = CreateThread(NULL, 0, ReadThread, &Read, 0, &ThreadId);
    if (!Thread)
    {
        ResumeCompositor(Hidden);
        ok(FALSE, "The reading thread could not be started\n");
        return FALSE;
    }
    if (!WaitForWaitingRead(Thread, ThreadId))
        trace("The read did not wait for the compositor\n");
    ResumeCompositor(Hidden);
    if (!EndThread(Thread))
    {
        ScreenStuck = TRUE;
        return FALSE;
    }
    *Pixel = Read.Pixel;
    return TRUE;
}

static VOID
CheckHiddenDraw(FRAME_PROFILE *Profile, HDC Screen, HWND Window)
{
    static HIDDEN_DRAW Hidden;
    HANDLE Thread = NULL, Profiler;
    ULONGLONG Frames = 0;
    COLORREF Pixel = CLR_INVALID;
    BOOL Suspended, Drawn, Read = FALSE;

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
        Drawn = WaitForSingleObject(Hidden.Ready, GUARD_TIME) == WAIT_OBJECT_0 && Hidden.Shown;
        ok(Drawn, "The hidden desktop has no drawn window\n");
        CheckDraw(Screen, Window, RGB(0, 255, 255), "Before a hidden window draws");
        ok(DwmFlush() == S_OK, "DwmFlush failed\n");
        ok(GetPixel(Screen, 250, 250) == RGB(0, 255, 255), "The screen lost its picture\n");
        Profiler = Drawn ? BeginProfile(Profile) : NULL;
        if (Profiler)
        {
            Suspended = SuspendCompositor(&Hidden);
            if (Suspended)
            {
                SetEvent(Hidden.Draw);
                Drawn = WaitForSingleObject(Hidden.Drawn, GUARD_TIME) == WAIT_OBJECT_0 && Hidden.Painted;
                if (Drawn)
                    Read = ReadWithHiddenDamage(&Hidden, Screen, &Pixel);
                ResumeCompositor(&Hidden);
                ok(Drawn, "The hidden window could not be drawn\n");
            }
            else
            {
                skip("The compositor can't be suspended\n");
            }
            if (EndProfile(Profile, Profiler, &Frames) && Read)
            {
                ok(Pixel == RGB(0, 255, 255), "The read gave 0x%06lx after a hidden window drew\n", Pixel);
                ok(Frames == 0, "A read composed %I64u frames after a hidden window drew\n", Frames);
            }
        }
        SetEvent(Hidden.Draw);
        SetEvent(Hidden.End);
        /* A thread that did not end still uses the events */
        if (!EndThread(Thread))
            return;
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
    if (Profile.Stuck)
        return;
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
    UINT_PTR Watchdog = SetTimer(NULL, 0, GUARD_TIME, NULL);
    DWORD Start = GetTickCount();
    HRESULT Flush = E_PENDING;
    BOOL Presented = FALSE;
    MSG Message;

    ok(Watchdog != 0, "The watchdog could not be started, error %lu\n", GetLastError());
    while (Watchdog && !Presented && GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (!Message.hwnd && Message.message == WM_TIMER)
            break;
        DispatchMessageW(&Message);
        if (Message.hwnd != Window || Message.message != WM_PAINT)
            continue;
        /* The exit of the old compositor asks for a paint too, and a flush fails until the new one is there.
         * A new one that is still starting can outlast a flush, and asks for no other paint. */
        do
        {
            Flush = DwmFlush();
        } while (Flush == HRESULT_FROM_WIN32(ERROR_TIMEOUT) && GetTickCount() - Start < GUARD_TIME);
        Presented = Flush == S_OK;
    }
    ok(Presented, "No new compositor presented a frame, the last flush gave %#lx\n", Flush);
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
        Ended = WaitForSingleObject(Process, GUARD_TIME) == WAIT_OBJECT_0;
        ok(Ended, "The compositor did not exit\n");
    }
    CloseHandle(Process);
    if (!Ended)
        return;
    if (!WaitForRestart(Window))
        return;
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
    if (!ScreenStuck)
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
        if (Screen && !ScreenStuck)
            ReleaseDC(NULL, Screen);
        if (Window)
            DestroyWindow(Window);
    }
    ok(SwitchDesktop(Own), "The first desktop could not be shown again, error %lu\n", GetLastError());
    ok(SetThreadDesktop(Own), "The thread could not go back to its desktop, error %lu\n", GetLastError());
    if (!ScreenStuck)
        CloseDesktop(Desktop);
}

START_TEST(screen_reads)
{
    RunOnOwnDesktop(CheckReads);
}

/* Ends the compositor of the session, so it runs only when the command line allows that */
START_TEST(screen_reads_restart)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count < 3 || strcmp(Arguments[2], "end-compositor"))
    {
        skip("Add end-compositor to the command line to end the compositor of this session\n");
        return;
    }
    if (!is_reactos())
    {
        skip("Only LiberNT's compositor is ended\n");
        return;
    }
    RunOnOwnDesktop(CheckRestart);
}
