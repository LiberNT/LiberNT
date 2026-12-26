/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the Claude Code executable named by APPSMOKE_CLAUDE without an account and in a pseudo console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appsmoke.h"
#include <wincon.h>
#include <shellapi.h>

#define HANG_GUARD_MS 120000
#define OUTPUT_LIMIT (4 * 1024 * 1024)

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef void (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

typedef enum
{
    ScreenText,
    ScreenEscape,
    ScreenIntermediate,
    ScreenControl,
    ScreenString,
    ScreenStringEscape
} SCREEN_STATE;

typedef enum
{
    OutputData,
    OutputEnded,
    OutputObject,
    OutputTimeout
} OUTPUT_RESULT;

typedef struct
{
    HANDLE Pipe;
    HANDLE Writer;
    OVERLAPPED Read;
    BOOL Pending;
    BOOL Ended;
    DWORD Count;
    ULONGLONG Total;
    BYTE Buffer[4096];
} OUTPUT;

typedef struct
{
    HANDLE Job;
    HANDLE Port;
    PROCESS_INFORMATION Process;
} JOB;

typedef struct
{
    SCREEN_STATE State;
    DWORD Length;
    char Text[65536];
} SCREEN;

typedef struct
{
    PCLOSE_PSEUDO_CONSOLE Close;
    HPCON Console;
} CONSOLE_CLOSE;

typedef enum
{
    ValueInherited,
    ValueDirectory,
    ValueOne
} VALUE_SOURCE;

static SCREEN Screen;
static OUTPUT Output;
static CONSOLE_CLOSE ConsoleClose;
static WCHAR Environment[65536];

static BOOL BuildEnvironment(const WCHAR *Directory)
{
    static const struct
    {
        const WCHAR *Name;
        VALUE_SOURCE Source;
    } Variables[] =
    {
        { L"APPDATA", ValueDirectory },
        { L"CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC", ValueOne },
        { L"CLAUDE_CODE_GIT_BASH_PATH", ValueInherited },
        { L"CLAUDE_CONFIG_DIR", ValueDirectory },
        { L"ComSpec", ValueInherited },
        { L"DISABLE_AUTOUPDATER", ValueOne },
        { L"HOME", ValueDirectory },
        { L"LOCALAPPDATA", ValueDirectory },
        { L"NUMBER_OF_PROCESSORS", ValueInherited },
        { L"OS", ValueInherited },
        { L"Path", ValueInherited },
        { L"PATHEXT", ValueInherited },
        { L"PROCESSOR_ARCHITECTURE", ValueInherited },
        { L"ProgramData", ValueInherited },
        { L"ProgramFiles", ValueInherited },
        { L"ProgramFiles(x86)", ValueInherited },
        { L"SystemDrive", ValueInherited },
        { L"SystemRoot", ValueInherited },
        { L"TEMP", ValueDirectory },
        { L"TMP", ValueDirectory },
        { L"USERPROFILE", ValueDirectory },
        { L"windir", ValueInherited },
    };
    DWORD Used = 0, Left, Name, Length;
    const WCHAR *Value;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
    {
        Left = ARRAYSIZE(Environment) - 1 - Used;
        Name = lstrlenW(Variables[Index].Name) + 1;
        if (Name >= Left)
            return FALSE;
        if (Variables[Index].Source == ValueInherited)
        {
            SetLastError(ERROR_SUCCESS);
            Length = GetEnvironmentVariableW(Variables[Index].Name, Environment + Used + Name, Left - Name);
            if (!Length && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
                continue;
            if ((!Length && GetLastError() != ERROR_SUCCESS) || Length >= Left - Name)
                return FALSE;
        }
        else
        {
            Value = Variables[Index].Source == ValueDirectory ? Directory : L"1";
            Length = lstrlenW(Value);
            if (Length >= Left - Name)
                return FALSE;
            memcpy(Environment + Used + Name, Value, (Length + 1) * sizeof(WCHAR));
        }
        memcpy(Environment + Used, Variables[Index].Name, (Name - 1) * sizeof(WCHAR));
        Environment[Used + Name - 1] = L'=';
        Used += Name + Length + 1;
    }
    Environment[Used] = 0;
    return TRUE;
}

static DWORD TimeLeft(ULONGLONG Deadline)
{
    ULONGLONG Now = GetTickCount64();

    return Now < Deadline ? (DWORD)(Deadline - Now) : 0;
}

static BOOL OpenOutput(BOOL Inherit)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, Inherit };
    WCHAR Name[64];

    memset(&Output, 0, sizeof(Output));
    _snwprintf(Name, ARRAYSIZE(Name) - 1, L"\\\\.\\pipe\\apsmkcc%lu", GetCurrentProcessId());
    Name[ARRAYSIZE(Name) - 1] = 0;
    Output.Writer = INVALID_HANDLE_VALUE;
    Output.Pipe = CreateNamedPipeW(Name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                   PIPE_TYPE_BYTE | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 65536, 0, NULL);
    if (Output.Pipe != INVALID_HANDLE_VALUE)
        Output.Writer = CreateFileW(Name, GENERIC_WRITE, 0, &Security, OPEN_EXISTING, 0, NULL);
    if (Output.Writer != INVALID_HANDLE_VALUE)
        Output.Read.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Output.Read.hEvent != NULL, "Creating the output pipe failed with %lu\n", GetLastError());
    return Output.Read.hEvent != NULL;
}

static void CloseWriter(void)
{
    if (Output.Writer != INVALID_HANDLE_VALUE)
        CloseHandle(Output.Writer);
    Output.Writer = INVALID_HANDLE_VALUE;
}

static void CloseOutput(void)
{
    DWORD Count;

    CloseWriter();
    if (Output.Pending)
    {
        CancelIoEx(Output.Pipe, &Output.Read);
        GetOverlappedResult(Output.Pipe, &Output.Read, &Count, TRUE);
        Output.Pending = FALSE;
    }
    Output.Ended = TRUE;
    if (Output.Pipe != INVALID_HANDLE_VALUE)
        CloseHandle(Output.Pipe);
    Output.Pipe = INVALID_HANDLE_VALUE;
    if (Output.Read.hEvent)
        CloseHandle(Output.Read.hEvent);
    Output.Read.hEvent = NULL;
}

static OUTPUT_RESULT NextOutput(HANDLE Object, ULONGLONG Deadline)
{
    HANDLE Handles[2];
    DWORD Count = 0, Wait;

    if (!Output.Ended && !Output.Pending)
    {
        if (ReadFile(Output.Pipe, Output.Buffer, sizeof(Output.Buffer), NULL, &Output.Read) ||
            GetLastError() == ERROR_IO_PENDING)
            Output.Pending = TRUE;
        else
            Output.Ended = TRUE;
    }
    if (Output.Pending)
        Handles[Count++] = Output.Read.hEvent;
    if (Object)
        Handles[Count++] = Object;
    if (!Count)
        return OutputEnded;

    Wait = TimeLeft(Deadline) ? WaitForMultipleObjects(Count, Handles, FALSE, TimeLeft(Deadline)) : WAIT_TIMEOUT;
    if (Wait >= WAIT_OBJECT_0 + Count)
        return OutputTimeout;
    if (!Output.Pending || Wait != WAIT_OBJECT_0)
        return OutputObject;

    Output.Pending = FALSE;
    if (!GetOverlappedResult(Output.Pipe, &Output.Read, &Output.Count, FALSE))
    {
        Output.Ended = TRUE;
        return OutputEnded;
    }
    Output.Total += Output.Count;
    return OutputData;
}

static BOOL StartInJob(WCHAR *Command, DWORD Flags, BOOL Inherit, const WCHAR *Directory, STARTUPINFOW *Startup,
                       JOB *Job)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT Association;

    memset(&Limits, 0, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    memset(Job, 0, sizeof(*Job));
    Job->Job = CreateJobObjectW(NULL, NULL);
    Job->Port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    Association.CompletionKey = Job;
    Association.CompletionPort = Job->Port;
    if (!Job->Job || !Job->Port ||
        !SetInformationJobObject(Job->Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) ||
        !SetInformationJobObject(Job->Job, JobObjectAssociateCompletionPortInformation, &Association,
                                 sizeof(Association)))
    {
        ok(FALSE, "Creating the job failed with %lu\n", GetLastError());
    }
    else if (!CreateProcessW(NULL, Command, NULL, NULL, Inherit,
                             Flags | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, Environment, Directory, Startup,
                             &Job->Process))
    {
        ok(FALSE, "%ls: CreateProcessW failed with %lu\n", Command, GetLastError());
    }
    else if (!AssignProcessToJobObject(Job->Job, Job->Process.hProcess) ||
             ResumeThread(Job->Process.hThread) == ~0u)
    {
        ok(FALSE, "%ls: starting in the job failed with %lu\n", Command, GetLastError());
        TerminateProcess(Job->Process.hProcess, 1);
        ok(WaitForSingleObject(Job->Process.hProcess, HANG_GUARD_MS) == WAIT_OBJECT_0, "The process did not end\n");
        CloseHandle(Job->Process.hThread);
        CloseHandle(Job->Process.hProcess);
    }
    else
    {
        return TRUE;
    }
    if (Job->Port)
        CloseHandle(Job->Port);
    if (Job->Job)
        CloseHandle(Job->Job);
    return FALSE;
}

static void EndJob(JOB *Job)
{
    ULONG_PTR Buffer[sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) / sizeof(ULONG_PTR) + 255];
    JOBOBJECT_BASIC_PROCESS_ID_LIST *List = (JOBOBJECT_BASIC_PROCESS_ID_LIST *)Buffer;
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION Accounting;
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;
    HANDLE Processes[256];
    DWORD Count = 0, Index, Message;
    OVERLAPPED *Overlapped;
    ULONG_PTR Key;
    BOOL InJob, Empty;

    memset(Buffer, 0, sizeof(Buffer));
    ok(QueryInformationJobObject(Job->Job, JobObjectBasicProcessIdList, List, sizeof(Buffer), NULL),
       "Listing the processes of the job failed with %lu\n", GetLastError());
    for (Index = 0; Index < List->NumberOfProcessIdsInList && Index < ARRAYSIZE(Processes); Index++)
    {
        Processes[Count] = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                       (DWORD)List->ProcessIdList[Index]);
        if (!Processes[Count])
            continue;
        if (IsProcessInJob(Processes[Count], Job->Job, &InJob) && InJob)
            Count++;
        else
            CloseHandle(Processes[Count]);
    }

    ok(TerminateJobObject(Job->Job, 1), "TerminateJobObject failed with %lu\n", GetLastError());
    ok(WaitForSingleObject(Job->Process.hProcess, TimeLeft(Deadline)) == WAIT_OBJECT_0,
       "The process survived its job\n");
    for (Index = 0; Index < Count; Index++)
    {
        ok(WaitForSingleObject(Processes[Index], TimeLeft(Deadline)) == WAIT_OBJECT_0,
           "A child process survived its job\n");
        CloseHandle(Processes[Index]);
    }
    do
    {
        Empty = GetQueuedCompletionStatus(Job->Port, &Message, &Key, &Overlapped, TimeLeft(Deadline));
    } while (Empty && Message != JOB_OBJECT_MSG_ACTIVE_PROCESS_ZERO);
    ok(Empty, "The job did not report its last process, error %lu\n", GetLastError());
    ok(QueryInformationJobObject(Job->Job, JobObjectBasicAccountingInformation, &Accounting, sizeof(Accounting),
                                 NULL) && !Accounting.ActiveProcesses, "The job still has processes\n");

    CloseHandle(Job->Process.hThread);
    CloseHandle(Job->Process.hProcess);
    CloseHandle(Job->Job);
    CloseHandle(Job->Port);
}

static BOOL RunClaude(const WCHAR *Claude, const WCHAR *Arguments, const WCHAR *Directory,
                      char *Text, DWORD Size, DWORD *ExitCode)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;
    WCHAR Command[MAX_PATH + 64];
    STARTUPINFOW Startup;
    OUTPUT_RESULT Result;
    HANDLE Null, Wait;
    DWORD Length = 0, Part;
    BOOL Finished = FALSE;
    JOB Job;

    Text[0] = 0;
    *ExitCode = ~0u;
    _snwprintf(Command, ARRAYSIZE(Command) - 1, L"\"%ls\" %ls", Claude, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;

    Null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    ok(Null != INVALID_HANDLE_VALUE, "Opening NUL failed with %lu\n", GetLastError());
    if (OpenOutput(TRUE) && Null != INVALID_HANDLE_VALUE)
    {
        memset(&Startup, 0, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        Startup.dwFlags = STARTF_USESTDHANDLES;
        Startup.hStdInput = Null;
        Startup.hStdOutput = Output.Writer;
        Startup.hStdError = Output.Writer;
        if (StartInJob(Command, 0, TRUE, Directory, &Startup, &Job))
        {
            CloseWriter();
            Wait = Job.Process.hProcess;
            for (;;)
            {
                Result = NextOutput(Wait, Deadline);
                if (Result == OutputData)
                {
                    Part = min(Output.Count, Size - 1 - Length);
                    memcpy(Text + Length, Output.Buffer, Part);
                    Length += Part;
                }
                if (Wait && (Result == OutputObject || Result == OutputTimeout || Output.Total > OUTPUT_LIMIT))
                {
                    if (Result == OutputObject)
                        Finished = GetExitCodeProcess(Job.Process.hProcess, ExitCode);
                    EndJob(&Job);
                    Wait = NULL;
                    Deadline = GetTickCount64() + HANG_GUARD_MS;
                }
                else if (!Wait && Result != OutputData)
                {
                    break;
                }
            }
            Text[Length] = 0;
            ok(Result == OutputEnded, "%ls: the output did not end\n", Arguments);
            ok(Output.Total <= OUTPUT_LIMIT, "%ls: more than %u bytes of output\n", Arguments, OUTPUT_LIMIT);
        }
    }
    CloseOutput();
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);
    return Finished;
}

static void CheckRun(const WCHAR *Claude, const WCHAR *Arguments, const WCHAR *Directory, DWORD ExpectedCode,
                     const char *ExpectedText)
{
    static char Text[32768];
    DWORD ExitCode;

    ok(RunClaude(Claude, Arguments, Directory, Text, sizeof(Text), &ExitCode), "%ls did not finish\n", Arguments);
    ok(ExitCode == ExpectedCode, "%ls: exit code %#lx, expected %#lx\n", Arguments, ExitCode, ExpectedCode);
    ok(strstr(Text, ExpectedText) != NULL, "%ls: no '%s' in '%.300s'\n", Arguments, ExpectedText, Text);
}

static void AddScreenByte(BYTE Byte)
{
    switch (Screen.State)
    {
        case ScreenText:
            if (Byte == 0x1b)
                Screen.State = ScreenEscape;
            else if (Byte > ' ' && Byte < 0x7f && Screen.Length < sizeof(Screen.Text) - 1)
                Screen.Text[Screen.Length++] = (char)Byte;
            break;
        case ScreenEscape:
        case ScreenIntermediate:
            if (Screen.State == ScreenEscape && Byte == '[')
                Screen.State = ScreenControl;
            else if (Screen.State == ScreenEscape && (Byte == ']' || Byte == 'P' || Byte == '_'))
                Screen.State = ScreenString;
            else if (Byte >= 0x20 && Byte <= 0x2f)
                Screen.State = ScreenIntermediate;
            else
                Screen.State = ScreenText;
            break;
        case ScreenControl:
            if (Byte >= 0x40 && Byte <= 0x7e)
                Screen.State = ScreenText;
            break;
        case ScreenString:
            if (Byte == 0x07)
                Screen.State = ScreenText;
            else if (Byte == 0x1b)
                Screen.State = ScreenStringEscape;
            break;
        case ScreenStringEscape:
            Screen.State = ScreenText;
            break;
    }
}

static OUTPUT_RESULT NextScreen(HANDLE Object, ULONGLONG Deadline)
{
    OUTPUT_RESULT Result = NextOutput(Object, Deadline);
    DWORD Index;

    if (Result == OutputData)
    {
        for (Index = 0; Index < Output.Count; Index++)
            AddScreenByte(Output.Buffer[Index]);
        Screen.Text[Screen.Length] = 0;
    }
    return Result;
}

static BOOL DrainScreen(HANDLE Object, OUTPUT_RESULT Expected, ULONGLONG Deadline)
{
    OUTPUT_RESULT Result;

    do
    {
        Result = NextScreen(Object, Deadline);
    } while (Result == OutputData || (Result == OutputEnded && Expected != OutputEnded));
    return Result == Expected;
}

static DWORD WINAPI CloseConsole(void *Context)
{
    CONSOLE_CLOSE *Request = Context;

    Request->Close(Request->Console);
    return 0;
}

static BOOL WaitForScreen(HANDLE Process, const char *Text)
{
    ULONGLONG Deadline = GetTickCount64() + HANG_GUARD_MS;
    BOOL Found;

    do
    {
        Found = strstr(Screen.Text, Text) != NULL;
    } while (!Found && Output.Total <= OUTPUT_LIMIT && NextScreen(Process, Deadline) == OutputData);

    return Found;
}

static void CheckScreen(BOOL Found, const char *Text)
{
    ok(Found, "No '%s' on the screen, last text '%s'\n", Text,
       Screen.Text + (Screen.Length > 300 ? Screen.Length - 300 : 0));
}

static void RunInteractive(const WCHAR *Claude, const WCHAR *Directory, HANDLE Input)
{
    STARTUPINFOEXW Startup;
    WCHAR Command[MAX_PATH + 3];
    HANDLE Closer;
    ULONGLONG Deadline;
    SIZE_T Size = 0;
    DWORD Written;
    BOOL Started = FALSE, Welcome = FALSE, Offline, Closed;
    JOB Job;

    memset(&Startup, 0, sizeof(Startup));
    Startup.StartupInfo.cb = sizeof(Startup);
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    _snwprintf(Command, ARRAYSIZE(Command) - 1, L"\"%ls\"", Claude);
    Command[ARRAYSIZE(Command) - 1] = 0;

    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Startup.lpAttributeList && InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size))
    {
        if (UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                      ConsoleClose.Console, sizeof(ConsoleClose.Console), NULL, NULL))
            Started = StartInJob(Command, EXTENDED_STARTUPINFO_PRESENT, FALSE, Directory, &Startup.StartupInfo, &Job);
        else
            ok(FALSE, "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
    }
    else
    {
        ok(FALSE, "The attribute list failed with %lu\n", GetLastError());
    }
    if (Startup.lpAttributeList)
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);

    if (Started)
        Welcome = WaitForScreen(Job.Process.hProcess, "Choosethetextstyle");
    if (Welcome)
    {
        ok(WriteFile(Input, "\r", 1, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
        CheckScreen(WaitForScreen(Job.Process.hProcess, "Selectloginmethod"), "Selectloginmethod");
    }

    Deadline = GetTickCount64() + HANG_GUARD_MS;
    Closer = CreateThread(NULL, 0, CloseConsole, &ConsoleClose, 0, NULL);
    ok(Closer != NULL, "Creating the closing thread failed with %lu\n", GetLastError());
    if (Started)
    {
        ok(Closer && DrainScreen(Job.Process.hProcess, OutputObject, Deadline),
           "Closing the pseudo console did not end the process\n");
        EndJob(&Job);
    }
    if (Closer)
    {
        Deadline = GetTickCount64() + HANG_GUARD_MS;
        Closed = DrainScreen(Closer, OutputObject, Deadline);
        ok(Closed, "ClosePseudoConsole did not return\n");
        ok(DrainScreen(NULL, OutputEnded, Deadline), "The pseudo console output did not end\n");
        CloseOutput();
        if (!Closed)
            ok(WaitForSingleObject(Closer, HANG_GUARD_MS) == WAIT_OBJECT_0,
               "ClosePseudoConsole did not return without its output pipe\n");
        CloseHandle(Closer);
    }
    else
    {
        CloseOutput();
        ConsoleClose.Close(ConsoleClose.Console);
    }
    ok(Output.Total <= OUTPUT_LIMIT, "The screen got more than %u bytes\n", OUTPUT_LIMIT);

    if (Started && !Welcome)
    {
        Offline = strstr(Screen.Text, "UnabletoconnecttoAnthropicservices") != NULL;
        CheckScreen(Offline, "Choosethetextstyle");
        if (Offline)
            skip("Claude Code has no connection, so it does not show its login menu\n");
    }
}

static void CheckInteractive(const WCHAR *Claude, const WCHAR *Directory)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HANDLE InputRead = NULL, InputWrite = NULL;
    PCREATE_PSEUDO_CONSOLE Create;
    COORD Size = { 120, 40 };
    HRESULT Result;

    Create = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "CreatePseudoConsole");
    ConsoleClose.Close = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "ClosePseudoConsole");
    ok(Create && ConsoleClose.Close, "The pseudo console functions are missing\n");
    if (!Create || !ConsoleClose.Close)
        return;

    if (!CreatePipe(&InputRead, &InputWrite, NULL, 0))
    {
        ok(FALSE, "CreatePipe failed with %lu\n", GetLastError());
        return;
    }
    if (OpenOutput(FALSE))
    {
        Result = Create(Size, InputRead, Output.Writer, 0, &ConsoleClose.Console);
        ok(Result == S_OK, "CreatePseudoConsole returned %#lx\n", Result);
        CloseWriter();
        if (Result == S_OK)
            RunInteractive(Claude, Directory, InputWrite);
    }
    CloseOutput();
    CloseHandle(InputRead);
    CloseHandle(InputWrite);
}

START_TEST(claude_code)
{
    WCHAR Claude[MAX_PATH], Temp[MAX_PATH], Directory[MAX_PATH + 1];
    SHFILEOPSTRUCTW Delete;
    DWORD Length;
    int Result;

    Length = GetEnvironmentVariableW(L"APPSMOKE_CLAUDE", Claude, ARRAYSIZE(Claude));
    if (!Length || Length >= ARRAYSIZE(Claude))
    {
        skip("APPSMOKE_CLAUDE does not name claude.exe\n");
        return;
    }

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
    {
        ok(FALSE, "GetTempPathW returned %lu\n", Length);
        return;
    }
    memset(Directory, 0, sizeof(Directory));
    if (_snwprintf(Directory, MAX_PATH - 1, L"%lsapsmkcc%lu", Temp, GetCurrentProcessId()) < 0)
    {
        ok(FALSE, "The temporary path is too long\n");
        return;
    }
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed with %lu\n", GetLastError());
        return;
    }

    if (BuildEnvironment(Directory))
    {
        CheckRun(Claude, L"--version", Directory, 0, "(Claude Code)");
        CheckRun(Claude, L"--help", Directory, 0, "Usage: claude");
        CheckRun(Claude, L"doctor", Directory, 0, "Search: OK");
        CheckRun(Claude, L"-p hello", Directory, 1, "Not logged in");
        CheckInteractive(Claude, Directory);
    }
    else
    {
        ok(FALSE, "Building the environment failed with %lu\n", GetLastError());
    }

    memset(&Delete, 0, sizeof(Delete));
    Delete.wFunc = FO_DELETE;
    Delete.pFrom = Directory;
    Delete.fFlags = FOF_NO_UI;
    Result = SHFileOperationW(&Delete);
    ok(!Result && GetFileAttributesW(Directory) == INVALID_FILE_ATTRIBUTES, "Deleting %ls returned %#x\n", Directory,
       Result);
}
