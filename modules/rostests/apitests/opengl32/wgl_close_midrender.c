/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A process closed or killed while rendering exits promptly and leaves the GPU usable
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>
#include <string.h>
#include <wine/test.h>

#define WINDOW_CLASS "wgl_close_midrender"
#define READY_FRAMES 10
#define FLUSHES_PER_FRAME 8
#define RENDER_BEFORE_CLOSE_MS 150
#define READY_LIMIT_MS 60000
#define EXIT_LIMIT_MS 10000
#define FOLLOWUP_FRAMES 10
#define FOLLOWUP_LIMIT_MS 30000
#define ROUNDS 4
#define EXIT_ROUNDS 2
#define EXIT_CODE_FROM_THREAD 9
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE_VALUE 0x00020016
#define BENCHMARK_RUN_MS 800
#define GEARS_RUN_MS 300
/* Only a program that hangs before it shows a window reaches this limit */
#define SHOW_LIMIT_MS 60000
#define CHILD_COMMAND_LINE (MAX_PATH + 128)

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_DESTROY)
    {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(Window, Message, WParam, LParam);
}

static void
DrawFrame(ULONG Frame)
{
    ULONG Flush;

    glClearColor((Frame & 1) ? 0.2f : 0.1f, 0.1f, 0.3f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    for (Flush = 0; Flush < FLUSHES_PER_FRAME; ++Flush)
    {
        glBegin(GL_TRIANGLES);
        glColor3f(1.0f, 0.0f, 0.0f);
        glVertex2f(-1.0f, -1.0f);
        glColor3f(0.0f, 1.0f, 0.0f);
        glVertex2f(1.0f, -1.0f);
        glColor3f(0.0f, 0.0f, 1.0f);
        glVertex2f(0.0f, 1.0f);
        glEnd();
        glFlush();
    }
}

static BOOL
CreateRenderWindow(HWND *Window, HDC *Dc)
{
    PIXELFORMATDESCRIPTOR Pfd = { sizeof(Pfd), 1 };
    WNDCLASSA Class = {0};
    HGLRC Context;
    int Format;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = WINDOW_CLASS;
    RegisterClassA(&Class);
    *Window = CreateWindowA(WINDOW_CLASS, WINDOW_CLASS, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                            40, 40, 320, 240, NULL, NULL, Class.hInstance, NULL);
    if (*Window == NULL)
        return FALSE;
    *Dc = GetDC(*Window);
    Pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    Pfd.iPixelType = PFD_TYPE_RGBA;
    Pfd.cColorBits = 24;
    Format = ChoosePixelFormat(*Dc, &Pfd);
    if (Format == 0 || !SetPixelFormat(*Dc, Format, &Pfd))
        return FALSE;
    Context = wglCreateContext(*Dc);
    return Context != NULL && wglMakeCurrent(*Dc, Context);
}

static void
RenderUntilClosed(const char *ReadyName)
{
    HANDLE Ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, ReadyName);
    HWND Window;
    HDC Dc;
    ULONG Frame = 0;

    if (Ready == NULL || !CreateRenderWindow(&Window, &Dc))
        ExitProcess(2);
    for (;;)
    {
        MSG Message;

        while (PeekMessageA(&Message, NULL, 0, 0, PM_REMOVE))
        {
            if (Message.message == WM_QUIT)
                ExitProcess(0);
            TranslateMessage(&Message);
            DispatchMessageA(&Message);
        }
        DrawFrame(Frame);
        SwapBuffers(Dc);
        if (++Frame == READY_FRAMES)
            SetEvent(Ready);
    }
}

static DWORD WINAPI
ExitDuringRendering(LPVOID Param)
{
    WaitForSingleObject((HANDLE)Param, INFINITE);
    Sleep(RENDER_BEFORE_CLOSE_MS);
    ExitProcess(EXIT_CODE_FROM_THREAD);
    return 0;
}

static void
RenderUntilExitFromThread(const char *ReadyName)
{
    HANDLE Ready = OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, ReadyName);
    HWND Window;
    HDC Dc;
    ULONG Frame = 0;

    if (Ready == NULL || !CreateRenderWindow(&Window, &Dc))
        ExitProcess(2);
    if (CreateThread(NULL, 0, ExitDuringRendering, Ready, 0, NULL) == NULL)
        ExitProcess(2);
    for (;;)
    {
        DrawFrame(Frame);
        glFinish();
        SwapBuffers(Dc);
        if (++Frame == READY_FRAMES)
            SetEvent(Ready);
    }
}

static DWORD WINAPI
RenderThread(LPVOID Param)
{
    RenderUntilClosed(Param);
    return 0;
}

static void
RenderAfterSignal(char *Name, BOOL OtherThread)
{
    HANDLE Show = OpenEventA(SYNCHRONIZE, FALSE, Name), Thread;

    if (Show == NULL || WaitForSingleObject(Show, SHOW_LIMIT_MS) != WAIT_OBJECT_0)
        ExitProcess(2);
    if (!OtherThread)
        RenderUntilClosed(Name);
    Thread = CreateThread(NULL, 0, RenderThread, Name, 0, NULL);
    if (Thread != NULL)
        WaitForSingleObject(Thread, INFINITE);
    ExitProcess(2);
}

static void
RenderFewFrames(void)
{
    HWND Window;
    HDC Dc;
    ULONG Frame;

    if (!CreateRenderWindow(&Window, &Dc))
        ExitProcess(2);
    for (Frame = 0; Frame < FOLLOWUP_FRAMES; ++Frame)
    {
        DrawFrame(Frame);
        SwapBuffers(Dc);
    }
    glFinish();
    ExitProcess(0);
}

static void
GetChildCommandLine(char CommandLine[CHILD_COMMAND_LINE], const char *Arguments)
{
    char **Argv;

    winetest_get_mainargs(&Argv);
    _snprintf(CommandLine, CHILD_COMMAND_LINE, "\"%s\" wgl_close_midrender %s", Argv[0], Arguments);
    CommandLine[CHILD_COMMAND_LINE - 1] = 0;
}

static BOOL
StartChild(const char *Arguments, PROCESS_INFORMATION *Process)
{
    char CommandLine[CHILD_COMMAND_LINE];
    STARTUPINFOA Startup = { sizeof(Startup) };

    GetChildCommandLine(CommandLine, Arguments);
    return CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Process);
}

static BOOL CALLBACK
PostCloseToWindow(HWND Window, LPARAM Param)
{
    UNREFERENCED_PARAMETER(Param);
    PostMessageA(Window, WM_CLOSE, 0, 0);
    return TRUE;
}

#define PUMP_BATCH 32
#define PUMPS_BEFORE_WINDOW (4 * PUMP_BATCH)
#define EARLY_EXIT_CODE 5

typedef enum _START_RESULT
{
    START_FAILED,
    START_EXITED,
    START_WAIT_FAILED,
    START_TIMED_OUT,
    START_SHOWN
} START_RESULT;

typedef struct _PROCESS_WINDOW
{
    DWORD ProcessId;
    HWND Window;
} PROCESS_WINDOW;

/* The event only ends the wait: FindProcessWindow looks for the window */
static void CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
}

static BOOL CALLBACK
MatchProcessWindow(HWND Window, LPARAM Param)
{
    PROCESS_WINDOW *Search = (PROCESS_WINDOW *)Param;
    DWORD ProcessId = 0;
    char Class[32];

    GetWindowThreadProcessId(Window, &ProcessId);
    /* A console window reports the program that runs in it as its process */
    if (ProcessId != Search->ProcessId || !IsWindowVisible(Window) ||
        GetClassNameA(Window, Class, sizeof(Class)) == 0 || strcmp(Class, "ConsoleWindowClass") == 0)
    {
        return TRUE;
    }
    Search->Window = Window;
    return FALSE;
}

static HWND
FindProcessWindow(DWORD ProcessId)
{
    PROCESS_WINDOW Search = { ProcessId, NULL };

    EnumWindows(MatchProcessWindow, (LPARAM)&Search);
    return Search.Window;
}

static void
CloseProcessWindow(DWORD ProcessId)
{
    HWND Window = FindProcessWindow(ProcessId);

    ok(Window != NULL && PostMessageA(Window, WM_CLOSE, 0, 0), "process %lu has no window to close: %lu\n", ProcessId,
       GetLastError());
}

static void
StopProcess(HANDLE Process)
{
    DWORD Wait;

    TerminateProcess(Process, 3);
    Wait = WaitForSingleObject(Process, EXIT_LIMIT_MS);
    ok(Wait == WAIT_OBJECT_0, "the terminated process did not stop: %lu\n", Wait);
}

static void
PumpBatch(void)
{
    MSG Message;
    ULONG Count;

    for (Count = 0; Count < PUMP_BATCH && PeekMessageA(&Message, NULL, 0, 0, PM_REMOVE); ++Count)
        DispatchMessageA(&Message);
}

/* A close posted before the program has a window reaches nobody: wait until it shows one */
static START_RESULT
StartAndWaitForWindow(char *CommandLine, DWORD Limit, PROCESS_INFORMATION *Process, DWORD *ExitCode)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    START_RESULT Result = START_FAILED;
    HWINEVENTHOOK Hook;
    DWORD Wait, Start, Passed;

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    if (Hook == NULL)
        return START_FAILED;
    if (CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Process))
    {
        Start = GetTickCount();
        for (;;)
        {
            PumpBatch();
            if (FindProcessWindow(Process->dwProcessId) != NULL)
            {
                Result = START_SHOWN;
                break;
            }
            /* While messages are waiting, the wait below returns for them and not for the process */
            if (WaitForSingleObject(Process->hProcess, 0) == WAIT_OBJECT_0)
            {
                GetExitCodeProcess(Process->hProcess, ExitCode);
                Result = START_EXITED;
                break;
            }
            Passed = GetTickCount() - Start;
            if (Passed >= Limit)
            {
                Result = START_TIMED_OUT;
                break;
            }
            Wait = MsgWaitForMultipleObjectsEx(1, &Process->hProcess, Limit - Passed, QS_ALLINPUT,
                                               MWMO_INPUTAVAILABLE);
            if (Wait == WAIT_FAILED)
            {
                Result = START_WAIT_FAILED;
                break;
            }
        }
        if (Result != START_SHOWN)
        {
            if (Result != START_EXITED)
                StopProcess(Process->hProcess);
            CloseHandle(Process->hThread);
            CloseHandle(Process->hProcess);
            ZeroMemory(Process, sizeof(*Process));
        }
    }
    UnhookWinEvent(Hook);
    return Result;
}

static BOOL
StartProgram(const char *Path, PROCESS_INFORMATION *Process)
{
    char CommandLine[MAX_PATH + 2];
    START_RESULT Result;
    DWORD ExitCode = 0;

    _snprintf(CommandLine, sizeof(CommandLine), "\"%s\"", Path);
    CommandLine[sizeof(CommandLine) - 1] = 0;
    Result = StartAndWaitForWindow(CommandLine, SHOW_LIMIT_MS, Process, &ExitCode);
    ok(Result == START_SHOWN, "%s showed no window: result %d, exit code %lu\n", Path, Result, ExitCode);
    return Result == START_SHOWN;
}

static void
CheckGpuStillRenders(ULONG Round)
{
    PROCESS_INFORMATION Process;
    DWORD Start, Wait, Code = 1;

    ok(StartChild("frames", &Process), "round %lu: follow-up child failed to start: %lu\n", Round, GetLastError());
    if (Process.hProcess == NULL)
        return;
    Start = GetTickCount();
    Wait = WaitForSingleObject(Process.hProcess, FOLLOWUP_LIMIT_MS);
    trace("round %lu: follow-up %lu frames took %lu ms\n", Round, (ULONG)FOLLOWUP_FRAMES, GetTickCount() - Start);
    ok(Wait == WAIT_OBJECT_0, "round %lu: rendering after the close did not finish: %lu\n", Round, Wait);
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    else
    {
        GetExitCodeProcess(Process.hProcess, &Code);
        ok(Code == 0, "round %lu: follow-up child exited with %lu\n", Round, Code);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
RunRound(ULONG Round, BOOL Kill)
{
    PROCESS_INFORMATION Process = {0};
    HANDLE Ready;
    char Name[64], Arguments[96];
    DWORD Wait, Start;

    _snprintf(Name, sizeof(Name), "wgl_close_midrender_%lu_%lu", GetCurrentProcessId(), Round);
    Name[sizeof(Name) - 1] = 0;
    _snprintf(Arguments, sizeof(Arguments), "render %s", Name);
    Arguments[sizeof(Arguments) - 1] = 0;
    Ready = CreateEventA(NULL, TRUE, FALSE, Name);
    ok(StartChild(Arguments, &Process), "round %lu: child failed to start: %lu\n", Round, GetLastError());
    if (Process.hProcess == NULL)
    {
        CloseHandle(Ready);
        return;
    }
    {
        HANDLE Objects[2] = { Ready, Process.hProcess };

        Wait = WaitForMultipleObjects(2, Objects, FALSE, READY_LIMIT_MS);
    }
    ok(Wait == WAIT_OBJECT_0, "round %lu: child did not start rendering: %lu\n", Round, Wait);
    if (Wait == WAIT_OBJECT_0)
    {
        Sleep(RENDER_BEFORE_CLOSE_MS);
        Start = GetTickCount();
        if (Kill)
            TerminateProcess(Process.hProcess, 7);
        else
            EnumThreadWindows(Process.dwThreadId, PostCloseToWindow, 0);
        Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
        trace("round %lu: %s took %lu ms to exit\n", Round, Kill ? "kill" : "close", GetTickCount() - Start);
        ok(Wait == WAIT_OBJECT_0, "round %lu: process did not exit after %s: %lu\n",
           Round, Kill ? "kill" : "close", Wait);
    }
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(Ready);
    CheckGpuStillRenders(Round);
}

static void
RunExitFromThreadRound(ULONG Round)
{
    PROCESS_INFORMATION Process = {0};
    char Name[64], Arguments[96];
    DWORD Wait, Start, Code = 0;

    _snprintf(Name, sizeof(Name), "wgl_exit_midrender_%lu_%lu", GetCurrentProcessId(), Round);
    Name[sizeof(Name) - 1] = 0;
    _snprintf(Arguments, sizeof(Arguments), "exitthread %s", Name);
    Arguments[sizeof(Arguments) - 1] = 0;
    {
        HANDLE Ready = CreateEventA(NULL, TRUE, FALSE, Name);

        ok(StartChild(Arguments, &Process), "exit round %lu: child failed to start: %lu\n", Round, GetLastError());
        if (Process.hProcess == NULL)
        {
            CloseHandle(Ready);
            return;
        }
        Start = GetTickCount();
        Wait = WaitForSingleObject(Process.hProcess, READY_LIMIT_MS + EXIT_LIMIT_MS);
        trace("exit round %lu: took %lu ms\n", Round, GetTickCount() - Start);
        ok(Wait == WAIT_OBJECT_0, "exit round %lu: process did not exit: %lu\n", Round, Wait);
        CloseHandle(Ready);
    }
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    else
    {
        GetExitCodeProcess(Process.hProcess, &Code);
        ok(Code == EXIT_CODE_FROM_THREAD, "exit round %lu: exit code %lu\n", Round, Code);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CheckGpuStillRenders(Round);
}

static void
RunGearsExitRound(ULONG Round)
{
    PROCESS_INFORMATION Process = {0};
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Path[MAX_PATH];
    HANDLE Thread;
    DWORD Wait, Start;

    if (SearchPathA(NULL, "glgears.exe", NULL, sizeof(Path), Path, NULL) == 0)
    {
        skip("glgears is not installed\n");
        return;
    }
    ok(CreateProcessA(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process),
       "glgears failed to start: %lu\n", GetLastError());
    if (Process.hProcess == NULL)
        return;
    Sleep(GEARS_RUN_MS);
    Start = GetTickCount();
    Thread = CreateRemoteThread(Process.hProcess, NULL, 0,
                                (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "ExitProcess"),
                                (LPVOID)EXIT_CODE_FROM_THREAD, 0, NULL);
    ok(Thread != NULL, "gears round %lu: CreateRemoteThread failed: %lu\n", Round, GetLastError());
    if (Thread != NULL)
        CloseHandle(Thread);
    Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
    trace("gears round %lu: took %lu ms to exit\n", Round, GetTickCount() - Start);
    ok(Wait == WAIT_OBJECT_0, "gears round %lu: process did not exit: %lu\n", Round, Wait);
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CheckGpuStillRenders(Round);
}

static void
RunGearsCloseRound(ULONG Round)
{
    PROCESS_INFORMATION Process = {0};
    char Path[MAX_PATH];
    DWORD Wait, Start;

    if (SearchPathA(NULL, "glgears.exe", NULL, sizeof(Path), Path, NULL) == 0)
    {
        skip("glgears is not installed\n");
        return;
    }
    if (!StartProgram(Path, &Process))
        return;
    Sleep(GEARS_RUN_MS);
    Start = GetTickCount();
    CloseProcessWindow(Process.dwProcessId);
    Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
    trace("gears close round %lu: took %lu ms to exit\n", Round, GetTickCount() - Start);
    ok(Wait == WAIT_OBJECT_0, "gears close round %lu: process did not exit: %lu\n", Round, Wait);
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CheckGpuStillRenders(Round);
}

typedef HRESULT (WINAPI *PFN_CREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, void **);
typedef void (WINAPI *PFN_CLOSE_PSEUDO_CONSOLE)(void *);

static DWORD WINAPI
DrainConsoleOutput(LPVOID Param)
{
    char Buffer[1024];
    DWORD Read;

    while (ReadFile((HANDLE)Param, Buffer, sizeof(Buffer), &Read, NULL) && Read != 0)
        continue;
    return 0;
}

static void
RunGearsPseudoConsoleRound(ULONG Round, BOOL CtrlC)
{
    HMODULE Kernel32 = GetModuleHandleA("kernel32.dll");
    PFN_CREATE_PSEUDO_CONSOLE Create = (PFN_CREATE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "CreatePseudoConsole");
    PFN_CLOSE_PSEUDO_CONSOLE Close = (PFN_CLOSE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "ClosePseudoConsole");
    PROCESS_INFORMATION Process = {0};
    STARTUPINFOEXA Startup = {{ sizeof(Startup) }};
    HANDLE InputRead = NULL, InputWrite = NULL, OutputRead = NULL, OutputWrite = NULL, Reader;
    void *Console = NULL;
    char Path[MAX_PATH];
    SIZE_T Size = 0;
    COORD ConsoleSize = { 80, 25 };
    DWORD Wait, Start, Written, Code = 0;

    if (Create == NULL || Close == NULL || SearchPathA(NULL, "glgears.exe", NULL, sizeof(Path), Path, NULL) == 0)
    {
        skip("glgears or the pseudo console is not available\n");
        return;
    }
    ok(CreatePipe(&InputRead, &InputWrite, NULL, 0) && CreatePipe(&OutputRead, &OutputWrite, NULL, 0),
       "pipes failed: %lu\n", GetLastError());
    ok(Create(ConsoleSize, InputRead, OutputWrite, 0, &Console) == S_OK, "CreatePseudoConsole failed\n");
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
    Reader = CreateThread(NULL, 0, DrainConsoleOutput, OutputRead, 0, NULL);
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size), "attribute list failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE_VALUE, Console,
                                 sizeof(Console), NULL, NULL), "attribute failed: %lu\n", GetLastError());
    ok(CreateProcessA(Path, NULL, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &Startup.StartupInfo, &Process),
       "glgears failed to start in the pseudo console: %lu\n", GetLastError());
    if (Process.hProcess != NULL)
    {
        Sleep(GEARS_RUN_MS);
        Start = GetTickCount();
        if (CtrlC)
        {
            ok(WriteFile(InputWrite, "\x03", 1, &Written, NULL), "gears ctrl-c round %lu: write failed: %lu\n",
               Round, GetLastError());
        }
        else
        {
            Close(Console);
            Console = NULL;
            CloseHandle(InputWrite);
            InputWrite = NULL;
        }
        Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
        trace("gears %s round %lu: took %lu ms to exit\n", CtrlC ? "ctrl-c" : "console", Round, GetTickCount() - Start);
        ok(Wait == WAIT_OBJECT_0, "gears %s round %lu: process did not exit: %lu\n", CtrlC ? "ctrl-c" : "console",
           Round, Wait);
        if (Wait != WAIT_OBJECT_0)
            StopProcess(Process.hProcess);
        else if (CtrlC)
        {
            GetExitCodeProcess(Process.hProcess, &Code);
            ok(Code == (DWORD)STATUS_CONTROL_C_EXIT, "gears ctrl-c round %lu: exit code %#lx\n", Round, Code);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    if (Console != NULL)
        Close(Console);
    if (InputWrite != NULL)
        CloseHandle(InputWrite);
    if (Reader != NULL)
    {
        WaitForSingleObject(Reader, 2000);
        CancelSynchronousIo(Reader);
        CloseHandle(Reader);
    }
    CloseHandle(OutputRead);
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    CheckGpuStillRenders(Round);
}

static HANDLE ShowChild;
static ULONG Pumps;

/* Keeps the queue from ever getting empty */
static LRESULT CALLBACK
BusyWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_APP)
    {
        PostMessageA(Window, WM_APP, 0, 0);
        if (++Pumps == PUMPS_BEFORE_WINDOW && ShowChild != NULL)
            SetEvent(ShowChild);
        return 0;
    }
    return DefWindowProcA(Window, Message, WParam, LParam);
}

static void
CheckLateWindow(const char *Mode, const char *Name)
{
    PROCESS_INFORMATION Process = {0};
    char Arguments[96], CommandLine[CHILD_COMMAND_LINE];
    START_RESULT Result;
    DWORD Wait, Code = 0;

    _snprintf(Arguments, sizeof(Arguments), "%s %s", Mode, Name);
    Arguments[sizeof(Arguments) - 1] = 0;
    GetChildCommandLine(CommandLine, Arguments);
    Result = StartAndWaitForWindow(CommandLine, SHOW_LIMIT_MS, &Process, &Code);
    ok(Result == START_SHOWN, "%s: result %d, exit code %lu\n", Mode, Result, Code);
    if (Result != START_SHOWN)
        return;
    CloseProcessWindow(Process.dwProcessId);
    Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
    ok(Wait == WAIT_OBJECT_0, "%s: process did not exit after close: %lu\n", Mode, Wait);
    Code = 1;
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    else if (GetExitCodeProcess(Process.hProcess, &Code))
        ok(Code == 0, "%s: exit code %lu\n", Mode, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
CheckNoWindow(const char *Arguments, DWORD Limit, START_RESULT Expected, DWORD ExpectedCode)
{
    PROCESS_INFORMATION Process = {0};
    char CommandLine[CHILD_COMMAND_LINE];
    START_RESULT Result;
    DWORD Code = 0;

    GetChildCommandLine(CommandLine, Arguments);
    Result = StartAndWaitForWindow(CommandLine, Limit, &Process, &Code);
    ok(Result == Expected && Code == ExpectedCode, "%s: result %d, exit code %lu\n", Arguments, Result, Code);
    ok(Process.hProcess == NULL, "%s: the process is still open\n", Arguments);
}

static void
TestWindowWait(void)
{
    PROCESS_INFORMATION Process = {0};
    WNDCLASSA Class = {0};
    char Name[64], Arguments[96], CommandLine[CHILD_COMMAND_LINE];
    START_RESULT Result;
    DWORD Code = 0;
    HANDLE Event;
    HWND Busy;

    Class.lpfnWndProc = BusyWindowProc;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.lpszClassName = "wgl_close_midrender_busy";
    RegisterClassA(&Class);
    Busy = CreateWindowA(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    _snprintf(Name, sizeof(Name), "wgl_close_midrender_show_%lu", GetCurrentProcessId());
    Name[sizeof(Name) - 1] = 0;
    Event = CreateEventA(NULL, TRUE, TRUE, Name);
    ok(Busy != NULL && Event != NULL, "setup failed: %lu\n", GetLastError());
    if (Busy == NULL || Event == NULL)
        goto Done;

    /* With an empty queue only the show event ends the wait */
    CheckLateWindow("late", Name);
    CheckLateWindow("lateworker", Name);
    CheckNoWindow("leave", SHOW_LIMIT_MS, START_EXITED, EARLY_EXIT_CODE);

    /* The window comes only after the wait has handled several batches of messages */
    ResetEvent(Event);
    Pumps = 0;
    ShowChild = Event;
    PostMessageA(Busy, WM_APP, 0, 0);
    CheckLateWindow("late", Name);
    ok(Pumps >= PUMPS_BEFORE_WINDOW, "the window came after %lu messages\n", Pumps);
    ResetEvent(Event);
    Pumps = 0;
    CheckLateWindow("lateworker", Name);
    ok(Pumps >= PUMPS_BEFORE_WINDOW, "the window came after %lu messages\n", Pumps);
    ShowChild = NULL;
    ResetEvent(Event);
    CheckNoWindow("leave", SHOW_LIMIT_MS, START_EXITED, EARLY_EXIT_CODE);

    /* Nobody signals this child, and the limit has passed from the start */
    _snprintf(Arguments, sizeof(Arguments), "late %s", Name);
    Arguments[sizeof(Arguments) - 1] = 0;
    CheckNoWindow(Arguments, 0, START_TIMED_OUT, 0);

    strcpy(CommandLine, "wgl_close_midrender_missing.exe");
    Result = StartAndWaitForWindow(CommandLine, SHOW_LIMIT_MS, &Process, &Code);
    ok(Result == START_FAILED, "missing program: result %d\n", Result);

Done:
    if (Event != NULL)
        CloseHandle(Event);
    if (Busy != NULL)
        DestroyWindow(Busy);
}

static BOOL
IsOpenGL20Available(void)
{
    PIXELFORMATDESCRIPTOR Pfd = { sizeof(Pfd), 1 };
    BOOL Available = FALSE;
    HGLRC Context;
    HWND Window;
    HDC Dc;
    int Format;

    Window = CreateWindowA("static", NULL, WS_POPUP, 0, 0, 16, 16, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowA failed: %lu\n", GetLastError());
    if (Window == NULL)
        return FALSE;
    Dc = GetDC(Window);
    Pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    Pfd.iPixelType = PFD_TYPE_RGBA;
    Pfd.cColorBits = 24;
    Format = ChoosePixelFormat(Dc, &Pfd);
    Context = Format != 0 && SetPixelFormat(Dc, Format, &Pfd) ? wglCreateContext(Dc) : NULL;
    ok(Context != NULL && wglMakeCurrent(Dc, Context), "no current OpenGL context: %lu\n", GetLastError());
    if (Context != NULL)
    {
        Available = wglGetProcAddress("glCreateShader") != NULL;
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(Context);
    }
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
    return Available;
}

static void
RunBenchmarkRound(void)
{
    PROCESS_INFORMATION Process = {0};
    char Path[MAX_PATH];
    DWORD Wait, Start;

    GetSystemDirectoryA(Path, sizeof(Path));
    strncat(Path, "\\glmark2.exe", sizeof(Path) - strlen(Path) - 1);
    if (GetFileAttributesA(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("glmark2 is not installed\n");
        return;
    }
    if (!IsOpenGL20Available())
    {
        skip("glmark2 needs OpenGL 2.0, which this system doesn't have\n");
        return;
    }
    if (!StartProgram(Path, &Process))
        return;
    Sleep(BENCHMARK_RUN_MS);
    Start = GetTickCount();
    CloseProcessWindow(Process.dwProcessId);
    Wait = WaitForSingleObject(Process.hProcess, EXIT_LIMIT_MS);
    trace("glmark2 took %lu ms to exit\n", GetTickCount() - Start);
    ok(Wait == WAIT_OBJECT_0, "glmark2 did not exit after close: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        StopProcess(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CheckGpuStillRenders(ROUNDS);
}

START_TEST(wgl_close_midrender)
{
    char **Argv;
    int Argc = winetest_get_mainargs(&Argv);
    ULONG Round;

    if (Argc >= 4 && strcmp(Argv[2], "render") == 0)
    {
        RenderUntilClosed(Argv[3]);
        return;
    }
    if (Argc >= 4 && strcmp(Argv[2], "exitthread") == 0)
    {
        RenderUntilExitFromThread(Argv[3]);
        return;
    }
    if (Argc >= 4 && strcmp(Argv[2], "late") == 0)
    {
        RenderAfterSignal(Argv[3], FALSE);
        return;
    }
    if (Argc >= 4 && strcmp(Argv[2], "lateworker") == 0)
    {
        RenderAfterSignal(Argv[3], TRUE);
        return;
    }
    if (Argc >= 3 && strcmp(Argv[2], "leave") == 0)
        ExitProcess(EARLY_EXIT_CODE);
    if (Argc >= 3 && strcmp(Argv[2], "frames") == 0)
    {
        RenderFewFrames();
        return;
    }
    TestWindowWait();
    for (Round = 0; Round < ROUNDS; ++Round)
        RunRound(Round, (Round & 1) != 0);
    RunBenchmarkRound();
}

START_TEST(wgl_gears_exit)
{
    ULONG Round;

    for (Round = 0; Round < EXIT_ROUNDS; ++Round)
        RunGearsPseudoConsoleRound(Round, TRUE);
    for (Round = 0; Round < EXIT_ROUNDS; ++Round)
        RunGearsPseudoConsoleRound(Round, FALSE);
    for (Round = 0; Round < EXIT_ROUNDS; ++Round)
        RunGearsCloseRound(Round);
    for (Round = 0; Round < EXIT_ROUNDS; ++Round)
        RunGearsExitRound(Round);
    for (Round = 0; Round < EXIT_ROUNDS; ++Round)
        RunExitFromThreadRound(Round);
}
