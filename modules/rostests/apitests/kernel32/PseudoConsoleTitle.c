/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the title a pseudo console starts with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define HANG_LIMIT 60000

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef void (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

typedef struct _TITLES
{
    DWORD Length;
    WCHAR Title[MAX_PATH];
    DWORD OriginalLength;
    WCHAR Original[MAX_PATH];
} TITLES;

typedef struct _READER
{
    HANDLE Pipe;
    DWORD Used;
    CHAR Output[8192];
} READER;

static PCREATE_PSEUDO_CONSOLE pCreatePseudoConsole;
static PCLOSE_PSEUDO_CONSOLE pClosePseudoConsole;

static VOID
RunChild(PCSTR Handle, PCSTR NewTitle)
{
    HANDLE File = (HANDLE)(ULONG_PTR)_strtoui64(Handle, NULL, 16);
    TITLES Titles = { 0 };
    DWORD Written;

    if (NewTitle && !SetConsoleTitleA(NewTitle))
        ExitProcess(1);
    Titles.Length = GetConsoleTitleW(Titles.Title, ARRAYSIZE(Titles.Title));
    Titles.OriginalLength = GetConsoleOriginalTitleW(Titles.Original, ARRAYSIZE(Titles.Original));
    ExitProcess(WriteFile(File, &Titles, sizeof(Titles), &Written, NULL) && Written == sizeof(Titles) ? 45 : 2);
}

static DWORD WINAPI
ReaderThread(PVOID Parameter)
{
    READER *Reader = Parameter;
    CHAR Buffer[512];
    DWORD Count;

    while (ReadFile(Reader->Pipe, Buffer, sizeof(Buffer), &Count, NULL) && Count)
    {
        Count = min(Count, sizeof(Reader->Output) - 1 - Reader->Used);
        CopyMemory(Reader->Output + Reader->Used, Buffer, Count);
        Reader->Used += Count;
    }
    return 0;
}

static BOOL
StartChild(HPCON Console, PCWSTR Application, PWSTR Command, PWSTR Title, PROCESS_INFORMATION *Process)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    SIZE_T Size = 0;
    BOOL Success;

    Startup.StartupInfo.lpTitle = Title;
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    Success = Startup.lpAttributeList && InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
    ok(Success, "Creating the attribute list failed with %lu\n", GetLastError());
    if (Success)
    {
        Success = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, Console,
                                            sizeof(Console), NULL, NULL) &&
                  CreateProcessW(Application, Command, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                 &Startup.StartupInfo, Process);
        ok(Success, "Starting %ls failed with %lu\n", Command, GetLastError());
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
    }
    if (Startup.lpAttributeList)
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    return Success;
}

static BOOL
RunProcess(HPCON Console, PCWSTR Application, PCWSTR Program, PWSTR Title, PCWSTR NewTitle, TITLES *Titles)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    PROCESS_INFORMATION Process;
    WCHAR Command[2 * MAX_PATH];
    HANDLE ReadPipe, WritePipe;
    DWORD ExitCode = 0, Count = 0;
    BOOL Success;

    ZeroMemory(Titles, sizeof(*Titles));
    Success = CreatePipe(&ReadPipe, &WritePipe, &Inherit, sizeof(*Titles));
    ok(Success, "CreatePipe failed with %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    SetHandleInformation(ReadPipe, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(Command, ARRAYSIZE(Command), NewTitle ? L"%s PseudoConsoleTitle child %Ix %s" : L"%s PseudoConsoleTitle child %Ix",
                     Program, (ULONG_PTR)WritePipe, NewTitle);
    Success = StartChild(Console, Application, Command, Title, &Process);
    CloseHandle(WritePipe);
    if (Success)
    {
        Success = WaitForSingleObject(Process.hProcess, HANG_LIMIT) == WAIT_OBJECT_0;
        ok(Success, "The child did not end\n");
        if (Success)
        {
            GetExitCodeProcess(Process.hProcess, &ExitCode);
            ok(ExitCode == 45, "The child ended with %lu\n", ExitCode);
            Success = ReadFile(ReadPipe, Titles, sizeof(*Titles), &Count, NULL) && Count == sizeof(*Titles);
            ok(Success, "Reading the titles failed with %lu\n", GetLastError());
        }
        else
        {
            TerminateProcess(Process.hProcess, 1);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(ReadPipe);
    return Success;
}

static VOID
CheckTitles(int Line, const TITLES *Titles, PCWSTR Title, PCWSTR Original)
{
    ok_(__FILE__, Line)(!wcscmp(Titles->Title, Title) && Titles->Length == wcslen(Title), "Title '%ls' (%lu), expected '%ls'\n",
                        Titles->Title, Titles->Length, Title);
    ok_(__FILE__, Line)(!wcscmp(Titles->Original, Original) && Titles->OriginalLength == wcslen(Original),
                        "Original title '%ls' (%lu), expected '%ls'\n", Titles->Original, Titles->OriginalLength, Original);
}

static VOID
RunCases(int Line, HPCON Console, PCWSTR Application, PCWSTR Program, PWSTR Title, PCWSTR Expected)
{
    WCHAR Other[] = L"other title";
    TITLES Titles;

    if (RunProcess(Console, Application, Program, Title, NULL, &Titles))
        CheckTitles(Line, &Titles, Expected, Expected);
    if (RunProcess(Console, Application, Program, Other, NULL, &Titles))
        CheckTitles(Line, &Titles, Expected, Expected);
    if (RunProcess(Console, Application, Program, Title, L"changed", &Titles))
        CheckTitles(Line, &Titles, L"changed", Expected);
}

static VOID
TestTitle(int Line, PCWSTR Application, PCWSTR Program, PWSTR Title, PCWSTR Expected)
{
    HANDLE InputRead, InputWrite, OutputRead, OutputWrite, Thread = NULL;
    COORD Size = { 120, 30 };
    BOOL Finished = TRUE;
    PCSTR FirstTitle;
    READER *Reader;
    HPCON Console;
    HRESULT Result;

    if (!CreatePipe(&InputRead, &InputWrite, NULL, 0))
    {
        ok(FALSE, "Creating the input pipe failed with %lu\n", GetLastError());
        return;
    }
    if (!CreatePipe(&OutputRead, &OutputWrite, NULL, 0))
    {
        ok(FALSE, "Creating the output pipe failed with %lu\n", GetLastError());
        CloseHandle(InputRead);
        CloseHandle(InputWrite);
        return;
    }
    Result = pCreatePseudoConsole(Size, InputRead, OutputWrite, 0, &Console);
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
    ok(Result == S_OK, "CreatePseudoConsole returned 0x%08lx\n", Result);

    Reader = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Reader));
    if (Result == S_OK && Reader)
    {
        Reader->Pipe = OutputRead;
        Thread = CreateThread(NULL, 0, ReaderThread, Reader, 0, NULL);
    }
    if (Thread)
    {
        RunCases(Line, Console, Application, Program, Title, Expected);
        pClosePseudoConsole(Console);
        Finished = WaitForSingleObject(Thread, HANG_LIMIT) == WAIT_OBJECT_0;
        ok_(__FILE__, Line)(Finished, "The output of the terminal did not end\n");
        CloseHandle(Thread);
        if (Finished)
        {
            ok_(__FILE__, Line)(strstr(Reader->Output, "\x1b]0;changed\x07") != NULL, "The terminal did not get the changed title\n");
            ok_(__FILE__, Line)(strstr(Reader->Output, "other title") == NULL, "The terminal got the title of the second process\n");
            FirstTitle = strstr(Reader->Output, "\x1b]0;");
            ok_(__FILE__, Line)(FirstTitle && !strncmp(FirstTitle, "\x1b]0;changed\x07", 12), "The terminal got a title before the changed one\n");
        }
    }
    else if (Result == S_OK)
    {
        ok(FALSE, "Starting the reader failed with %lu\n", GetLastError());
        CloseHandle(OutputRead);
        OutputRead = NULL;
        pClosePseudoConsole(Console);
    }

    if (Finished)
    {
        if (OutputRead)
            CloseHandle(OutputRead);
        if (Reader)
            HeapFree(GetProcessHeap(), 0, Reader);
    }
    CloseHandle(InputWrite);
}

START_TEST(PseudoConsoleTitle)
{
    WCHAR Module[MAX_PATH], Quoted[MAX_PATH + 2], Given[] = L"given title", Empty[] = L"";
    HMODULE Kernel = GetModuleHandleW(L"kernel32.dll");
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count >= 4 && !strcmp(Arguments[2], "child"))
        RunChild(Arguments[3], Count >= 5 ? Arguments[4] : NULL);

    pCreatePseudoConsole = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel, "CreatePseudoConsole");
    pClosePseudoConsole = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel, "ClosePseudoConsole");
    if (!pCreatePseudoConsole || !pClosePseudoConsole)
    {
        skip("No pseudo console\n");
        return;
    }
    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Quoted, ARRAYSIZE(Quoted), L"\"%s\"", Module);

    TestTitle(__LINE__, Module, Quoted, NULL, Module);
    TestTitle(__LINE__, NULL, Quoted, NULL, Module);
    TestTitle(__LINE__, Module, L"other.exe", NULL, Module);
    TestTitle(__LINE__, Module, Quoted, Given, Given);
    TestTitle(__LINE__, Module, Quoted, Empty, Empty);
}
