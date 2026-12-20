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
    HANDLE Stop;
    LONG Expired;
    BOOL Terminated;
} TOOL_WATCH, *PTOOL_WATCH;

static VOID CALLBACK
StopQuietTool(PVOID Context, BOOLEAN TimedOut)
{
    PTOOL_WATCH Watch = Context;

    if (!TimedOut)
        return;
    InterlockedExchange(&Watch->Expired, TRUE);
    Watch->Terminated = TerminateProcess(Watch->Process, MAXDWORD);
    SetEvent(Watch->Stop);
}

static BOOL
CreateOutputPipe(PHANDLE Read, PHANDLE Write)
{
    static LONG Instance;
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    WCHAR Name[64];

    _snwprintf(Name, ARRAYSIZE(Name), L"\\\\.\\pipe\\cmdutils_apitest_%lx_%lx", GetCurrentProcessId(),
               (ULONG)InterlockedIncrement(&Instance));
    Name[ARRAYSIZE(Name) - 1] = 0;
    *Read = CreateNamedPipeW(Name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                             PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 0, 4096, 0, NULL);
    if (*Read == INVALID_HANDLE_VALUE)
        return FALSE;
    *Write = CreateFileW(Name, GENERIC_WRITE, 0, &Security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (*Write == INVALID_HANDLE_VALUE)
    {
        CloseHandle(*Read);
        return FALSE;
    }
    return TRUE;
}

/* Reads one chunk; FALSE at the end of the output or once the watchdog has stopped the tool */
static BOOL
ReadOutputChunk(HANDLE Read, HANDLE Stop, PSTR Buffer, DWORD Size, PDWORD Count)
{
    OVERLAPPED Overlapped = { 0 };
    HANDLE Handles[2];
    BOOL Done;

    *Count = 0;
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Overlapped.hEvent)
        return FALSE;
    Done = ReadFile(Read, Buffer, Size, NULL, &Overlapped);
    if (!Done && GetLastError() == ERROR_IO_PENDING)
    {
        Handles[0] = Overlapped.hEvent;
        Handles[1] = Stop;
        if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
            CancelIoEx(Read, &Overlapped);
        Done = GetOverlappedResult(Read, &Overlapped, Count, TRUE);
    }
    else if (Done)
    {
        Done = GetOverlappedResult(Read, &Overlapped, Count, FALSE);
    }
    CloseHandle(Overlapped.hEvent);
    return Done && *Count != 0;
}

/* Standard output goes through a pipe; a tool still writing once the output buffer is full, or still running after TOOL_BOUND_MS, is stopped and FALSE returned */
BOOL
RunToolBounded(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, BOOL InputPipe, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE In = INVALID_HANDLE_VALUE, Feed, Read, Write, Error, Wait = NULL, Handles[2];
    DWORD Length = 0, Count, Written, Size = Input ? (DWORD)strlen(Input) : 0;
    BOOL Started, Stopped = FALSE, Terminated = FALSE, Exited;
    TOOL_WATCH Watch = { NULL, NULL, FALSE, FALSE };

    *Result = MAXDWORD;
    Output[0] = 0;
    Errors[0] = 0;
    OutputLength = 0;
    Watch.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Watch.Stop)
    {
        ok(0, "CreateEventW failed: %lu\n", GetLastError());
        return FALSE;
    }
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
    {
        ok(0, "Cannot create the input of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(Watch.Stop);
        return FALSE;
    }
    Error = CreateStream(NULL);
    if (Error == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the error stream of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(In);
        CloseHandle(Watch.Stop);
        return FALSE;
    }
    if (!CreateOutputPipe(&Read, &Write))
    {
        ok(0, "Cannot create the output pipe of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(Error);
        CloseHandle(In);
        CloseHandle(Watch.Stop);
        return FALSE;
    }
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
            Terminated = TerminateProcess(Process.hProcess, MAXDWORD);
            Stopped = TRUE;
        }
    }
    while (Started && !Stopped && ReadOutputChunk(Read, Watch.Stop, Output + Length, sizeof(Output) - 1 - Length, &Count))
    {
        Length += Count;
        if (Length == sizeof(Output) - 1)
        {
            TerminateProcess(Process.hProcess, MAXDWORD);
            Stopped = TRUE;
        }
    }
    Output[Length] = 0;
    OutputLength = Length;
    if (Started)
    {
        Handles[0] = Process.hProcess;
        Handles[1] = Watch.Stop;
        if (Wait)
        {
            WaitForMultipleObjects(2, Handles, FALSE, INFINITE);
            UnregisterWaitEx(Wait, INVALID_HANDLE_VALUE);
            Terminated = Watch.Terminated;
        }
        Exited = WaitForSingleObject(Process.hProcess, Terminated ? INFINITE : 0) == WAIT_OBJECT_0;
        if (Exited)
        {
            *Result = FinishTool(&Process);
        }
        else
        {
            ok(0, "%ls %ls could not be stopped\n", Tool, Arguments);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
    }
    CloseHandle(Read);
    ReadStream(Error, Errors, sizeof(Errors));
    CloseHandle(Watch.Stop);
    return Started && !Stopped && !Watch.Expired;
}
