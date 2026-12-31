/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that threads blocked in message waits end with their process or on TerminateThread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ProcessExitThreadsTest"
#define DESKTOPNAME L"ProcessExitThreadsDesktop"

typedef enum _WAIT_KIND
{
    WaitGetMessage,
    WaitSendMessage,
    WaitSentMessageArrival
} WAIT_KIND;

typedef struct _EXIT_THREAD
{
    WAIT_KIND Kind;
    PCWSTR Desktop;
    HANDLE Ready;
    HANDLE Blocked;
    HWND Window;
    HWND Target;
} EXIT_THREAD;

static LRESULT CALLBACK ExitProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI WaitingThread(LPVOID Parameter)
{
    EXIT_THREAD *Data = Parameter;
    HANDLE Never;
    MSG Msg;

    if (Data->Desktop != NULL)
        SetThreadDesktop(CreateDesktopW(Data->Desktop, NULL, NULL, 0, GENERIC_ALL, NULL));
    Data->Window = CreateWindowW(CLASSNAME, L"exit", WS_OVERLAPPEDWINDOW, 100, 100, 200, 200, NULL, NULL,
                                 GetModuleHandleW(NULL), NULL);
    SetEvent(Data->Ready);
    switch (Data->Kind)
    {
        case WaitGetMessage:
            while (GetMessageW(&Msg, NULL, 0, 0))
                DispatchMessageW(&Msg);
            break;
        case WaitSendMessage:
            SendMessageW(Data->Target, WM_NULL, 0, 0);
            break;
        case WaitSentMessageArrival:
            MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_SENDMESSAGE);
            SetEvent(Data->Blocked);
            Never = CreateEventW(NULL, TRUE, FALSE, NULL);
            WaitForSingleObject(Never, INFINITE);
            break;
    }
    return 0;
}

static HANDLE StartWaiting(EXIT_THREAD *Data, WAIT_KIND Kind, PCWSTR Desktop, HWND Target)
{
    HANDLE Thread;

    Data->Kind = Kind;
    Data->Desktop = Desktop;
    Data->Target = Target;
    Data->Window = NULL;
    Data->Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Data->Blocked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WaitingThread, Data, 0, NULL);
    if (Thread != NULL)
        WaitForSingleObject(Data->Ready, INFINITE);
    return Thread;
}

static DWORD WINAPI SendingThread(LPVOID Parameter)
{
    EXIT_THREAD *Data = Parameter;

    if (Data->Desktop != NULL)
        SetThreadDesktop(OpenDesktopW(Data->Desktop, 0, FALSE, GENERIC_ALL));
    SendMessageW(Data->Window, WM_NULL, 0, 0);
    return 0;
}

/* A sent message is answered only from inside the waiting call, so once it returns the thread is in the wait loop */
static void ReachWait(EXIT_THREAD *Data)
{
    HANDLE Thread = CreateThread(NULL, 0, SendingThread, Data, 0, NULL);

    if (Thread == NULL)
        return;
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

static void RunScenario(int Scenario)
{
    EXIT_THREAD Data;
    EXIT_THREAD Receiver;
    HANDLE Thread;

    switch (Scenario)
    {
        case 1:
            StartWaiting(&Data, WaitGetMessage, NULL, NULL);
            ReachWait(&Data);
            break;
        case 2:
            StartWaiting(&Data, WaitGetMessage, DESKTOPNAME, NULL);
            ReachWait(&Data);
            break;
        case 3:
            StartWaiting(&Receiver, WaitSentMessageArrival, NULL, NULL);
            StartWaiting(&Data, WaitSendMessage, NULL, Receiver.Window);
            WaitForSingleObject(Receiver.Blocked, INFINITE);
            break;
        case 4:
            Thread = StartWaiting(&Data, WaitGetMessage, NULL, NULL);
            ReachWait(&Data);
            TerminateThread(Thread, 7);
            WaitForSingleObject(Thread, INFINITE);
            break;
        case 5:
            StartWaiting(&Receiver, WaitSentMessageArrival, NULL, NULL);
            Thread = StartWaiting(&Data, WaitSendMessage, NULL, Receiver.Window);
            WaitForSingleObject(Receiver.Blocked, INFINITE);
            TerminateThread(Thread, 7);
            WaitForSingleObject(Thread, INFINITE);
            break;
    }
    ExitProcess(0);
}

static void Test_Scenario(int Scenario, const char *What)
{
    WCHAR Path[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Wait;
    DWORD Code = 0xdeadbeef;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(CommandLine, L"\"%s\" ProcessExitThreads scenario %d", Path, Scenario);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "%s: CreateProcess failed: %lu\n", What, GetLastError());
        return;
    }
    Wait = WaitForSingleObject(Process.hProcess, 3000);
    ok(Wait == WAIT_OBJECT_0, "%s: the process did not exit (wait %lu)\n", What, Wait);
    if (Wait != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, 1);
    else
        ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 0, "%s: exit code %lu\n", What, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(ProcessExitThreads)
{
    WNDCLASSW Class = { 0 };
    PCWSTR Argument = wcsstr(GetCommandLineW(), L" scenario ");

    Class.lpfnWndProc = ExitProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    RegisterClassW(&Class);
    if (Argument != NULL)
        RunScenario(_wtoi(Argument + 10));

    Test_Scenario(1, "ExitProcess, a thread in GetMessage");
    Test_Scenario(2, "ExitProcess, a thread in GetMessage on a desktop it created");
    Test_Scenario(3, "ExitProcess, a thread in SendMessage to a thread that does not answer");
    Test_Scenario(4, "TerminateThread, a thread in GetMessage");
    Test_Scenario(5, "TerminateThread, a thread in SendMessage to a thread that does not answer");
}
