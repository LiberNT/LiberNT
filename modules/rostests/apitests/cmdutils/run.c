/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run a command line tool and compare what it wrote
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

CHAR Output[64 * 1024];
DWORD OutputLength;
CHAR Errors[16 * 1024];

static WCHAR Previous[MAX_PATH];

BOOL
IsEnglish(VOID)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
}

static HANDLE
CreateStream(PCSTR Text)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    WCHAR Temp[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetTempFileNameW(Temp, L"cmd", 0, Path))
        return INVALID_HANDLE_VALUE;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File != INVALID_HANDLE_VALUE && Text)
    {
        WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
    }
    return File;
}

static DWORD
ReadStream(HANDLE File, PSTR Text, DWORD Size)
{
    DWORD Length = 0;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    if (!ReadFile(File, Text, Size - 1, &Length, NULL))
        Length = 0;
    Text[Length] = 0;
    CloseHandle(File);
    return Length;
}

static BOOL
StartTool(PCWSTR Tool, PCWSTR Arguments, HANDLE Input, HANDLE Out, HANDLE Error, DWORD Flags, PPROCESS_INFORMATION Process)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR System[MAX_PATH], Command[4096];

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\%ls.exe\" %ls", System, Tool, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Input;
    Startup.hStdOutput = Out;
    Startup.hStdError = Error;
    return CreateProcessW(NULL, Command, NULL, NULL, TRUE, Flags, NULL, NULL, &Startup, Process);
}

static DWORD
FinishTool(PPROCESS_INFORMATION Process)
{
    DWORD Result = MAXDWORD;

    WaitForSingleObject(Process->hProcess, INFINITE);
    GetExitCodeProcess(Process->hProcess, &Result);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
    return Result;
}

DWORD
RunToolWithStdin(PCWSTR Tool, PCWSTR Arguments, HANDLE Input)
{
    HANDLE Out = CreateStream(NULL), Error = CreateStream(NULL);
    PROCESS_INFORMATION Process;
    DWORD Result = MAXDWORD;

    if (StartTool(Tool, Arguments, Input, Out, Error, CREATE_NO_WINDOW, &Process))
        Result = FinishTool(&Process);
    OutputLength = ReadStream(Out, Output, sizeof(Output));
    ReadStream(Error, Errors, sizeof(Errors));
    return Result;
}

DWORD
RunTool(PCWSTR Tool, PCWSTR Arguments, PCSTR Input)
{
    HANDLE In = CreateStream(Input);
    DWORD Result = RunToolWithStdin(Tool, Arguments, In);

    CloseHandle(In);
    return Result;
}

static VOID
TypeKeys(HANDLE Console, PCWSTR Keys)
{
    INPUT_RECORD Record = { KEY_EVENT };
    DWORD Written;

    for (; *Keys; ++Keys)
    {
        Record.Event.KeyEvent.bKeyDown = TRUE;
        Record.Event.KeyEvent.wRepeatCount = 1;
        Record.Event.KeyEvent.wVirtualKeyCode = LOBYTE(VkKeyScanW(*Keys));
        Record.Event.KeyEvent.wVirtualScanCode = (WORD)MapVirtualKeyW(Record.Event.KeyEvent.wVirtualKeyCode, MAPVK_VK_TO_VSC);
        Record.Event.KeyEvent.uChar.UnicodeChar = *Keys;
        ok(WriteConsoleInputW(Console, &Record, 1, &Written) && Written == 1, "got %lu\n", GetLastError());
        Record.Event.KeyEvent.bKeyDown = FALSE;
        ok(WriteConsoleInputW(Console, &Record, 1, &Written) && Written == 1, "got %lu\n", GetLastError());
    }
}

/* The keys are typed once the tool has written its prompt, which ends with PromptEnd */
BOOL
RunToolWithKeysAfter(PCWSTR Tool, PCWSTR Arguments, PCWSTR EarlyKeys, CHAR PromptEnd, PCWSTR Keys, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE Console, Read, Write, Error;
    DWORD Length = 0, Count;
    BOOL Started;

    *Result = MAXDWORD;
    Output[0] = 0;
    Console = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security, OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
        return FALSE;
    ok(CreatePipe(&Read, &Write, &Security, 0), "got %lu\n", GetLastError());
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Error = CreateStream(NULL);
    FlushConsoleInputBuffer(Console);
    TypeKeys(Console, EarlyKeys);
    Started = StartTool(Tool, Arguments, Console, Write, Error, 0, &Process);
    CloseHandle(Write);
    while (Started && Length < sizeof(Output) - 1 && ReadFile(Read, Output + Length, 1, &Count, NULL) && Count)
    {
        if (Output[Length++] == PromptEnd)
        {
            TypeKeys(Console, Keys);
            Keys = L"";
        }
    }
    Output[Length] = 0;
    if (Started)
        *Result = FinishTool(&Process);
    FlushConsoleInputBuffer(Console);
    CloseHandle(Console);
    CloseHandle(Read);
    ReadStream(Error, Errors, sizeof(Errors));
    return TRUE;
}

BOOL
RunToolWithKeys(PCWSTR Tool, PCWSTR Arguments, PCWSTR EarlyKeys, PCWSTR Keys, PDWORD Result)
{
    return RunToolWithKeysAfter(Tool, Arguments, EarlyKeys, '?', Keys, Result);
}

VOID
CheckTool(PCWSTR Tool, const TOOL_TEST *Tests, ULONG Count)
{
    DWORD Result;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        Result = RunTool(Tool, Tests[Index].Arguments, NULL);
        ok(Result == Tests[Index].Result, "%ls %ls returned %ld\n", Tool, Tests[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        ok(!strcmp(Output, Tests[Index].Output), "%ls %ls wrote '%s'\n", Tool, Tests[Index].Arguments, Output);
        ok(!strcmp(Errors, Tests[Index].Errors), "%ls %ls reported '%s'\n", Tool, Tests[Index].Arguments, Errors);
    }
}

BOOL
CreateTestFolder(PWSTR Folder)
{
    WCHAR Temp[MAX_PATH], Long[MAX_PATH];

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetLongPathNameW(Temp, Long, ARRAYSIZE(Long)))
        return FALSE;
    _snwprintf(Folder, MAX_PATH, L"%lscmdutils%lu", Long, GetCurrentProcessId());
    ok(CreateDirectoryW(Folder, NULL), "cannot create '%ls': %lu\n", Folder, GetLastError());
    return GetFileAttributesW(Folder) != INVALID_FILE_ATTRIBUTES;
}

VOID
CreateTestFile(PCWSTR Folder, PCWSTR Name, PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    DWORD Written;
    HANDLE File;

    _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Name);
    if (!Text)
    {
        ok(CreateDirectoryW(Path, NULL), "cannot create '%ls': %lu\n", Path, GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot create '%ls': %lu\n", Path, GetLastError());
    WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
}

VOID
DeleteTestFolder(PCWSTR Folder)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\*", Folder);
    Find = FindFirstFileW(Path, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Data.cFileName);
            SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                RemoveDirectoryW(Path);
            else if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                DeleteTestFolder(Path);
            else
                DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    ok(RemoveDirectoryW(Folder), "cannot delete '%ls': %lu\n", Folder, GetLastError());
}

VOID
EnterTestFolder(PCWSTR Folder)
{
    GetCurrentDirectoryW(ARRAYSIZE(Previous), Previous);
    ok(SetCurrentDirectoryW(Folder), "cannot enter '%ls': %lu\n", Folder, GetLastError());
}

VOID
LeaveTestFolder(VOID)
{
    SetCurrentDirectoryW(Previous);
}

#define TOOL_BOUND_MS 4000

typedef struct _TOOL_WATCH
{
    HANDLE Process;
    LONG Expired;
} TOOL_WATCH, *PTOOL_WATCH;

static VOID CALLBACK
StopQuietTool(PVOID Context, BOOLEAN TimedOut)
{
    PTOOL_WATCH Watch = Context;

    if (TimedOut && TerminateProcess(Watch->Process, MAXDWORD))
        InterlockedExchange(&Watch->Expired, TRUE);
}

/* Standard output goes through a pipe; a tool still writing once the output buffer is full, or still running after TOOL_BOUND_MS, is stopped and FALSE returned */
BOOL
RunToolBounded(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, BOOL InputPipe, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE In = INVALID_HANDLE_VALUE, Feed, Read, Write, Error, Wait = NULL;
    DWORD Length = 0, Count, Written, Size = Input ? (DWORD)strlen(Input) : 0;
    BOOL Started, Stopped = FALSE;
    TOOL_WATCH Watch = { NULL, FALSE };

    *Result = MAXDWORD;
    Output[0] = 0;
    Errors[0] = 0;
    OutputLength = 0;
    if (!InputPipe)
    {
        In = CreateStream(Input);
    }
    else if (CreatePipe(&In, &Feed, &Security, 0))
    {
        SetHandleInformation(Feed, HANDLE_FLAG_INHERIT, 0);
        ok(!Size || (WriteFile(Feed, Input, Size, &Written, NULL) && Written == Size), "got %lu\n", GetLastError());
        CloseHandle(Feed);
    }
    if (In == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!CreatePipe(&Read, &Write, &Security, 0))
    {
        CloseHandle(In);
        return FALSE;
    }
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Error = CreateStream(NULL);
    Started = StartTool(Tool, Arguments, In, Write, Error, CREATE_NO_WINDOW, &Process);
    CloseHandle(Write);
    CloseHandle(In);
    if (Started)
    {
        Watch.Process = Process.hProcess;
        if (!RegisterWaitForSingleObject(&Wait, Process.hProcess, StopQuietTool, &Watch, TOOL_BOUND_MS, WT_EXECUTEONLYONCE))
        {
            ok(0, "RegisterWaitForSingleObject failed: %lu\n", GetLastError());
            Wait = NULL;
            Stopped = TerminateProcess(Process.hProcess, MAXDWORD);
        }
    }
    while (Started && !Stopped && ReadFile(Read, Output + Length, sizeof(Output) - 1 - Length, &Count, NULL) && Count)
    {
        Length += Count;
        if (Length == sizeof(Output) - 1)
        {
            Stopped = TerminateProcess(Process.hProcess, MAXDWORD);
            break;
        }
    }
    Output[Length] = 0;
    OutputLength = Length;
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        if (Wait)
            UnregisterWaitEx(Wait, INVALID_HANDLE_VALUE);
        *Result = FinishTool(&Process);
    }
    CloseHandle(Read);
    ReadStream(Error, Errors, sizeof(Errors));
    return Started && !Stopped && !Watch.Expired;
}
