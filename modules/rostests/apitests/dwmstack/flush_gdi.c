/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DwmFlush returns only once outstanding GDI paints, the caller's and other processes', have been presented
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>
#include <ndk/umtypes.h>
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/ketypes.h>
#include <ndk/psfuncs.h>
#include <libernt/dwmprof.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_PROFILE_START)(ULONG *);
typedef HRESULT (WINAPI *PFN_PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

#define FLUSH_FIRST RGB(200, 30, 30)
#define FLUSH_PAINT RGB(30, 200, 60)

static PFN_DWM_FLUSH g_Flush;

static LRESULT CALLBACK
FlushWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
FlushThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return (DWORD)g_Flush();
}

static DWORD
FindCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Session = 0, ProcessSession, Found = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE || !ProcessIdToSessionId(GetCurrentProcessId(), &Session))
    {
        if (Snapshot != INVALID_HANDLE_VALUE)
            CloseHandle(Snapshot);
        return 0;
    }
    for (More = Process32FirstW(Snapshot, &Entry); More && Found == 0; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, L"dwm.exe") == 0 && ProcessIdToSessionId(Entry.th32ProcessID, &ProcessSession) &&
            ProcessSession == Session)
            Found = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Found;
}

/* TRUE once the thread waits on behalf of its user request, the wait DwmFlush makes until the present */
static BOOL
ThreadWaitsForPresent(PVOID Buffer, ULONG Size, DWORD ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Process = Buffer;
    ULONG Index;

    if (!NT_SUCCESS(NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL)))
        return FALSE;
    for (;;)
    {
        if ((DWORD)(ULONG_PTR)Process->UniqueProcessId == GetCurrentProcessId())
        {
            PSYSTEM_THREAD_INFORMATION Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);

            for (Index = 0; Index < Process->NumberOfThreads; Index++)
            {
                if ((DWORD)(ULONG_PTR)Threads[Index].ClientId.UniqueThread == ThreadId)
                    return Threads[Index].ThreadState == Waiting && Threads[Index].WaitReason == WrUserRequest;
            }
            return FALSE;
        }
        if (Process->NextEntryOffset == 0)
            return FALSE;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
}

START_TEST(flush_gdi)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer;
    HANDLE Compositor = NULL, Thread = NULL;
    HWND Window = NULL;
    BOOL Enabled = FALSE, Returned = FALSE;
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL, Pid;
    COLORREF Pixel;
    HDC Screen;

    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Pid = FindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Compositor != NULL && Buffer != NULL, "The compositor (pid %lu) could not be opened: %lu\n", Pid,
       GetLastError());
    if (Compositor == NULL || Buffer == NULL)
        goto Cleanup;

    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushGdi";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushGdi", L"", WS_POPUP, 300, 300, 100, 100, NULL,
                             NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "Creating the window failed\n");
    if (Window == NULL)
        goto Cleanup;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    ok(g_Flush() == S_OK, "The first DwmFlush failed\n");

    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_PAINT);
    InvalidateRect(Window, NULL, FALSE);
    UpdateWindow(Window);
    GdiFlush();
    Thread = CreateThread(NULL, 0, FlushThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0)
        {
            Returned = TRUE;
            break;
        }
        if (ThreadWaitsForPresent(Buffer, Size, ThreadId))
            break;
        SwitchToThread();
    }
    if (Returned)
        GetExitCodeThread(Thread, &Result);
    ok(!Returned, "DwmFlush returned 0x%08lx while the compositor could not present the paint\n", Result);
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        ok(Result == S_OK, "DwmFlush returned 0x%08lx once the compositor ran again\n", Result);
        if (!Returned)
        {
            Screen = GetDC(NULL);
            Pixel = GetPixel(Screen, 350, 350);
            ReleaseDC(NULL, Screen);
            ok(Pixel == FLUSH_PAINT, "After DwmFlush the screen shows 0x%06lx instead of the paint 0x%06lx\n", Pixel,
               (COLORREF)FLUSH_PAINT);
        }
    }

Cleanup:
    if (Thread)
        CloseHandle(Thread);
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(L"DwmFlushGdi", GetModuleHandleW(NULL));
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
}

#define REMOTE_ENV L"DWMSTACK_FLUSH_REMOTE"
#define REMOTE_EVENT(Name) L"Local\\DwmFlushRemote." Name

static HANDLE
RemoteEvent(PCWSTR Name, BOOL Create)
{
    return Create ? CreateEventW(NULL, FALSE, FALSE, Name) : OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, Name);
}

static VOID
RemotePaintChild(VOID)
{
    HANDLE Ready = RemoteEvent(REMOTE_EVENT(L"Ready"), FALSE), Paint = RemoteEvent(REMOTE_EVENT(L"Paint"), FALSE);
    HANDLE Painted = RemoteEvent(REMOTE_EVENT(L"Painted"), FALSE), Finish = RemoteEvent(REMOTE_EVENT(L"Finish"), FALSE);
    HANDLE Done = RemoteEvent(REMOTE_EVENT(L"Done"), FALSE), Exit = RemoteEvent(REMOTE_EVENT(L"Exit"), FALSE);
    WNDCLASSW Class = { 0 };
    HWND Window, Child;

    if (!Ready || !Paint || !Painted || !Finish || !Done || !Exit)
        return;
    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushRemote";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushRemote", L"", WS_POPUP | WS_CLIPCHILDREN, 300,
                             300, 120, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Child = Window ? CreateWindowExW(0, L"DwmFlushRemote", L"", WS_CHILD | WS_VISIBLE, 60, 0, 60, 100, Window, NULL,
                                     GetModuleHandleW(NULL), NULL) : NULL;
    if (!Child)
        return;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    SetWindowLongPtrW(Child, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    GdiFlush();
    SetEvent(Ready);
    WaitForSingleObject(Paint, INFINITE);
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_PAINT);
    SetWindowLongPtrW(Child, GWLP_USERDATA, (LONG_PTR)FLUSH_PAINT);
    InvalidateRect(Child, NULL, FALSE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);
    GdiFlush();
    SetEvent(Painted);
    WaitForSingleObject(Finish, INFINITE);
    RedrawWindow(Child, NULL, NULL, RDW_UPDATENOW);
    GdiFlush();
    SetEvent(Done);
    WaitForSingleObject(Exit, INFINITE);
    DestroyWindow(Window);
}

static BOOL
WaitRemote(HANDLE Event, HANDLE Process)
{
    HANDLE Handles[2] = { Event, Process };

    return WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0;
}

static COLORREF
ScreenPixel(LONG X, LONG Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, X, Y);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

static ULONGLONG
CountTreePaintFetches(PFN_PROFILE_START ProfileStart, PFN_PROFILE_STOP ProfileStop)
{
    HANDLE Ready, Paint, Painted, Finish, Done, Exit;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    static DPT_SNAPSHOT Snapshot;
    ULONGLONG Fetches = 0;
    ULONG Session = 0;
    BOOL Started;
    COLORREF Pixel;

    Ready = RemoteEvent(REMOTE_EVENT(L"Ready"), TRUE);
    Paint = RemoteEvent(REMOTE_EVENT(L"Paint"), TRUE);
    Painted = RemoteEvent(REMOTE_EVENT(L"Painted"), TRUE);
    Finish = RemoteEvent(REMOTE_EVENT(L"Finish"), TRUE);
    Done = RemoteEvent(REMOTE_EVENT(L"Done"), TRUE);
    Exit = RemoteEvent(REMOTE_EVENT(L"Exit"), TRUE);
    ok(Ready && Paint && Painted && Finish && Done && Exit && ProfileStart && ProfileStop,
       "The events or the compositor profile could not be opened\n");
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" flush_tree", Path);
    SetEnvironmentVariableW(REMOTE_ENV, L"1");
    Started = Ready && Paint && Painted && Finish && Done && Exit && ProfileStart && ProfileStop &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(REMOTE_ENV, NULL);
    ok(Started, "The painting process could not be started: %lu\n", GetLastError());
    if (!Started || !WaitRemote(Ready, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "The first DwmFlush failed\n");
    ok(SUCCEEDED(ProfileStart(&Session)), "The compositor profile could not be started\n");
    SetEvent(Paint);
    if (!WaitRemote(Painted, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "DwmFlush after the other process's paint failed\n");
    Pixel = ScreenPixel(330, 350);
    if (Session && SUCCEEDED(ProfileStop(Session, &Snapshot, sizeof(Snapshot))) && (Snapshot.Available & 1))
    {
        Fetches = Snapshot.Domain[0].Counter[DPT_FETCH].Entered;
    }
    else
        ok(0, "The compositor profile could not be read\n");
    ok(Pixel == FLUSH_PAINT, "After DwmFlush the screen shows 0x%06lx instead of the paint 0x%06lx\n", Pixel,
       (COLORREF)FLUSH_PAINT);
    SetEvent(Finish);
    WaitRemote(Done, Info.hProcess);

Cleanup:
    if (Info.hProcess)
    {
        SetEvent(Exit);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Exit) CloseHandle(Exit);
    if (Done) CloseHandle(Done);
    if (Finish) CloseHandle(Finish);
    if (Painted) CloseHandle(Painted);
    if (Paint) CloseHandle(Paint);
    if (Ready) CloseHandle(Ready);
    return Fetches;
}

START_TEST(flush_remote)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi;
    HANDLE Ready, Paint, Painted, Finish, Done, Exit;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer = NULL;
    HANDLE Compositor = NULL, Thread = NULL;
    BOOL Enabled = FALSE, Started;
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL, Pid;
    COLORREF Pixel;

    if (GetEnvironmentVariableW(REMOTE_ENV, Path, _countof(Path)))
    {
        RemotePaintChild();
        ExitProcess(0);
    }
    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Ready = RemoteEvent(REMOTE_EVENT(L"Ready"), TRUE);
    Paint = RemoteEvent(REMOTE_EVENT(L"Paint"), TRUE);
    Painted = RemoteEvent(REMOTE_EVENT(L"Painted"), TRUE);
    Finish = RemoteEvent(REMOTE_EVENT(L"Finish"), TRUE);
    Done = RemoteEvent(REMOTE_EVENT(L"Done"), TRUE);
    Exit = RemoteEvent(REMOTE_EVENT(L"Exit"), TRUE);
    Pid = FindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Ready && Paint && Painted && Finish && Done && Exit && Compositor && Buffer,
       "The events, the compositor (pid %lu) or the buffer could not be opened: %lu\n", Pid, GetLastError());
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" flush_remote", Path);
    SetEnvironmentVariableW(REMOTE_ENV, L"1");
    Started = Ready && Paint && Painted && Finish && Done && Exit && Compositor && Buffer &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(REMOTE_ENV, NULL);
    ok(Started, "The painting process could not be started: %lu\n", GetLastError());
    if (!Started || !WaitRemote(Ready, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "The first DwmFlush failed\n");
    Pixel = ScreenPixel(330, 350);
    ok(Pixel == FLUSH_FIRST, "The other process's window shows 0x%06lx instead of 0x%06lx\n", Pixel,
       (COLORREF)FLUSH_FIRST);

    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    SetEvent(Paint);
    if (!WaitRemote(Painted, Info.hProcess))
    {
        NtResumeProcess(Compositor);
        goto Cleanup;
    }
    Thread = CreateThread(NULL, 0, FlushThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL && WaitForSingleObject(Thread, 0) != WAIT_OBJECT_0 &&
           !ThreadWaitsForPresent(Buffer, Size, ThreadId))
        SwitchToThread();
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        ok(Result == S_OK, "DwmFlush returned 0x%08lx\n", Result);
        Pixel = ScreenPixel(330, 350);
        ok(Pixel == FLUSH_PAINT,
           "After DwmFlush the screen shows 0x%06lx instead of the paint 0x%06lx another process made before the flush\n",
           Pixel, (COLORREF)FLUSH_PAINT);
    }
    SetEvent(Finish);
    if (WaitRemote(Done, Info.hProcess))
    {
        ok(g_Flush() == S_OK, "The last DwmFlush failed\n");
        Pixel = ScreenPixel(390, 350);
        ok(Pixel == FLUSH_PAINT, "After DwmFlush the other process's child shows 0x%06lx instead of 0x%06lx\n", Pixel,
           (COLORREF)FLUSH_PAINT);
    }

Cleanup:
    if (Info.hProcess)
    {
        SetEvent(Exit);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Thread)
        CloseHandle(Thread);
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
    if (Exit) CloseHandle(Exit);
    if (Done) CloseHandle(Done);
    if (Finish) CloseHandle(Finish);
    if (Painted) CloseHandle(Painted);
    if (Paint) CloseHandle(Paint);
    if (Ready) CloseHandle(Ready);
}

#define DC_ENV L"DWMSTACK_FLUSH_DC"

/* Draws through GetDC/ReleaseDC, outside any paint, each time the test asks */
static VOID
DcDrawChild(VOID)
{
    HANDLE Ready = RemoteEvent(REMOTE_EVENT(L"DcReady"), FALSE), Draw = RemoteEvent(REMOTE_EVENT(L"DcDraw"), FALSE);
    HANDLE Drawn = RemoteEvent(REMOTE_EVENT(L"DcDrawn"), FALSE), Exit = RemoteEvent(REMOTE_EVENT(L"DcExit"), FALSE);
    WNDCLASSW Class = { 0 };
    HWND Window;
    HBRUSH Brush;
    RECT Client;
    HDC Dc;

    if (!Ready || !Draw || !Drawn || !Exit)
        return;
    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushDcRemote";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushDcRemote", L"", WS_POPUP, 500, 300, 100, 100,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!Window)
        return;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    GdiFlush();
    SetEvent(Ready);
    WaitForSingleObject(Draw, INFINITE);
    GetClientRect(Window, &Client);
    Dc = GetDC(Window);
    Brush = CreateSolidBrush(FLUSH_PAINT);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    SetEvent(Drawn);
    WaitForSingleObject(Exit, INFINITE);
    DestroyWindow(Window);
}

/* Flushes on a thread while the compositor is suspended, then lets it run: DwmFlush must wait for the drawing */
static DWORD
DcFlushAcrossSuspend(HANDLE Compositor, PVOID Buffer, ULONG Size, BOOL *Returned)
{
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL;
    HANDLE Thread = CreateThread(NULL, 0, FlushThread, NULL, 0, &ThreadId);

    *Returned = FALSE;
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0)
        {
            *Returned = TRUE;
            break;
        }
        if (ThreadWaitsForPresent(Buffer, Size, ThreadId))
            break;
        SwitchToThread();
    }
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        CloseHandle(Thread);
    }
    return Result;
}

START_TEST(flush_dc)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi;
    WNDCLASSW Class = { 0 };
    HANDLE Ready = NULL, Draw = NULL, Drawn = NULL, Exit = NULL, Compositor = NULL;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer = NULL;
    HWND Window = NULL;
    BOOL Enabled = FALSE, Returned, Started;
    DWORD Result, Pid;
    COLORREF Pixel;
    HBRUSH Brush;
    RECT Client;
    HDC Dc;

    if (GetEnvironmentVariableW(DC_ENV, Path, _countof(Path)))
    {
        DcDrawChild();
        ExitProcess(0);
    }
    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Pid = FindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Compositor != NULL && Buffer != NULL, "The compositor (pid %lu) could not be opened\n", Pid);
    if (!Compositor || !Buffer)
        goto Cleanup;

    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushDc";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushDc", L"", WS_POPUP, 300, 300, 100, 100, NULL,
                             NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "Creating the window failed\n");
    if (!Window)
        goto Cleanup;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    ok(g_Flush() == S_OK, "The first DwmFlush failed\n");
    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    GetClientRect(Window, &Client);
    Dc = GetDC(Window);
    Brush = CreateSolidBrush(FLUSH_PAINT);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    ReleaseDC(Window, Dc);
    Result = DcFlushAcrossSuspend(Compositor, Buffer, Size, &Returned);
    ok(!Returned && Result == S_OK, "DwmFlush returned 0x%08lx %s the compositor could present the GetDC drawing\n",
       Result, Returned ? "before" : "after");
    Pixel = ScreenPixel(350, 350);
    ok(Pixel == FLUSH_PAINT, "After DwmFlush the screen shows 0x%06lx instead of the caller's GetDC drawing 0x%06lx\n",
       Pixel, (COLORREF)FLUSH_PAINT);

    Ready = RemoteEvent(REMOTE_EVENT(L"DcReady"), TRUE);
    Draw = RemoteEvent(REMOTE_EVENT(L"DcDraw"), TRUE);
    Drawn = RemoteEvent(REMOTE_EVENT(L"DcDrawn"), TRUE);
    Exit = RemoteEvent(REMOTE_EVENT(L"DcExit"), TRUE);
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" flush_dc", Path);
    SetEnvironmentVariableW(DC_ENV, L"1");
    Started = Ready && Draw && Drawn && Exit &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(DC_ENV, NULL);
    ok(Started, "The drawing process could not be started: %lu\n", GetLastError());
    if (!Started || !WaitRemote(Ready, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "DwmFlush before the remote drawing failed\n");
    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    SetEvent(Draw);
    if (!WaitRemote(Drawn, Info.hProcess))
    {
        NtResumeProcess(Compositor);
        goto Cleanup;
    }
    Result = DcFlushAcrossSuspend(Compositor, Buffer, Size, &Returned);
    ok(!Returned && Result == S_OK,
       "DwmFlush returned 0x%08lx %s the compositor could present another process's GetDC drawing\n", Result,
       Returned ? "before" : "after");
    Pixel = ScreenPixel(550, 350);
    ok(Pixel == FLUSH_PAINT,
       "After DwmFlush the screen shows 0x%06lx instead of another process's GetDC drawing 0x%06lx\n", Pixel,
       (COLORREF)FLUSH_PAINT);

Cleanup:
    if (Info.hProcess)
    {
        SetEvent(Exit);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(L"DwmFlushDc", GetModuleHandleW(NULL));
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
    if (Exit) CloseHandle(Exit);
    if (Drawn) CloseHandle(Drawn);
    if (Draw) CloseHandle(Draw);
    if (Ready) CloseHandle(Ready);
}

#define HELD_ENV  L"DWMSTACK_FLUSH_HELD"
#define HELD_BACK RGB(20, 40, 200)

/* Shows a painted window, then widens it and stops pumping messages: its widened backing is never painted */
static VOID
HeldResizeChild(VOID)
{
    HANDLE Ready = RemoteEvent(REMOTE_EVENT(L"HeldReady"), FALSE), Resize = RemoteEvent(REMOTE_EVENT(L"HeldResize"), FALSE);
    HANDLE Resized = RemoteEvent(REMOTE_EVENT(L"HeldResized"), FALSE), Exit = RemoteEvent(REMOTE_EVENT(L"HeldExit"), FALSE);
    WNDCLASSW Class = { 0 };
    HWND Window;

    if (!Ready || !Resize || !Resized || !Exit)
        return;
    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushHeldRemote";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushHeldRemote", L"", WS_POPUP, 300, 300, 100, 100,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!Window)
        return;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    GdiFlush();
    SetEvent(Ready);
    WaitForSingleObject(Resize, INFINITE);
    SetWindowPos(Window, NULL, 0, 0, 200, 100, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetEvent(Resized);
    WaitForSingleObject(Exit, INFINITE);
    DestroyWindow(Window);
}

static LRESULT CALLBACK
HeldBackProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;
        HBRUSH Brush = CreateSolidBrush(HELD_BACK);

        GetClientRect(Window, &Client);
        FillRect((HDC)wParam, &Client, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* A window another process resized but has not painted yet is not an outstanding update: DwmFlush must not wait for it */
START_TEST(flush_held)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi;
    HANDLE Ready, Resize, Resized, Exit;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    WNDCLASSW Class = { 0 };
    HWND Back = NULL;
    BOOL Enabled = FALSE, Started;
    COLORREF Pixel;

    if (GetEnvironmentVariableW(HELD_ENV, Path, _countof(Path)))
    {
        HeldResizeChild();
        ExitProcess(0);
    }
    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.lpfnWndProc = HeldBackProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushHeldBack";
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"DwmFlushHeldBack", L"", WS_POPUP | WS_VISIBLE, 0, 0,
                           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, Class.hInstance, NULL);
    Ready = RemoteEvent(REMOTE_EVENT(L"HeldReady"), TRUE);
    Resize = RemoteEvent(REMOTE_EVENT(L"HeldResize"), TRUE);
    Resized = RemoteEvent(REMOTE_EVENT(L"HeldResized"), TRUE);
    Exit = RemoteEvent(REMOTE_EVENT(L"HeldExit"), TRUE);
    ok(Back && Ready && Resize && Resized && Exit, "The background window or the events could not be created\n");
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" flush_held", Path);
    SetEnvironmentVariableW(HELD_ENV, L"1");
    Started = Back && Ready && Resize && Resized && Exit &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(HELD_ENV, NULL);
    ok(Started, "The resizing process could not be started: %lu\n", GetLastError());
    if (!Started || !WaitRemote(Ready, Info.hProcess))
        goto Cleanup;
    UpdateWindow(Back);
    ok(g_Flush() == S_OK, "The first DwmFlush failed\n");
    Pixel = ScreenPixel(350, 350);
    ok(Pixel == FLUSH_FIRST, "The other process's window shows 0x%06lx instead of 0x%06lx\n", Pixel,
       (COLORREF)FLUSH_FIRST);
    Pixel = ScreenPixel(450, 350);
    ok(Pixel == HELD_BACK, "Right of the other process's window the screen shows 0x%06lx instead of 0x%06lx\n", Pixel,
       (COLORREF)HELD_BACK);

    SetEvent(Resize);
    if (!WaitRemote(Resized, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "DwmFlush after the resize failed\n");
    Pixel = ScreenPixel(450, 350);
    ok(Pixel == HELD_BACK,
       "DwmFlush waited until the unpainted widened window was shown: 0x%06lx instead of the held 0x%06lx\n", Pixel,
       (COLORREF)HELD_BACK);
    Pixel = ScreenPixel(350, 350);
    ok(Pixel == FLUSH_FIRST, "The resized window shows 0x%06lx instead of its last paint 0x%06lx\n", Pixel,
       (COLORREF)FLUSH_FIRST);

Cleanup:
    if (Info.hProcess)
    {
        SetEvent(Exit);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmFlushHeldBack", GetModuleHandleW(NULL));
    if (Exit) CloseHandle(Exit);
    if (Resized) CloseHandle(Resized);
    if (Resize) CloseHandle(Resize);
    if (Ready) CloseHandle(Ready);
}

#define GONE_ENV L"DWMSTACK_FLUSH_GONE"

/* Shows a new window and draws into it while the compositor is suspended, then destroys it when the test asks */
static VOID
GoneDrawChild(VOID)
{
    HANDLE Ready = RemoteEvent(REMOTE_EVENT(L"GoneReady"), FALSE), Draw = RemoteEvent(REMOTE_EVENT(L"GoneDraw"), FALSE);
    HANDLE Drawn = RemoteEvent(REMOTE_EVENT(L"GoneDrawn"), FALSE), Destroy = RemoteEvent(REMOTE_EVENT(L"GoneDestroy"), FALSE);
    HANDLE Destroyed = RemoteEvent(REMOTE_EVENT(L"GoneDestroyed"), FALSE), Exit = RemoteEvent(REMOTE_EVENT(L"GoneExit"), FALSE);
    WNDCLASSW Class = { 0 };
    HWND Window;
    HBRUSH Brush;
    RECT Client;
    HDC Dc;

    if (!Ready || !Draw || !Drawn || !Destroy || !Destroyed || !Exit)
        return;
    Class.lpfnWndProc = FlushWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushGoneRemote";
    RegisterClassW(&Class);
    SetEvent(Ready);
    WaitForSingleObject(Draw, INFINITE);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushGoneRemote", L"", WS_POPUP, 500, 300, 100, 100,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (Window)
    {
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_FIRST);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        GetClientRect(Window, &Client);
        Dc = GetDC(Window);
        Brush = CreateSolidBrush(FLUSH_PAINT);
        FillRect(Dc, &Client, Brush);
        DeleteObject(Brush);
        ReleaseDC(Window, Dc);
        GdiFlush();
    }
    SetEvent(Drawn);
    WaitForSingleObject(Destroy, INFINITE);
    if (Window)
        DestroyWindow(Window);
    SetEvent(Destroyed);
    WaitForSingleObject(Exit, INFINITE);
}

/* A new window destroyed before its first drawing was presented has nothing left to present: the flush ends with the next present */
START_TEST(flush_gone)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    HANDLE Ready, Draw, Drawn, Destroy, Destroyed, Exit, Compositor = NULL, Thread = NULL;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info = { 0 };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer = NULL;
    BOOL Enabled = FALSE, Started, Suspended = FALSE;
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL, Pid;

    if (GetEnvironmentVariableW(GONE_ENV, Path, _countof(Path)))
    {
        GoneDrawChild();
        ExitProcess(0);
    }
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Ready = RemoteEvent(REMOTE_EVENT(L"GoneReady"), TRUE);
    Draw = RemoteEvent(REMOTE_EVENT(L"GoneDraw"), TRUE);
    Drawn = RemoteEvent(REMOTE_EVENT(L"GoneDrawn"), TRUE);
    Destroy = RemoteEvent(REMOTE_EVENT(L"GoneDestroy"), TRUE);
    Destroyed = RemoteEvent(REMOTE_EVENT(L"GoneDestroyed"), TRUE);
    Exit = RemoteEvent(REMOTE_EVENT(L"GoneExit"), TRUE);
    Pid = FindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Ready && Draw && Drawn && Destroy && Destroyed && Exit && Compositor && Buffer,
       "The events, the compositor (pid %lu) or the buffer could not be opened\n", Pid);
    GetModuleFileNameW(NULL, Path, _countof(Path));
    wsprintfW(Command, L"\"%s\" flush_gone", Path);
    SetEnvironmentVariableW(GONE_ENV, L"1");
    Started = Ready && Draw && Drawn && Destroy && Destroyed && Exit && Compositor && Buffer &&
              CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    SetEnvironmentVariableW(GONE_ENV, NULL);
    ok(Started, "The drawing process could not be started: %lu\n", GetLastError());
    if (!Started || !WaitRemote(Ready, Info.hProcess))
        goto Cleanup;
    ok(g_Flush() == S_OK, "DwmFlush before the remote drawing failed\n");
    Suspended = NT_SUCCESS(NtSuspendProcess(Compositor));
    ok(Suspended, "Suspending the compositor failed\n");
    SetEvent(Draw);
    if (!WaitRemote(Drawn, Info.hProcess))
        goto Cleanup;
    Thread = CreateThread(NULL, 0, FlushThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL && WaitForSingleObject(Thread, 0) != WAIT_OBJECT_0 &&
           !ThreadWaitsForPresent(Buffer, Size, ThreadId))
        SwitchToThread();
    SetEvent(Destroy);
    WaitRemote(Destroyed, Info.hProcess);
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    Suspended = FALSE;
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        ok(Result == S_OK, "DwmFlush returned 0x%08lx after the window it waited for was destroyed\n", Result);
    }

Cleanup:
    if (Suspended)
        NtResumeProcess(Compositor);
    if (Info.hProcess)
    {
        SetEvent(Destroy);
        SetEvent(Exit);
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hProcess);
        CloseHandle(Info.hThread);
    }
    if (Thread)
        CloseHandle(Thread);
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
    if (Exit) CloseHandle(Exit);
    if (Destroyed) CloseHandle(Destroyed);
    if (Destroy) CloseHandle(Destroy);
    if (Drawn) CloseHandle(Drawn);
    if (Draw) CloseHandle(Draw);
    if (Ready) CloseHandle(Ready);
}

static LRESULT CALLBACK
UndrawnWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        ValidateRect(Window, NULL);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* A visible window that never drew has nothing to present: DwmFlush waits for the windows that did draw */
START_TEST(flush_undrawn)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    WNDCLASSW Class = { 0 };
    HWND Undrawn, Window;
    BOOL Enabled = FALSE;
    COLORREF Pixel;
    HRESULT Hr;

    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = UndrawnWndProc;
    Class.lpszClassName = L"DwmFlushUndrawn";
    RegisterClassW(&Class);
    Class.lpfnWndProc = FlushWndProc;
    Class.lpszClassName = L"DwmFlushDrawn";
    RegisterClassW(&Class);
    Undrawn = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushUndrawn", L"", WS_POPUP, 420, 300, 100, 100,
                              NULL, NULL, Class.hInstance, NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmFlushDrawn", L"", WS_POPUP, 300, 300, 100, 100,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Undrawn != NULL && Window != NULL, "Creating the windows failed\n");
    if (Undrawn != NULL && Window != NULL)
    {
        ShowWindow(Undrawn, SW_SHOWNOACTIVATE);
        UpdateWindow(Undrawn);
        Hr = g_Flush();
        ok(Hr == S_OK, "DwmFlush returned 0x%08lx with a window that never drew\n", Hr);
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)FLUSH_PAINT);
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
        Hr = g_Flush();
        ok(Hr == S_OK, "DwmFlush returned 0x%08lx after a paint next to a window that never drew\n", Hr);
        Pixel = ScreenPixel(350, 350);
        ok(Pixel == FLUSH_PAINT, "The painted window shows 0x%06lx after DwmFlush\n", Pixel);
    }
    if (Window != NULL)
        DestroyWindow(Window);
    if (Undrawn != NULL)
        DestroyWindow(Undrawn);
    UnregisterClassW(L"DwmFlushDrawn", Class.hInstance);
    UnregisterClassW(L"DwmFlushUndrawn", Class.hInstance);
}

/* A window already on screen shows a paint of its parent at once, while a child still waits for its own paint */
START_TEST(flush_tree)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll"), Profiler = LoadLibraryW(L"dwmprof.dll");
    PFN_PROFILE_START ProfileStart = Profiler ? (PFN_PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PFN_PROFILE_STOP ProfileStop = Profiler ? (PFN_PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    ULONGLONG Fetches = 0;
    WCHAR Path[MAX_PATH];
    ULONG Round;
    BOOL Enabled = FALSE;

    if (GetEnvironmentVariableW(REMOTE_ENV, Path, _countof(Path)))
    {
        RemotePaintChild();
        ExitProcess(0);
    }
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    /* A change of another window adds fetches to a round, but a paint that is held back adds them to every round */
    for (Round = 0; Round < 16; Round++)
    {
        Fetches = CountTreePaintFetches(ProfileStart, ProfileStop);
        if (Fetches <= 3)
            break;
    }
    ok(Fetches <= 3, "The compositor fetched %I64u frames before presenting a paint that waited for nothing\n", Fetches);
}
