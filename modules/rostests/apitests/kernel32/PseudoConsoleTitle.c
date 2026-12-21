/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the title a pseudo console starts with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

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
RunProcess(HPCON Console, PCWSTR Application, PCWSTR Program, PWSTR Title, PCWSTR NewTitle, TITLES *Titles)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    WCHAR Command[2 * MAX_PATH];
    HANDLE ReadPipe, WritePipe;
    SIZE_T Size = 0;
    DWORD ExitCode = 0, Count = 0;
    BOOL Success;

    ZeroMemory(Titles, sizeof(*Titles));
    if (!CreatePipe(&ReadPipe, &WritePipe, &Inherit, sizeof(*Titles)))
        return FALSE;
    SetHandleInformation(ReadPipe, HANDLE_FLAG_INHERIT, 0);
    StringCchPrintfW(Command, ARRAYSIZE(Command), NewTitle ? L"%s PseudoConsoleTitle child %Ix %s" : L"%s PseudoConsoleTitle child %Ix",
                     Program, (ULONG_PTR)WritePipe, NewTitle);
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    Startup.StartupInfo.lpTitle = Title;
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Success = Startup.lpAttributeList && InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size) &&
              UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, Console,
                                        sizeof(Console), NULL, NULL) &&
              CreateProcessW(Application, Command, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                             &Startup.StartupInfo, &Process);
    ok(Success, "Starting %ls failed with %lu\n", Command, GetLastError());
    CloseHandle(WritePipe);
    if (Success)
    {
        Success = ReadFile(ReadPipe, Titles, sizeof(*Titles), &Count, NULL) && Count == sizeof(*Titles);
        ok(Success, "Reading the titles failed with %lu\n", GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 45, "The child ended with %lu\n", ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
    }
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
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
TestTitle(int Line, PCWSTR Application, PCWSTR Program, PWSTR Title, PCWSTR Expected)
{
    static READER Reader;
    HANDLE InputRead, InputWrite, OutputRead, OutputWrite, Thread;
    COORD Size = { 120, 30 };
    WCHAR Other[] = L"other title";
    TITLES Titles;
    HPCON Console;
    HRESULT Result;

    ZeroMemory(&Reader, sizeof(Reader));
    if (!CreatePipe(&InputRead, &InputWrite, NULL, 0) || !CreatePipe(&OutputRead, &OutputWrite, NULL, 0))
    {
        ok(FALSE, "CreatePipe failed with %lu\n", GetLastError());
        return;
    }
    Result = pCreatePseudoConsole(Size, InputRead, OutputWrite, 0, &Console);
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
    ok(Result == S_OK, "CreatePseudoConsole returned 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        Reader.Pipe = OutputRead;
        Thread = CreateThread(NULL, 0, ReaderThread, &Reader, 0, NULL);
        if (RunProcess(Console, Application, Program, Title, NULL, &Titles))
            CheckTitles(Line, &Titles, Expected, Expected);
        if (RunProcess(Console, Application, Program, Other, NULL, &Titles))
            CheckTitles(Line, &Titles, Expected, Expected);
        if (RunProcess(Console, Application, Program, Title, L"changed", &Titles))
            CheckTitles(Line, &Titles, L"changed", Expected);
        pClosePseudoConsole(Console);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok_(__FILE__, Line)(strstr(Reader.Output, "\x1b]0;changed\x07") != NULL, "The terminal did not get the changed title\n");
        ok_(__FILE__, Line)(strstr(Reader.Output, "other title") == NULL, "The terminal got the title of the second process\n");
    }
    CloseHandle(InputWrite);
    CloseHandle(OutputRead);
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
