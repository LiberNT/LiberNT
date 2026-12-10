/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the console window owner that console servers give to their windows
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#include <wincon.h>
#include <ndk/rtlfuncs.h>

#define CONSOLE_NOTIFY_CONSOLE_APPLICATION 1
#define CONSOLE_SET_WINDOW_OWNER 6
#define CONSOLE_END_TASK 7
#define CPI_NEWPROCESSWINDOW 0x00000001

typedef struct _PROCESS_NOTIFY
{
    DWORD ProcessId;
    DWORD Flags;
} PROCESS_NOTIFY;

typedef struct _END_TASK
{
    HANDLE ProcessId;
    HWND Window;
    ULONG ConsoleEventCode;
    ULONG ConsoleFlags;
} END_TASK;

typedef struct _WINDOW_OWNER
{
    HWND Window;
    ULONG ProcessId;
    ULONG ThreadId;
} WINDOW_OWNER;

typedef NTSTATUS (WINAPI *PFN_CONSOLE_CONTROL)(ULONG, PVOID, DWORD);

static PFN_CONSOLE_CONTROL pConsoleControl;
static CHAR TestPath[MAX_PATH];

static NTSTATUS
SetOwner(HWND Window, DWORD ProcessId, DWORD ThreadId)
{
    WINDOW_OWNER Owner = { Window, ProcessId, ThreadId };

    return pConsoleControl(CONSOLE_SET_WINDOW_OWNER, &Owner, sizeof(Owner));
}

static DWORD
RunChild(PCSTR Mode, ULONG_PTR Argument)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    CHAR Command[MAX_PATH + 64];
    DWORD ExitCode = 0xffffffff;

    sprintf(Command, "\"%s\" ConsoleControl %s %I64u", TestPath, Mode, (ULONGLONG)Argument);
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "CreateProcess failed %lu\n", GetLastError());
        return ExitCode;
    }
    ok_long(WaitForSingleObject(Info.hProcess, INFINITE), WAIT_OBJECT_0);
    GetExitCodeProcess(Info.hProcess, &ExitCode);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return ExitCode;
}

static VOID
CheckOwner(int Line, HWND Window, DWORD ProcessId, DWORD ThreadId)
{
    ok_(__FILE__, Line)(RunChild("pid", (ULONG_PTR)Window) == ProcessId, "the window is owned by another process\n");
    ok_(__FILE__, Line)(RunChild("tid", (ULONG_PTR)Window) == ThreadId, "the window is owned by another thread\n");
}

#define CheckOwner(Window, ProcessId, ThreadId) CheckOwner(__LINE__, Window, ProcessId, ThreadId)

static DWORD WINAPI
WaitThread(PVOID Event)
{
    return WaitForSingleObject(Event, INFINITE);
}

static VOID
TestNotifyAndEndTask(VOID)
{
    PROCESS_NOTIFY Notify = { GetCurrentProcessId(), CPI_NEWPROCESSWINDOW };
    END_TASK EndTask = { UlongToHandle(GetCurrentProcessId()), NULL, CTRL_BREAK_EVENT, 2 };

    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, &Notify, sizeof(Notify)), STATUS_SUCCESS);
    Notify.Flags = 0;
    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, &Notify, sizeof(Notify)), STATUS_SUCCESS);
    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, &Notify, sizeof(Notify) - 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, &Notify, sizeof(Notify) + 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, NULL, sizeof(Notify)), STATUS_INVALID_PARAMETER);
    Notify.ProcessId = 0;
    ok_ntstatus(pConsoleControl(CONSOLE_NOTIFY_CONSOLE_APPLICATION, &Notify, sizeof(Notify)), STATUS_INVALID_CID);

    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask)), STATUS_SUCCESS);
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask) - 1), STATUS_SUCCESS);
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask) + 1), STATUS_SUCCESS);
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, 0), STATUS_SUCCESS);
    EndTask.Window = (HWND)(ULONG_PTR)0x1234;
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask)), STATUS_SUCCESS);
    EndTask.ProcessId = NULL;
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask)), STATUS_INVALID_HANDLE);
    EndTask.ProcessId = UlongToHandle(0x7fffff0);
    ok_ntstatus(pConsoleControl(CONSOLE_END_TASK, &EndTask, sizeof(EndTask)), STATUS_UNSUCCESSFUL);
}

static HWND
CreateTestWindow(PCWSTR ClassName, INT Extra)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = DefWindowProcW;
    Class.cbWndExtra = Extra;
    Class.lpszClassName = ClassName;
    RegisterClassW(&Class);
    return CreateWindowW(ClassName, L"owner", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
}

START_TEST(ConsoleControl)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Other;
    CHAR Command[MAX_PATH + 64];
    WINDOW_OWNER Owner;
    HWND Window, Plain;
    HANDLE Event, OtherEvent, Thread;
    DWORD Process = GetCurrentProcessId(), Main = GetCurrentThreadId(), Second, Self;
    char **Arguments;

    pConsoleControl = (PFN_CONSOLE_CONTROL)GetProcAddress(GetModuleHandleW(L"user32.dll"), "ConsoleControl");
    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        ULONG_PTR Argument = (ULONG_PTR)_strtoui64(Arguments[3], NULL, 10);

        if (!strcmp(Arguments[2], "pid"))
        {
            GetWindowThreadProcessId((HWND)Argument, &Self);
            ExitProcess(Self);
        }
        if (!strcmp(Arguments[2], "tid"))
            ExitProcess(GetWindowThreadProcessId((HWND)Argument, NULL));
        if (!strcmp(Arguments[2], "wait"))
            ExitProcess(WaitForSingleObject((HANDLE)Argument, INFINITE));
        ExitProcess(0xfffffffe);
    }
    if (!pConsoleControl)
    {
        skip("user32 has no ConsoleControl\n");
        return;
    }
    GetModuleFileNameA(NULL, TestPath, sizeof(TestPath));
    TestNotifyAndEndTask();

    Window = CreateTestWindow(L"ConsoleControlOwner", 3 * sizeof(DWORD));
    Plain = CreateTestWindow(L"ConsoleControlPlain", 0);
    ok(Window && Plain, "CreateWindow failed %lu\n", GetLastError());
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WaitThread, Event, 0, &Second);
    OtherEvent = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    sprintf(Command, "\"%s\" ConsoleControl wait %I64u", TestPath, (ULONGLONG)(ULONG_PTR)OtherEvent);
    ok(CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Other), "CreateProcess failed %lu\n",
       GetLastError());

    Owner.Window = Window;
    Owner.ProcessId = Process;
    Owner.ThreadId = Main;
    ok_ntstatus(pConsoleControl(CONSOLE_SET_WINDOW_OWNER, &Owner, sizeof(Owner) - 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pConsoleControl(CONSOLE_SET_WINDOW_OWNER, &Owner, sizeof(Owner) + 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pConsoleControl(CONSOLE_SET_WINDOW_OWNER, NULL, sizeof(Owner)), STATUS_INVALID_PARAMETER);
    CheckOwner(Window, Process, Main);

    ok_ntstatus(SetOwner(Window, Other.dwProcessId, Other.dwThreadId), STATUS_SUCCESS);
    CheckOwner(Window, Other.dwProcessId, Other.dwThreadId);
    ok_long(GetWindowLongW(Window, 0), 0);
    ok_long(GetWindowLongW(Window, sizeof(DWORD)), 0);
    Self = 0;
    ok_long(GetWindowThreadProcessId(Window, &Self), Main);
    ok_long(Self, Process);

    ok_ntstatus(SetOwner(Window, Process, Second), STATUS_SUCCESS);
    CheckOwner(Window, Process, Second);
    ok_ntstatus(SetOwner(Plain, Process, Second), STATUS_SUCCESS);
    CheckOwner(Plain, Process, Second);
    SetWindowLongW(Window, 0, 77);
    SetWindowLongW(Window, sizeof(DWORD), 66);
    CheckOwner(Window, Process, Second);

    ok_ntstatus(SetOwner(Window, Process, Other.dwThreadId), STATUS_ACCESS_DENIED);
    ok_ntstatus(SetOwner(Window, Other.dwProcessId, Main), STATUS_ACCESS_DENIED);
    ok_ntstatus(SetOwner(Window, Process, 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(SetOwner(Window, 0, Main), STATUS_ACCESS_DENIED);
    ok_ntstatus(SetOwner(NULL, Process, Main), STATUS_ACCESS_DENIED);
    ok_ntstatus(SetOwner(GetDesktopWindow(), Process, Main), STATUS_ACCESS_DENIED);
    CheckOwner(Window, Process, Second);

    ok_ntstatus(SetOwner(Window, Other.dwProcessId, Other.dwThreadId), STATUS_SUCCESS);
    SetEvent(OtherEvent);
    ok_long(WaitForSingleObject(Other.hProcess, INFINITE), WAIT_OBJECT_0);
    CheckOwner(Window, Other.dwProcessId, Other.dwThreadId);
    ok_ntstatus(SetOwner(Window, Other.dwProcessId, Other.dwThreadId), STATUS_ACCESS_DENIED);

    SetEvent(Event);
    ok_long(WaitForSingleObject(Thread, INFINITE), WAIT_OBJECT_0);
    ok_ntstatus(SetOwner(Window, Process, Second), STATUS_SUCCESS);
    CheckOwner(Window, Process, Second);
    ok_ntstatus(SetOwner(Window, Process, Main), STATUS_SUCCESS);
    CheckOwner(Window, Process, Main);

    DestroyWindow(Plain);
    DestroyWindow(Window);
    CloseHandle(Other.hThread);
    CloseHandle(Other.hProcess);
    CloseHandle(OtherEvent);
    CloseHandle(Thread);
    CloseHandle(Event);
}
