/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a console read of a process that ended does not take the next input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

#define COOKED_MODE (ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT)
#define SHARED_NAME L"Local\\LiberNTConsoleCancelledRead"
#define CHILD_TIMEOUT 30000
#define READER_TIMEOUT 5000

typedef enum _READ_KIND
{
    ReadLine,
    ReadCharacters,
    ReadRecords,
    ReadKinds
} READ_KIND;

typedef struct _CANCEL_CASE
{
    BOOL Waiting;
    BOOL Ended;
    DWORD Typed;
    DWORD Written;
    DWORD Available;
    WCHAR Character;
    DWORD LineLength;
    WCHAR Line[32];
} CANCEL_CASE;

typedef struct _CANCEL_SHARED
{
    CANCEL_CASE Cases[ReadKinds];
} CANCEL_SHARED;

static const DWORD Modes[ReadKinds] = { COOKED_MODE, ENABLE_PROCESSED_INPUT, ENABLE_PROCESSED_INPUT };
static const PCSTR Names[ReadKinds] = { "Line read", "Character read", "Record read" };

static HANDLE Input;

static HANDLE OpenInput(VOID)
{
    return CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

static DWORD RunReader(READ_KIND Kind)
{
    INPUT_RECORD Record;
    WCHAR Buffer[32];
    DWORD Count;

    Input = OpenInput();
    if (Input == INVALID_HANDLE_VALUE)
        return 1;
    if (Kind == ReadRecords)
        ReadConsoleInputW(Input, &Record, 1, &Count);
    else
        ReadConsoleW(Input, Buffer, ARRAYSIZE(Buffer), &Count, NULL);
    return 2;
}

static DWORD TypeText(PCWSTR Text)
{
    INPUT_RECORD Record;
    DWORD Total = 0, Written;

    for (; *Text; Text++)
    {
        ZeroMemory(&Record, sizeof(Record));
        Record.EventType = KEY_EVENT;
        Record.Event.KeyEvent.bKeyDown = TRUE;
        Record.Event.KeyEvent.wRepeatCount = 1;
        Record.Event.KeyEvent.wVirtualKeyCode = *Text == L'\r' ? VK_RETURN : (WORD)(VkKeyScanW(*Text) & 0xff);
        Record.Event.KeyEvent.uChar.UnicodeChar = *Text;
        if (WriteConsoleInputW(Input, &Record, 1, &Written))
            Total += Written;
    }
    return Total;
}

static BOOL IsThreadWaiting(DWORD ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Buffer = NULL, Process;
    PSYSTEM_THREAD_INFORMATION Threads;
    ULONG Size = 0x40000, Index;
    BOOL Blocked = FALSE;
    NTSTATUS Status;

    do
    {
        if (Buffer)
            HeapFree(GetProcessHeap(), 0, Buffer);
        Size *= 2;
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            return FALSE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
    } while (Status == STATUS_INFO_LENGTH_MISMATCH);

    for (Process = Buffer; NT_SUCCESS(Status); Process = (PVOID)((PUCHAR)Process + Process->NextEntryOffset))
    {
        Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
        for (Index = 0; Index < Process->NumberOfThreads; Index++)
        {
            if (HandleToUlong(Threads[Index].ClientId.UniqueThread) == ThreadId)
                Blocked = (Threads[Index].ThreadState == Waiting);
        }
        if (!Process->NextEntryOffset)
            break;
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Blocked;
}

static BOOL WaitForBlockedRead(const PROCESS_INFORMATION *Reader)
{
    ULONGLONG Start = GetTickCount64();
    BOOL Pending = FALSE;
    DWORD Mode;

    while (!Pending || !IsThreadWaiting(Reader->dwThreadId))
    {
        if (GetTickCount64() - Start > READER_TIMEOUT || WaitForSingleObject(Reader->hProcess, 0) != WAIT_TIMEOUT ||
            !GetThreadIOPendingFlag(Reader->hThread, &Pending))
        {
            return FALSE;
        }
        SwitchToThread();
    }
    return GetConsoleMode(Input, &Mode);
}

static void RunCase(CANCEL_CASE *Case, READ_KIND Kind)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Reader;
    INPUT_RECORD Record;
    DWORD Count;

    GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleCancelledRead reader %d", Application, Kind);
    if (!SetConsoleMode(Input, Modes[Kind]) || !FlushConsoleInputBuffer(Input) ||
        !CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Reader))
    {
        return;
    }
    Case->Waiting = WaitForBlockedRead(&Reader);
    if (Case->Waiting && Kind == ReadLine)
        Case->Typed = TypeText(L"abc");
    TerminateProcess(Reader.hProcess, 0);
    Case->Ended = (WaitForSingleObject(Reader.hProcess, READER_TIMEOUT) == WAIT_OBJECT_0);
    CloseHandle(Reader.hThread);
    CloseHandle(Reader.hProcess);
    if (!Case->Waiting || !Case->Ended)
        return;

    Case->Written = TypeText(L"e\r");
    if (!GetNumberOfConsoleInputEvents(Input, &Case->Available) || Case->Available != 2)
        return;
    if (PeekConsoleInputW(Input, &Record, 1, &Count) && Count == 1 && Record.EventType == KEY_EVENT)
        Case->Character = Record.Event.KeyEvent.uChar.UnicodeChar;
    if (SetConsoleMode(Input, COOKED_MODE))
        ReadConsoleW(Input, Case->Line, ARRAYSIZE(Case->Line) - 1, &Case->LineLength, NULL);
}

static DWORD RunChild(PCWSTR SharedName)
{
    CANCEL_SHARED *Shared;
    HANDLE Mapping;
    int Kind;

    Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SharedName);
    Shared = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared)) : NULL;
    Input = OpenInput();
    if (!Shared || Input == INVALID_HANDLE_VALUE)
        return 1;
    for (Kind = 0; Kind < ReadKinds; Kind++)
        RunCase(&Shared->Cases[Kind], Kind);
    return 0;
}

START_TEST(ConsoleCancelledRead)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 96], Name[64];
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = 0xffffffff, Wait;
    CANCEL_SHARED *Shared;
    char **Arguments;
    HANDLE Mapping;
    int Count, Kind;

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 4 && !strcmp(Arguments[2], "reader"))
        ExitProcess(RunReader(atoi(Arguments[3])));
    if (Count >= 4 && !strcmp(Arguments[2], "child"))
    {
        MultiByteToWideChar(CP_ACP, 0, Arguments[3], -1, Name, ARRAYSIZE(Name));
        ExitProcess(RunChild(Name));
    }

    StringCchPrintfW(Name, ARRAYSIZE(Name), SHARED_NAME L"%lu", GetCurrentProcessId());
    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), Name);
    Shared = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared)) : NULL;
    ok(Shared != NULL, "Creating the shared memory failed with error %lu\n", GetLastError());
    if (!Shared)
        return;

    GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleCancelledRead child %s", Application, Name);
    if (CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &StartupInfo,
                       &ProcessInfo))
    {
        Wait = WaitForSingleObject(ProcessInfo.hProcess, CHILD_TIMEOUT);
        ok(Wait == WAIT_OBJECT_0, "Waiting for the child returned %lu\n", Wait);
        if (Wait != WAIT_OBJECT_0)
        {
            TerminateProcess(ProcessInfo.hProcess, ERROR_TIMEOUT);
            WaitForSingleObject(ProcessInfo.hProcess, CHILD_TIMEOUT);
        }
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    ok(ExitCode == 0, "The child exited with %lu\n", ExitCode);

    for (Kind = 0; ExitCode == 0 && Kind < ReadKinds; Kind++)
    {
        const CANCEL_CASE *Case = &Shared->Cases[Kind];

        ok(Case->Waiting, "%s: the reader did not wait\n", Names[Kind]);
        ok(Case->Ended, "%s: the reader did not end\n", Names[Kind]);
        ok(Case->Typed == (Kind == ReadLine ? 3 : 0), "%s: %lu keys typed for the reader\n", Names[Kind], Case->Typed);
        ok(Case->Written == 2, "%s: %lu keys typed after it ended\n", Names[Kind], Case->Written);
        ok(Case->Available == 2, "%s: %lu keys available, expected 2\n", Names[Kind], Case->Available);
        ok(Case->Character == L'e', "%s: the first key is %04x\n", Names[Kind], Case->Character);
        ok(Case->LineLength == 3 && !wcscmp(Case->Line, L"e\r\n"), "%s: the next read returned %lu characters \"%S\"\n",
           Names[Kind], Case->LineLength, Case->Line);
    }

    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
}
