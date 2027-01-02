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
CreateStreamBytes(const VOID *Data, DWORD Size)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    WCHAR Temp[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Written;

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetTempFileNameW(Temp, L"cmd", 0, Path))
        return INVALID_HANDLE_VALUE;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File != INVALID_HANDLE_VALUE && Data)
    {
        WriteFile(File, Data, Size, &Written, NULL);
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
    }
    return File;
}

static HANDLE
CreateStream(PCSTR Text)
{
    return CreateStreamBytes(Text, Text ? (DWORD)strlen(Text) : 0);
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
    /* A tool named with its extension, such as more.com, is started as named; the others are .exe files. */
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\%ls%ls\" %ls", System, Tool, wcschr(Tool, L'.') ? L"" : L".exe",
               Arguments);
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

static DWORD
RunToolWithStdinFlags(PCWSTR Tool, PCWSTR Arguments, HANDLE Input, DWORD Flags)
{
    HANDLE Out = CreateStream(NULL), Error = CreateStream(NULL);
    PROCESS_INFORMATION Process;
    DWORD Result = MAXDWORD;

    if (StartTool(Tool, Arguments, Input, Out, Error, Flags, &Process))
        Result = FinishTool(&Process);
    OutputLength = ReadStream(Out, Output, sizeof(Output));
    ReadStream(Error, Errors, sizeof(Errors));
    return Result;
}

DWORD
RunToolWithStdin(PCWSTR Tool, PCWSTR Arguments, HANDLE Input)
{
    return RunToolWithStdinFlags(Tool, Arguments, Input, CREATE_NO_WINDOW);
}

DWORD
RunToolBytesWithFlags(PCWSTR Tool, const VOID *Input, DWORD Size, DWORD Flags)
{
    HANDLE In = CreateStreamBytes(Input, Size);
    DWORD Result;

    if (In == INVALID_HANDLE_VALUE)
        return MAXDWORD;
    Result = RunToolWithStdinFlags(Tool, L"", In, Flags);
    CloseHandle(In);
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

static BOOL
GetLongTempPath(PWSTR Long)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
    {
        ok(0, "Invalid temporary path length %lu\n", Length);
        return FALSE;
    }
    Length = GetLongPathNameW(Temp, Long, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
    {
        ok(0, "Invalid expanded path length %lu\n", Length);
        return FALSE;
    }
    return TRUE;
}

BOOL
CreateTestFolderWithPrefix(PWSTR Folder, PCWSTR Prefix)
{
    WCHAR Long[MAX_PATH];
    int Written;
    BOOL Created;

    if (!GetLongTempPath(Long))
        return FALSE;
    Written = _snwprintf(Folder, MAX_PATH, L"%ls%ls%lu", Long, Prefix, GetCurrentProcessId());
    if (Written < 0 || Written >= MAX_PATH)
    {
        ok(0, "Test folder path is too long\n");
        return FALSE;
    }

    /* Only the caller that created the directory may populate and remove it. */
    Created = CreateDirectoryW(Folder, NULL);
    ok(Created, "cannot create '%ls': %lu\n", Folder, GetLastError());
    return Created;
}

BOOL
CreateShortTestFolder(PWSTR Folder)
{
    WCHAR Long[MAX_PATH];
    int Written;
    BOOL Created;

    if (!GetLongTempPath(Long))
        return FALSE;
    if (Long[1] != L':' || Long[2] != L'\\')
    {
        ok(0, "Temporary path '%ls' has no volume root\n", Long);
        return FALSE;
    }
    Written = _snwprintf(Folder, MAX_PATH, L"%lc%lc\\t%lu", Long[0], Long[1], GetCurrentProcessId());
    if (Written < 0 || Written >= MAX_PATH)
    {
        ok(0, "Short test folder path is too long\n");
        return FALSE;
    }

    Created = CreateDirectoryW(Folder, NULL);
    ok(Created, "cannot create '%ls': %lu\n", Folder, GetLastError());
    return Created;
}

BOOL
CreateTestFolder(PWSTR Folder)
{
    return CreateTestFolderWithPrefix(Folder, L"cmdutils");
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

BOOL
TryEnterTestFolder(PCWSTR Folder)
{
    GetCurrentDirectoryW(ARRAYSIZE(Previous), Previous);
    return SetCurrentDirectoryW(Folder) != FALSE;
}

BOOL
EnterTestFolder(PCWSTR Folder)
{
    BOOL Entered = TryEnterTestFolder(Folder);

    ok(Entered, "cannot enter '%ls': %lu\n", Folder, GetLastError());
    return Entered;
}

VOID
LeaveTestFolder(VOID)
{
    SetCurrentDirectoryW(Previous);
}

#define TOOL_BOUND_MS 4000

/* Capture the direct child's output without waiting for descendants to close inherited writers. */
static BOOL
RunToolBoundedOn(PCWSTR Tool, PCWSTR Arguments, HANDLE In, DWORD Flags, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write, Error;
    DWORD Wait, Length, Available;
    BOOL Started, Success = FALSE;

    Error = CreateStream(NULL);
    if (Error == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the error stream of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(In);
        return FALSE;
    }
    if (!CreatePipe(&Read, &Write, &Security, sizeof(Output)))
    {
        ok(0, "Cannot create the output pipe of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(Error);
        CloseHandle(In);
        return FALSE;
    }
    Started = SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0) &&
              StartTool(Tool, Arguments, In, Write, Error, Flags, &Process);
    CloseHandle(Write);
    CloseHandle(In);
    if (Started)
    {
        Wait = WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS);
        if (Wait == WAIT_OBJECT_0)
        {
            if (PeekNamedPipe(Read, Output, sizeof(Output) - 1, &Length, &Available, NULL))
            {
                Output[Length] = 0;
                OutputLength = Length;
                Success = Length && Length == Available && Length < sizeof(Output) - 1;
            }
            else
            {
                Success = GetLastError() == ERROR_BROKEN_PIPE;
            }
            if (Success)
                Success = GetExitCodeProcess(Process.hProcess, Result);
            ReadStream(Error, Errors, sizeof(Errors));
            Error = INVALID_HANDLE_VALUE;
        }
        else
        {
            ok(0, "%ls %ls wait returned %lu\n", Tool, Arguments, Wait);
            if (PeekNamedPipe(Read, Output, sizeof(Output) - 1, &Length, &Available, NULL))
            {
                Output[Length] = 0;
                OutputLength = Length;
            }
            if (!TerminateProcess(Process.hProcess, MAXDWORD))
                ok(0, "TerminateProcess failed: %lu\n", GetLastError());
            else if (WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS) != WAIT_OBJECT_0)
                ok(0, "%ls %ls did not terminate\n", Tool, Arguments);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Read);
    if (Error != INVALID_HANDLE_VALUE)
        CloseHandle(Error);
    return Success;
}

BOOL
RunToolBounded(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, BOOL InputPipe, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    HANDLE In, Feed;
    DWORD Written;
    BOOL Sent;

    *Result = MAXDWORD;
    Output[0] = 0;
    Errors[0] = 0;
    OutputLength = 0;
    if (InputPipe)
    {
        size_t Size = Input ? strlen(Input) : 0;

        /* Only the tested REG prompt replies may be queued before the reader starts. */
        if (Size > sizeof("x\r\ny\r\n") - 1)
        {
            ok(FALSE, "Pipe input exceeds the longest REG prompt reply\n");
            return FALSE;
        }
        if (!CreatePipe(&In, &Feed, &Security, 0))
            return FALSE;
        Sent = !Size || (WriteFile(Feed, Input, (DWORD)Size, &Written, NULL) && Written == Size);
        ok(Sent, "Cannot write input for %ls %ls: %lu\n", Tool, Arguments, GetLastError());
        CloseHandle(Feed);
        if (!Sent)
        {
            CloseHandle(In);
            return FALSE;
        }
    }
    else
    {
        In = CreateStream(Input);
        if (In == INVALID_HANDLE_VALUE)
        {
            ok(0, "Cannot create the input of %ls: %lu\n", Tool, GetLastError());
            return FALSE;
        }
    }

    return RunToolBoundedOn(Tool, Arguments, In, CREATE_NO_WINDOW, Result);
}

BOOL
RunToolBoundedKeys(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, PCWSTR Keys, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    HANDLE Console, In;
    BOOL Success;

    *Result = MAXDWORD;
    Output[0] = 0;
    Errors[0] = 0;
    OutputLength = 0;
    Console = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security,
                          OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot open the console input for %ls: %lu\n", Tool, GetLastError());
        return FALSE;
    }
    In = CreateStream(Input);
    if (In == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the input of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(Console);
        return FALSE;
    }
    FlushConsoleInputBuffer(Console);
    TypeKeys(Console, Keys);
    Success = RunToolBoundedOn(Tool, Arguments, In, 0, Result);
    FlushConsoleInputBuffer(Console);
    CloseHandle(Console);
    return Success;
}

BOOL
RunToolBoundedScreen(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, PCWSTR Keys, HANDLE Screen, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE Console, In, Error;
    BOOL Started, Success = FALSE;

    *Result = MAXDWORD;
    Errors[0] = 0;
    Console = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security,
                          OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot open the console input for %ls: %lu\n", Tool, GetLastError());
        return FALSE;
    }
    In = CreateStream(Input);
    Error = CreateStream(NULL);
    if (In == INVALID_HANDLE_VALUE || Error == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the streams of %ls: %lu\n", Tool, GetLastError());
        if (In != INVALID_HANDLE_VALUE)
            CloseHandle(In);
        if (Error != INVALID_HANDLE_VALUE)
            CloseHandle(Error);
        CloseHandle(Console);
        return FALSE;
    }
    FlushConsoleInputBuffer(Console);
    TypeKeys(Console, Keys);
    Started = StartTool(Tool, Arguments, In, Screen, Error, 0, &Process);
    CloseHandle(In);
    if (Started)
    {
        if (WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS) == WAIT_OBJECT_0)
        {
            Success = GetExitCodeProcess(Process.hProcess, Result);
        }
        else
        {
            ok(0, "%ls %ls did not end on the console\n", Tool, Arguments);
            if (!TerminateProcess(Process.hProcess, MAXDWORD))
                ok(0, "TerminateProcess failed: %lu\n", GetLastError());
            else if (WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS) != WAIT_OBJECT_0)
                ok(0, "%ls %ls did not terminate\n", Tool, Arguments);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    ReadStream(Error, Errors, sizeof(Errors));
    FlushConsoleInputBuffer(Console);
    CloseHandle(Console);
    return Success;
}

BOOL
RunToolBoundedBytes(PCWSTR Tool, PCWSTR Arguments, const VOID *Input, DWORD Size, PDWORD Result)
{
    HANDLE In;

    *Result = MAXDWORD;
    Output[0] = 0;
    Errors[0] = 0;
    OutputLength = 0;
    In = CreateStreamBytes(Input, Size);
    if (In == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the input of %ls: %lu\n", Tool, GetLastError());
        return FALSE;
    }
    return RunToolBoundedOn(Tool, Arguments, In, CREATE_NO_WINDOW, Result);
}

/* Every write to standard output fails: the reader of its pipe is closed before the tool starts. */
static BOOL
CaptureStream(HANDLE File, PSTR Text, DWORD Size)
{
    DWORD Length = 0;
    BOOL Read;

    Read = SetFilePointer(File, 0, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
           ReadFile(File, Text, Size - 1, &Length, NULL);
    Text[Read ? Length : 0] = 0;
    CloseHandle(File);
    return Read;
}

BOOL
RunToolClosedOutput(PCWSTR Tool, PCWSTR Arguments, PDWORD Result)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    HANDLE In, Error, Read, Write;
    DWORD Wait;
    BOOL Success = FALSE, Captured;

    *Result = MAXDWORD;
    Errors[0] = 0;
    In = CreateStream(NULL);
    if (In == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the input of %ls: %lu\n", Tool, GetLastError());
        return FALSE;
    }
    Error = CreateStream(NULL);
    if (Error == INVALID_HANDLE_VALUE)
    {
        ok(0, "Cannot create the error stream of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(In);
        return FALSE;
    }
    if (!CreatePipe(&Read, &Write, &Security, 0))
    {
        ok(0, "Cannot create the output pipe of %ls: %lu\n", Tool, GetLastError());
        CloseHandle(Error);
        CloseHandle(In);
        return FALSE;
    }
    CloseHandle(Read);
    if (StartTool(Tool, Arguments, In, Write, Error, CREATE_NO_WINDOW, &Process))
    {
        Wait = WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS);
        if (Wait == WAIT_OBJECT_0)
        {
            Success = GetExitCodeProcess(Process.hProcess, Result);
        }
        else
        {
            ok(0, "%ls %ls wait returned %lu\n", Tool, Arguments, Wait);
            if (!TerminateProcess(Process.hProcess, MAXDWORD))
                ok(0, "TerminateProcess failed: %lu\n", GetLastError());
            else if (WaitForSingleObject(Process.hProcess, TOOL_BOUND_MS) != WAIT_OBJECT_0)
                ok(0, "%ls %ls did not terminate\n", Tool, Arguments);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else
    {
        ok(0, "Cannot start %ls: %lu\n", Tool, GetLastError());
    }
    CloseHandle(Write);
    CloseHandle(In);
    Captured = CaptureStream(Error, Errors, sizeof(Errors));
    ok(Captured, "Cannot read the error stream of %ls %ls: %lu\n", Tool, Arguments, GetLastError());
    return Success && Captured;
}

VOID
CheckClosedOutput(PCWSTR Tool, const CLOSED_OUTPUT_TEST *Tests, ULONG Count)
{
    CHAR Shown[ARRAYSIZE(Errors) * 2];
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        DWORD Result;
        size_t From, To = 0;
        BOOL Ended;

        Ended = RunToolClosedOutput(Tool, Tests[Index].Arguments, &Result);
        ok(Ended, "closed %lu: %ls %ls did not end\n", Index, Tool, Tests[Index].Arguments);
        if (!Ended)
            continue;
        ok(Result == Tests[Index].Result, "closed %lu: %ls %ls returned %lu\n", Index, Tool, Tests[Index].Arguments,
           Result);
        if (!IsEnglish())
            continue;
        for (From = 0; Errors[From] && To + 3 < sizeof(Shown); ++From)
        {
            if (Errors[From] == '\r' || Errors[From] == '\n')
            {
                Shown[To++] = '\\';
                Shown[To++] = Errors[From] == '\r' ? 'r' : 'n';
            }
            else
            {
                Shown[To++] = Errors[From];
            }
        }
        Shown[To] = 0;
        ok(!strcmp(Errors, Tests[Index].Errors), "closed %lu: %ls %ls reported '%s'\n", Index, Tool,
           Tests[Index].Arguments, Shown);
    }
}

VOID
CheckRedirectedInput(PCWSTR Tool, const REDIRECT_TEST *Tests, ULONG Count)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    ULONG Index;
    DWORD Written, Result;
    HANDLE Read, Write;

    for (Index = 0; Index < Count; ++Index)
    {
        const REDIRECT_TEST *Test = &Tests[Index];

        if (!CreatePipe(&Read, &Write, &Security, Test->Size))
        {
            ok(FALSE, "Cannot create pipe for %ls: %lu\n", Tool, GetLastError());
            return;
        }
        if (Test->Size && (!WriteFile(Write, Test->Input, Test->Size, &Written, NULL) || Written != Test->Size))
        {
            ok(FALSE, "Cannot write pipe for %ls: %lu\n", Tool, GetLastError());
            CloseHandle(Write);
            CloseHandle(Read);
            return;
        }
        CloseHandle(Write);
        Result = RunToolWithStdin(Tool, Test->Arguments, Read);
        CloseHandle(Read);
        ok(Result == Test->PipeResult, "%lu: %ls pipe returned %lu, expected %lu\n", Index, Tool, Result, Test->PipeResult);
        if (Test->PipeErrors && !IsEnglish())
            ok(Errors[0], "%lu: %ls pipe did not report an error\n", Index, Tool);
        else
            ok(!strcmp(Errors, Test->PipeErrors ? Test->PipeErrors : ""), "%lu: %ls pipe reported '%s'\n", Index, Tool, Errors);
        ok(OutputLength == strlen(Test->PipeOutput) && !memcmp(Output, Test->PipeOutput, OutputLength),
           "%lu: %ls pipe wrote %lu bytes '%s', expected '%s'\n", Index, Tool, OutputLength, Output, Test->PipeOutput);

        Read = CreateStreamBytes(Test->Input, Test->Size);
        if (Read == INVALID_HANDLE_VALUE)
        {
            ok(FALSE, "Cannot create file for %ls: %lu\n", Tool, GetLastError());
            return;
        }
        Result = RunToolWithStdin(Tool, Test->Arguments, Read);
        CloseHandle(Read);
        ok(Result == Test->FileResult, "%lu: %ls file returned %lu, expected %lu\n", Index, Tool, Result, Test->FileResult);
        ok(!Errors[0], "%lu: %ls file reported '%s'\n", Index, Tool, Errors);
        ok(OutputLength == strlen(Test->FileOutput) && !memcmp(Output, Test->FileOutput, OutputLength),
           "%lu: %ls file wrote %lu bytes '%s', expected '%s'\n", Index, Tool, OutputLength, Output, Test->FileOutput);
    }
}
