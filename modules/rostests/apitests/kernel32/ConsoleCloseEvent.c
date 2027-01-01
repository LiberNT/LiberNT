/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Closing a console tells its programs before their pending reads end
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>
#include <tlhelp32.h>

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

#define NO_EVENT 0xffffffff
#define EXIT_READ_ENDED 77

typedef enum _HANDLER_KIND
{
    HandlerNone,
    HandlerPass,
    HandlerHandled,
    HandlerHeld,
    HandlerStuck
} HANDLER_KIND;

typedef struct _CHILD_STATE
{
    HWND Window;
    DWORD Event;
    LONG Calls;
    LONG ReadReturned;
    DWORD ReadError;
    LONG ReadReturnedInHandler;
    LONG TitleSet;
} CHILD_STATE;

typedef struct _CHILD
{
    PROCESS_INFORMATION Process;
    HANDLE Section;
    CHILD_STATE *State;
    HANDLE Ready;
    HANDLE Entered;
    HANDLE Release;
} CHILD;

static PCREATE_PSEUDO_CONSOLE pCreatePseudoConsole;
static PCLOSE_PSEUDO_CONSOLE pClosePseudoConsole;
static CHILD_STATE *State;
static HANDLE Entered, Release;
static HANDLER_KIND Kind;

static VOID
ObjectName(PWSTR Name, SIZE_T Size, PCWSTR What, ULONG Owner, ULONG Index)
{
    StringCbPrintfW(Name, Size, L"Local\\ConsoleCloseEvent-%s-%lu-%lu", What, Owner, Index);
}

static BOOL WINAPI
ChildHandler(DWORD Event)
{
    InterlockedIncrement(&State->Calls);
    State->Event = Event;
    State->ReadReturnedInHandler = InterlockedCompareExchange(&State->ReadReturned, 0, 0);
    State->TitleSet = SetConsoleTitleW(L"closing");
    SetEvent(Entered);
    if (Kind == HandlerHeld)
        WaitForSingleObject(Release, INFINITE);
    else if (Kind == HandlerStuck)
        Sleep(INFINITE);
    return Kind != HandlerPass;
}

static DWORD WINAPI
ReadThread(PVOID Parameter)
{
    INPUT_RECORD Record;
    DWORD Count;

    while (ReadConsoleInputW(Parameter, &Record, 1, &Count))
        ;
    State->ReadError = GetLastError();
    InterlockedIncrement(&State->ReadReturned);
    ExitProcess(EXIT_READ_ENDED);
}

static VOID
RunChild(ULONG Owner, ULONG Index, HANDLER_KIND ChildKind)
{
    WCHAR Name[96];
    HANDLE Section, Input, Ready;

    Kind = ChildKind;
    ObjectName(Name, sizeof(Name), L"state", Owner, Index);
    Section = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, Name);
    State = Section ? MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    ObjectName(Name, sizeof(Name), L"ready", Owner, Index);
    Ready = OpenEventW(EVENT_ALL_ACCESS, FALSE, Name);
    ObjectName(Name, sizeof(Name), L"entered", Owner, Index);
    Entered = OpenEventW(EVENT_ALL_ACCESS, FALSE, Name);
    ObjectName(Name, sizeof(Name), L"release", Owner, Index);
    Release = OpenEventW(EVENT_ALL_ACCESS, FALSE, Name);
    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    if (!State || !Ready || !Entered || !Release || Input == INVALID_HANDLE_VALUE)
        ExitProcess(90);
    if (Kind != HandlerNone && !SetConsoleCtrlHandler(ChildHandler, TRUE))
        ExitProcess(91);
    if (!CreateThread(NULL, 0, ReadThread, Input, 0, NULL))
        ExitProcess(92);
    State->Window = GetConsoleWindow();
    SetEvent(Ready);
    Sleep(INFINITE);
}

static BOOL
StartChild(CHILD *Child, ULONG Index, HANDLER_KIND ChildKind, HPCON Console)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    WCHAR Module[MAX_PATH], CommandLine[MAX_PATH + 64], Name[96];
    ULONG Owner = GetCurrentProcessId();
    SIZE_T AttributeSize = 0;
    HANDLE Waits[2];
    DWORD Flags;
    BOOL Created;

    ZeroMemory(Child, sizeof(*Child));
    ObjectName(Name, sizeof(Name), L"state", Owner, Index);
    Child->Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(CHILD_STATE), Name);
    Child->State = Child->Section ? MapViewOfFile(Child->Section, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    ObjectName(Name, sizeof(Name), L"ready", Owner, Index);
    Child->Ready = CreateEventW(NULL, TRUE, FALSE, Name);
    ObjectName(Name, sizeof(Name), L"entered", Owner, Index);
    Child->Entered = CreateEventW(NULL, TRUE, FALSE, Name);
    ObjectName(Name, sizeof(Name), L"release", Owner, Index);
    Child->Release = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(Child->State && Child->Ready && Child->Entered && Child->Release, "cannot create the shared objects\n");
    if (!Child->State || !Child->Ready || !Child->Entered || !Child->Release)
        return FALSE;
    Child->State->Event = NO_EVENT;

    if (Console)
    {
        InitializeProcThreadAttributeList(NULL, 1, 0, &AttributeSize);
        Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, AttributeSize);
        if (!Startup.lpAttributeList)
            return FALSE;
        InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &AttributeSize);
        ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, Console,
                                     sizeof(Console), NULL, NULL), "UpdateProcThreadAttribute: %lu\n", GetLastError());
        Flags = EXTENDED_STARTUPINFO_PRESENT;
    }
    else
    {
        Startup.StartupInfo.cb = sizeof(Startup.StartupInfo);
        Startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        Startup.StartupInfo.wShowWindow = SW_HIDE;
        Flags = CREATE_NEW_CONSOLE;
    }
    GetModuleFileNameW(NULL, Module, MAX_PATH);
    StringCbPrintfW(CommandLine, sizeof(CommandLine), L"\"%s\" ConsoleCloseEvent child %lu %lu %u", Module, Owner,
                    Index, ChildKind);
    Created = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, Flags, NULL, NULL, &Startup.StartupInfo,
                             &Child->Process);
    ok(Created, "CreateProcessW: %lu\n", GetLastError());
    if (Startup.lpAttributeList)
    {
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    }
    if (!Created)
        return FALSE;
    Waits[0] = Child->Ready;
    Waits[1] = Child->Process.hProcess;
    if (WaitForMultipleObjects(2, Waits, FALSE, INFINITE) == WAIT_OBJECT_0)
        return TRUE;
    ok(FALSE, "the child ended before it was ready\n");
    return FALSE;
}

static VOID
CheckChild(CHILD *Child, HANDLER_KIND ChildKind, PCSTR Name)
{
    HANDLE Waits[2] = { Child->Entered, Child->Process.hProcess };
    CHILD_STATE *Seen = Child->State;
    DWORD ExitCode = 0;

    if (ChildKind != HandlerNone)
        WaitForMultipleObjects(2, Waits, FALSE, INFINITE);
    if (ChildKind == HandlerHeld)
    {
        ok(Seen->ReadReturned == 0, "%s: the read ended while the handler ran, error %lu\n", Name, Seen->ReadError);
        SetEvent(Child->Release);
    }
    WaitForSingleObject(Child->Process.hProcess, INFINITE);
    GetExitCodeProcess(Child->Process.hProcess, &ExitCode);
    ok(ExitCode == STATUS_CONTROL_C_EXIT, "%s: exit code 0x%lx\n", Name, ExitCode);
    ok(Seen->ReadReturned == 0, "%s: the pending read ended with error %lu\n", Name, Seen->ReadError);
    if (ChildKind == HandlerNone)
        return;
    ok(Seen->Calls == 1, "%s: the handler ran %ld times\n", Name, Seen->Calls);
    ok(Seen->Event == CTRL_CLOSE_EVENT, "%s: event %ld\n", Name, (LONG)Seen->Event);
    ok(Seen->ReadReturnedInHandler == 0, "%s: the read ended before the handler ran\n", Name);
    ok(Seen->TitleSet, "%s: the handler could not use the console\n", Name);
}

static VOID
EndChild(CHILD *Child)
{
    if (Child->Process.hProcess)
    {
        TerminateProcess(Child->Process.hProcess, 99);
        WaitForSingleObject(Child->Process.hProcess, INFINITE);
        CloseHandle(Child->Process.hThread);
        CloseHandle(Child->Process.hProcess);
    }
    if (Child->State)
        UnmapViewOfFile(Child->State);
    if (Child->Section)
        CloseHandle(Child->Section);
    if (Child->Ready)
        CloseHandle(Child->Ready);
    if (Child->Entered)
        CloseHandle(Child->Entered);
    if (Child->Release)
        CloseHandle(Child->Release);
}

static DWORD WINAPI
DrainThread(PVOID Parameter)
{
    CHAR Buffer[512];
    DWORD Count;

    while (ReadFile(Parameter, Buffer, sizeof(Buffer), &Count, NULL))
        ;
    return 0;
}

static DWORD WINAPI
CloseThread(PVOID Parameter)
{
    pClosePseudoConsole(Parameter);
    return 0;
}

static VOID
TestPseudoConsole(const HANDLER_KIND *Kinds, ULONG Count, PCSTR Name)
{
    HANDLE InRead, InWrite, OutRead, OutWrite, Drain, Close;
    COORD Size = { 80, 25 };
    BOOL Started = TRUE;
    CHILD Children[2];
    HPCON Console;
    HRESULT Result;
    CHAR Step[64];
    ULONG i;

    ZeroMemory(Children, sizeof(Children));
    CreatePipe(&InRead, &InWrite, NULL, 0);
    CreatePipe(&OutRead, &OutWrite, NULL, 0);
    Result = pCreatePseudoConsole(Size, InRead, OutWrite, 0, &Console);
    ok(Result == S_OK, "%s: CreatePseudoConsole returned 0x%08lx\n", Name, Result);
    CloseHandle(InRead);
    CloseHandle(OutWrite);
    if (Result == S_OK)
    {
        Drain = CreateThread(NULL, 0, DrainThread, OutRead, 0, NULL);
        for (i = 0; Started && i < Count; i++)
            Started = StartChild(&Children[i], i, Kinds[i], Console);
        Close = CreateThread(NULL, 0, CloseThread, Console, 0, NULL);
        for (i = 0; Started && i < Count; i++)
        {
            StringCbPrintfA(Step, sizeof(Step), "%s %lu", Name, i);
            CheckChild(&Children[i], Kinds[i], Step);
        }
        for (i = 0; i < Count; i++)
            EndChild(&Children[i]);
        WaitForSingleObject(Close, INFINITE);
        WaitForSingleObject(Drain, INFINITE);
        CloseHandle(Close);
        CloseHandle(Drain);
    }
    CloseHandle(InWrite);
    CloseHandle(OutRead);
}

static VOID
TestPseudoConsoleOrder(VOID)
{
    HANDLE InRead, InWrite, OutRead, OutWrite, Drain, Close, Waits[4];
    COORD Size = { 80, 25 };
    CHILD Children[2];
    HPCON Console;
    HRESULT Result;
    DWORD Wait;

    ZeroMemory(Children, sizeof(Children));
    CreatePipe(&InRead, &InWrite, NULL, 0);
    CreatePipe(&OutRead, &OutWrite, NULL, 0);
    Result = pCreatePseudoConsole(Size, InRead, OutWrite, 0, &Console);
    ok(Result == S_OK, "order: CreatePseudoConsole returned 0x%08lx\n", Result);
    CloseHandle(InRead);
    CloseHandle(OutWrite);
    if (Result == S_OK)
    {
        Drain = CreateThread(NULL, 0, DrainThread, OutRead, 0, NULL);
        if (StartChild(&Children[0], 0, HandlerHeld, Console) && StartChild(&Children[1], 1, HandlerHeld, Console))
        {
            Close = CreateThread(NULL, 0, CloseThread, Console, 0, NULL);
            Waits[0] = Close;
            Waits[1] = Children[0].Process.hProcess;
            Waits[2] = Children[1].Process.hProcess;
            Wait = WaitForMultipleObjects(3, Waits, FALSE, INFINITE);
            ok(Wait == WAIT_OBJECT_0, "order: ClosePseudoConsole waited for the programs: %lu\n", Wait);
            Waits[0] = Children[0].Entered;
            Waits[1] = Children[1].Entered;
            Waits[2] = Children[0].Process.hProcess;
            Waits[3] = Children[1].Process.hProcess;
            Wait = WaitForMultipleObjects(4, Waits, FALSE, INFINITE);
            ok(Wait == WAIT_OBJECT_0 + 1, "order: %lu was told first\n", Wait);
            ok(WaitForSingleObject(Children[0].Entered, 0) == WAIT_TIMEOUT,
               "order: the first program was told before the last one ended\n");
            SetEvent(Children[0].Release);
            SetEvent(Children[1].Release);
            WaitForSingleObject(Close, INFINITE);
            CloseHandle(Close);
        }
        else
        {
            pClosePseudoConsole(Console);
        }
        EndChild(&Children[0]);
        EndChild(&Children[1]);
        WaitForSingleObject(Drain, INFINITE);
        CloseHandle(Drain);
    }
    CloseHandle(InWrite);
    CloseHandle(OutRead);
}

static HANDLE
OpenHost(DWORD ProcessId)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), Host = NULL;
    BOOL More;

    for (More = Process32FirstW(Snapshot, &Entry); More && !Host; More = Process32NextW(Snapshot, &Entry))
    {
        if (Entry.th32ParentProcessID == ProcessId && !_wcsicmp(Entry.szExeFile, L"conhost.exe"))
            Host = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Entry.th32ProcessID);
    }
    CloseHandle(Snapshot);
    return Host;
}

static VOID
CheckHostEnds(CHILD *Child, DWORD HostParent, PCSTR Name)
{
    HANDLE Host = OpenHost(HostParent);
    DWORD ExitCode = 0;

    ok(Host != NULL, "%s: no console host\n", Name);
    if (!Host)
        return;
    TerminateProcess(Host, 5);
    WaitForSingleObject(Child->Process.hProcess, INFINITE);
    GetExitCodeProcess(Child->Process.hProcess, &ExitCode);
    ok(ExitCode == EXIT_READ_ENDED, "%s: exit code 0x%lx\n", Name, ExitCode);
    ok(Child->State->Calls == 0, "%s: the handler ran %ld times\n", Name, Child->State->Calls);
    ok(Child->State->ReadError == ERROR_PIPE_NOT_CONNECTED, "%s: read error %lu\n", Name, Child->State->ReadError);
    CloseHandle(Host);
}

static VOID
TestHostEnds(VOID)
{
    HANDLE InRead, InWrite, OutRead, OutWrite, Drain;
    COORD Size = { 80, 25 };
    HPCON Console;
    HRESULT Result;
    CHILD Child;

    if (StartChild(&Child, 0, HandlerPass, NULL))
        CheckHostEnds(&Child, Child.Process.dwProcessId, "window host ends");
    EndChild(&Child);

    CreatePipe(&InRead, &InWrite, NULL, 0);
    CreatePipe(&OutRead, &OutWrite, NULL, 0);
    Result = pCreatePseudoConsole(Size, InRead, OutWrite, 0, &Console);
    ok(Result == S_OK, "host ends: CreatePseudoConsole returned 0x%08lx\n", Result);
    CloseHandle(InRead);
    CloseHandle(OutWrite);
    if (Result == S_OK)
    {
        Drain = CreateThread(NULL, 0, DrainThread, OutRead, 0, NULL);
        if (StartChild(&Child, 0, HandlerPass, Console))
            CheckHostEnds(&Child, GetCurrentProcessId(), "pseudo console host ends");
        EndChild(&Child);
        pClosePseudoConsole(Console);
        WaitForSingleObject(Drain, INFINITE);
        CloseHandle(Drain);
    }
    CloseHandle(InWrite);
    CloseHandle(OutRead);
}

static VOID
TestWindow(HANDLER_KIND ChildKind, PCSTR Name)
{
    CHILD Child;

    if (StartChild(&Child, 0, ChildKind, NULL))
    {
        ok(IsWindow(Child.State->Window), "%s: no console window\n", Name);
        if (PostMessageW(Child.State->Window, WM_CLOSE, 0, 0))
            CheckChild(&Child, ChildKind, Name);
        else
            ok(FALSE, "%s: PostMessage: %lu\n", Name, GetLastError());
    }
    EndChild(&Child);
}

START_TEST(ConsoleCloseEvent)
{
    static const HANDLER_KIND None[] = { HandlerNone }, Pass[] = { HandlerPass }, Handled[] = { HandlerHandled };
    static const HANDLER_KIND Held[] = { HandlerHeld }, Stuck[] = { HandlerStuck };
    static const HANDLER_KIND Pair[] = { HandlerHeld, HandlerPass };
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 6 && !strcmp(Arguments[2], "child"))
    {
        RunChild(strtoul(Arguments[3], NULL, 10), strtoul(Arguments[4], NULL, 10), atoi(Arguments[5]));
        return;
    }

    TestWindow(HandlerNone, "window, no handler");
    TestWindow(HandlerPass, "window, handler passes");
    TestWindow(HandlerHandled, "window, handler handles");
    TestWindow(HandlerHeld, "window, handler held");
    TestWindow(HandlerStuck, "window, handler stuck");

    pCreatePseudoConsole = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "CreatePseudoConsole");
    pClosePseudoConsole = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "ClosePseudoConsole");
    if (!pCreatePseudoConsole || !pClosePseudoConsole)
    {
        skip("The pseudo console functions are not available\n");
        return;
    }
    TestPseudoConsole(None, 1, "pseudo console, no handler");
    TestPseudoConsole(Pass, 1, "pseudo console, handler passes");
    TestPseudoConsole(Handled, 1, "pseudo console, handler handles");
    TestPseudoConsole(Held, 1, "pseudo console, handler held");
    TestPseudoConsole(Stuck, 1, "pseudo console, handler stuck");
    TestPseudoConsole(Pair, 2, "pseudo console, two programs");
    TestPseudoConsoleOrder();
    TestHostEnds();
}
