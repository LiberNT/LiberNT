/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that Ctrl+C ends a pending line read and discards the typed line
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"
#include <winuser.h>

#define COOKED_MODE (ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)
#define SHARED_NAME L"Local\\LiberNTConsoleCtrlCRead"

typedef struct _READ_RESULT
{
    BOOL Result;
    DWORD Count;
    DWORD Error;
    BOOL Finished;
    WCHAR Buffer[32];
} READ_RESULT;

typedef struct _CTRLC_CASE
{
    READ_RESULT First;
    READ_RESULT Second;
    BOOL HandlerCalled;
    BOOL FirstEndedByCtrlC;
    BOOL Foreground;
    UINT Sent;
} CTRLC_CASE;

typedef enum _CTRLC_SOURCE
{
    CtrlCWritten,
    CtrlCGenerated,
    CtrlCKeyboard
} CTRLC_SOURCE;

typedef struct _CTRLC_SHARED
{
    BOOL Ready;
    CTRLC_CASE Written;
    CTRLC_CASE Generated;
    CTRLC_CASE Keyboard;
} CTRLC_SHARED;

static HANDLE Input;
static HANDLE CtrlEvent;

static BOOL WINAPI CtrlHandler(DWORD Type)
{
    if (Type != CTRL_C_EVENT)
        return FALSE;
    SetEvent(CtrlEvent);
    return TRUE;
}

static DWORD WINAPI ReadThread(PVOID Parameter)
{
    READ_RESULT *Read = Parameter;

    SetLastError(0xdeadbeef);
    Read->Result = ReadConsoleW(Input, Read->Buffer, ARRAYSIZE(Read->Buffer) - 1, &Read->Count, NULL);
    Read->Error = GetLastError();
    Read->Buffer[min(Read->Count, ARRAYSIZE(Read->Buffer) - 1)] = 0;
    return 0;
}

static void TypeKeyRecords(WCHAR Char, WORD Key, DWORD ControlKeyState, DWORD Count)
{
    INPUT_RECORD Records[2];
    DWORD Written;

    ZeroMemory(Records, sizeof(Records));
    Records[0].EventType = KEY_EVENT;
    Records[0].Event.KeyEvent.bKeyDown = TRUE;
    Records[0].Event.KeyEvent.wRepeatCount = 1;
    Records[0].Event.KeyEvent.wVirtualKeyCode = Key;
    Records[0].Event.KeyEvent.wVirtualScanCode = (WORD)MapVirtualKeyW(Key, MAPVK_VK_TO_VSC);
    Records[0].Event.KeyEvent.uChar.UnicodeChar = Char;
    Records[0].Event.KeyEvent.dwControlKeyState = ControlKeyState;
    Records[1] = Records[0];
    Records[1].Event.KeyEvent.bKeyDown = FALSE;
    WriteConsoleInputW(Input, Records, Count, &Written);
}

static void TypeKey(WCHAR Char, WORD Key, DWORD ControlKeyState)
{
    TypeKeyRecords(Char, Key, ControlKeyState, 2);
}

static void TypeText(PCWSTR Text)
{
    for (; *Text; Text++)
    {
        WORD Key = (*Text == L'\r') ? VK_RETURN : (WORD)(VkKeyScanW(*Text) & 0xff);
        TypeKey(*Text, Key, 0);
    }
}

static HANDLE StartRead(READ_RESULT *Read)
{
    return CreateThread(NULL, 0, ReadThread, Read, 0, NULL);
}

static void FinishRead(HANDLE Thread, READ_RESULT *Read)
{
    if (!Thread)
        return;
    Read->Finished = (WaitForSingleObject(Thread, 3000) == WAIT_OBJECT_0);
    if (!Read->Finished)
        TerminateThread(Thread, 0);
    CloseHandle(Thread);
}

static UINT PressCtrlC(VOID)
{
    INPUT Inputs[4];

    ZeroMemory(Inputs, sizeof(Inputs));
    Inputs[0].type = Inputs[1].type = Inputs[2].type = Inputs[3].type = INPUT_KEYBOARD;
    Inputs[0].ki.wVk = Inputs[3].ki.wVk = VK_CONTROL;
    Inputs[1].ki.wVk = Inputs[2].ki.wVk = 'C';
    Inputs[2].ki.dwFlags = Inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(ARRAYSIZE(Inputs), Inputs, sizeof(INPUT));
}

static void WaitForEcho(SHORT StartX, SHORT Count)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);
    int Try;

    for (Try = 0; Try < 100; Try++)
    {
        if (GetConsoleScreenBufferInfo(Output, &Info) && Info.dwCursorPosition.X >= StartX + Count)
            return;
        Sleep(10);
    }
}

static void RunCase(CTRLC_CASE *Case, CTRLC_SOURCE Source)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Thread;

    FlushConsoleInputBuffer(Input);
    ResetEvent(CtrlEvent);
    GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &Info);
    Thread = StartRead(&Case->First);
    TypeText(L"abc");
    WaitForEcho(Info.dwCursorPosition.X, 3);
    if (Source == CtrlCGenerated)
    {
        GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
    }
    else if (Source == CtrlCKeyboard)
    {
        SetForegroundWindow(GetConsoleWindow());
        Sleep(200);
        Case->Foreground = (GetForegroundWindow() == GetConsoleWindow());
        Case->Sent = PressCtrlC();
    }
    else
    {
        TypeKeyRecords(3, 'C', LEFT_CTRL_PRESSED, 1);
    }
    Case->HandlerCalled = (WaitForSingleObject(CtrlEvent, Source == CtrlCWritten ? 300 : 3000) == WAIT_OBJECT_0);
    Case->FirstEndedByCtrlC = (WaitForSingleObject(Thread, 500) == WAIT_OBJECT_0);
    if (!Case->FirstEndedByCtrlC)
        TypeText(L"\r");
    FinishRead(Thread, &Case->First);

    Thread = StartRead(&Case->Second);
    TypeText(L"xyz\r");
    FinishRead(Thread, &Case->Second);
}

static DWORD RunChildTest(PCWSTR SharedName)
{
    HANDLE Mapping;
    CTRLC_SHARED *Shared;

    Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SharedName);
    if (!Mapping)
        return 1;
    Shared = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared));
    if (!Shared)
        return 2;

    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
    CtrlEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Input == INVALID_HANDLE_VALUE || !CtrlEvent || !SetConsoleCtrlHandler(NULL, FALSE) ||
        !SetConsoleCtrlHandler(CtrlHandler, TRUE) ||
        !SetConsoleMode(Input, COOKED_MODE | ENABLE_INSERT_MODE | ENABLE_EXTENDED_FLAGS))
    {
        return 3;
    }
    Shared->Ready = TRUE;

    RunCase(&Shared->Written, CtrlCWritten);
    RunCase(&Shared->Generated, CtrlCGenerated);
    RunCase(&Shared->Keyboard, CtrlCKeyboard);

    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
    return 0;
}

static void TraceCase(PCSTR Name, const CTRLC_CASE *Case)
{
    trace("%s: handler %d, read ended %d, result %d, %lu characters \"%S\", error %lu\n", Name,
          Case->HandlerCalled, Case->FirstEndedByCtrlC, Case->First.Result, Case->First.Count,
          Case->First.Buffer, Case->First.Error);
    trace("%s: next line finished %d, result %d, %lu characters \"%S\", error %lu\n", Name,
          Case->Second.Finished, Case->Second.Result, Case->Second.Count, Case->Second.Buffer, Case->Second.Error);
}

static void CheckNextLine(PCSTR Name, const CTRLC_CASE *Case)
{
    ok(Case->Second.Finished && Case->Second.Result, "%s: the next read did not complete\n", Name);
    ok(Case->Second.Count == 5 && !wcscmp(Case->Second.Buffer, L"xyz\r\n"),
       "%s: the next read returned %lu characters \"%S\", expected \"xyz\\r\\n\"\n",
       Name, Case->Second.Count, Case->Second.Buffer);
}

static void CheckWritten(const CTRLC_CASE *Case)
{
    TraceCase("Written Ctrl+C", Case);
    ok(!Case->HandlerCalled, "Written Ctrl+C: the handler was called\n");
    ok(Case->FirstEndedByCtrlC, "Written Ctrl+C: the pending read did not end\n");
    ok(Case->First.Finished && Case->First.Result, "Written Ctrl+C: the read did not complete\n");
    ok(Case->First.Count == 6 && !wcscmp(Case->First.Buffer, L"abc\x03\r\n"),
       "Written Ctrl+C: the read returned %lu characters \"%S\"\n", Case->First.Count, Case->First.Buffer);
    CheckNextLine("Written Ctrl+C", Case);
}

static void CheckGenerated(const CTRLC_CASE *Case)
{
    TraceCase("Generated Ctrl+C", Case);
    ok(Case->HandlerCalled, "Generated Ctrl+C: the handler was not called\n");
    todo_ros ok(Case->FirstEndedByCtrlC, "Generated Ctrl+C: the pending read did not end\n");
    ok(Case->First.Finished && Case->First.Result, "Generated Ctrl+C: the read did not complete\n");
    ok(Case->First.Count == 5 && !wcscmp(Case->First.Buffer, L"abc\r\n"),
       "Generated Ctrl+C: the read returned %lu characters \"%S\"\n", Case->First.Count, Case->First.Buffer);
    CheckNextLine("Generated Ctrl+C", Case);
}

static void CheckKeyboard(const CTRLC_CASE *Case)
{
    TraceCase("Keyboard Ctrl+C", Case);
    trace("Keyboard Ctrl+C: console foreground %d, %u inputs sent\n", Case->Foreground, Case->Sent);
    if (Case->Sent != 4 || (!Case->Foreground && !Case->HandlerCalled))
    {
        skip("Keyboard Ctrl+C: the console window has no keyboard focus\n");
        return;
    }
    ok(Case->HandlerCalled, "Keyboard Ctrl+C: the handler was not called\n");
    ok(Case->FirstEndedByCtrlC, "Keyboard Ctrl+C: the pending read did not end\n");
    ok(Case->First.Result, "Keyboard Ctrl+C: the read failed with error %lu\n", Case->First.Error);
    ok(Case->First.Count == 0, "Keyboard Ctrl+C: the read returned %lu characters \"%S\"\n",
       Case->First.Count, Case->First.Buffer);
    ok(Case->First.Error == ERROR_OPERATION_ABORTED, "Keyboard Ctrl+C: the read set error %lu\n", Case->First.Error);
    CheckNextLine("Keyboard Ctrl+C", Case);
}

START_TEST(ConsoleCtrlCRead)
{
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 96], SharedName[64];
    DWORD ExitCode = 0xffffffff;
    CTRLC_SHARED *Shared;
    HANDLE Mapping;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "child"))
    {
        WCHAR Name[64];

        MultiByteToWideChar(CP_ACP, 0, Arguments[3], -1, Name, ARRAYSIZE(Name));
        ExitProcess(RunChildTest(Name));
    }

    StringCchPrintfW(SharedName, ARRAYSIZE(SharedName), SHARED_NAME L"%lu", GetCurrentProcessId());
    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), SharedName);
    ok(Mapping != NULL, "CreateFileMappingW failed with error %lu\n", GetLastError());
    if (!Mapping)
        return;
    Shared = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared));
    ok(Shared != NULL, "MapViewOfFile failed with error %lu\n", GetLastError());
    if (!Shared)
    {
        CloseHandle(Mapping);
        return;
    }

    GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleCtrlCRead child %s", Application, SharedName);
    StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    StartupInfo.wShowWindow = SW_SHOWNORMAL;
    if (CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL,
                       &StartupInfo, &ProcessInfo))
    {
        ok(WaitForSingleObject(ProcessInfo.hProcess, 20000) == WAIT_OBJECT_0, "The child did not exit\n");
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    else
    {
        ok(0, "CreateProcessW failed with error %lu\n", GetLastError());
    }

    ok(ExitCode == 0, "The child exited with %lu\n", ExitCode);
    if (ExitCode == 0)
    {
        ok(Shared->Ready, "The child did not set up its console\n");
        CheckWritten(&Shared->Written);
        CheckGenerated(&Shared->Generated);
        CheckKeyboard(&Shared->Keyboard);
    }

    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
}
