/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the cmd prompt after Ctrl+C abandons a typed line
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>

#define ROUNDS 6
#define SHARED_NAME L"Local\\LiberNTCmdCtrlC"

typedef struct _CTRLC_ROUND
{
    BOOL Typed;
    BOOL Settled;
    COORD Start;
    COORD End;
    WCHAR StartRow[16];
    WCHAR EndRow[16];
    BOOL BlankBetween;
} CTRLC_ROUND;

typedef struct _CTRLC_SHARED
{
    DWORD Error;
    BOOL Foreground;
    UINT Sent;
    int Rounds;
    CTRLC_ROUND Round[ROUNDS];
} CTRLC_SHARED;

static HANDLE Output;

static UINT SendKeys(const WORD *Keys, int Count, WORD Modifier)
{
    INPUT Input[16] = { 0 };
    int n = 0, i;

    if (Modifier)
    {
        Input[n].type = INPUT_KEYBOARD;
        Input[n++].ki.wVk = Modifier;
    }
    for (i = 0; i < Count; i++)
    {
        Input[n].type = INPUT_KEYBOARD;
        Input[n++].ki.wVk = Keys[i];
        Input[n].type = INPUT_KEYBOARD;
        Input[n].ki.wVk = Keys[i];
        Input[n++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    if (Modifier)
    {
        Input[n].type = INPUT_KEYBOARD;
        Input[n].ki.wVk = Modifier;
        Input[n++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    return SendInput(n, Input, sizeof(INPUT));
}

static COORD GetConsoleCursor(void)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD None = { -1, -1 };

    if (!GetConsoleScreenBufferInfo(Output, &Info))
        return None;
    return Info.dwCursorPosition;
}

static void ReadRow(SHORT Y, WCHAR *Row, DWORD Length)
{
    COORD Position = { 0, Y };
    DWORD Read = 0;

    ReadConsoleOutputCharacterW(Output, Row, Length - 1, Position, &Read);
    Row[min(Read, Length - 1)] = 0;
}

static BOOL WaitCursor(SHORT X, SHORT Y)
{
    COORD Cursor;
    int Try;

    for (Try = 0; Try < 100; Try++)
    {
        Cursor = GetConsoleCursor();
        if (Cursor.X == X && (Y < 0 || Cursor.Y == Y))
            return TRUE;
        Sleep(10);
    }
    return FALSE;
}

static BOOL WaitSettled(COORD Start, COORD *End)
{
    COORD Last = GetConsoleCursor(), Cursor;
    int Try, Stable = 0;

    for (Try = 0; Try < 150 && Stable < 20; Try++)
    {
        Sleep(10);
        Cursor = GetConsoleCursor();
        if (Cursor.X == Last.X && Cursor.Y == Last.Y && Cursor.Y != Start.Y)
        {
            Stable++;
        }
        else
        {
            Stable = 0;
            Last = Cursor;
        }
    }
    *End = Last;
    return Stable >= 20;
}

static BOOL IsBlank(const WCHAR *Row)
{
    for (; *Row; Row++)
    {
        if (*Row != L' ')
            return FALSE;
    }
    return TRUE;
}

static DWORD RunHelper(PCWSTR SharedName)
{
    static const WORD Abc[] = { 'A', 'B', 'C' }, C[] = { 'C' };
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[] = L"cmd.exe /d /k prompt $g";
    CTRLC_SHARED *Shared;
    HANDLE Mapping;
    HWND Window;
    int Round, Try;

    Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SharedName);
    if (!Mapping)
        return 1;
    Shared = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared));
    if (!Shared)
        return 2;

    StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    StartupInfo.wShowWindow = SW_SHOWNORMAL;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &StartupInfo,
                        &ProcessInfo))
    {
        Shared->Error = GetLastError();
        return 3;
    }
    for (Try = 0; Try < 100 && !AttachConsole(ProcessInfo.dwProcessId); Try++)
        Sleep(20);
    SetConsoleCtrlHandler(NULL, TRUE);
    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    Window = GetConsoleWindow();
    if (Output == INVALID_HANDLE_VALUE || !Window || !WaitCursor(1, -1))
    {
        Shared->Error = GetLastError();
        TerminateProcess(ProcessInfo.hProcess, 0);
        return 4;
    }

    SetForegroundWindow(Window);
    Sleep(200);
    Shared->Foreground = (GetForegroundWindow() == Window);
    for (Round = 0; Round < ROUNDS; Round++)
    {
        CTRLC_ROUND *Result = &Shared->Round[Round];
        WCHAR Row[16];
        SHORT Y;

        Result->Start = GetConsoleCursor();
        SetForegroundWindow(Window);
        SendKeys(Abc, 3, 0);
        Result->Typed = WaitCursor(Result->Start.X + 3, Result->Start.Y);
        Shared->Sent = SendKeys(C, 1, VK_CONTROL);
        if (Shared->Sent != 4)
            break;
        Result->Settled = WaitSettled(Result->Start, &Result->End);
        ReadRow(Result->Start.Y, Result->StartRow, ARRAYSIZE(Result->StartRow));
        ReadRow(Result->End.Y, Result->EndRow, ARRAYSIZE(Result->EndRow));
        Result->BlankBetween = TRUE;
        for (Y = Result->Start.Y + 1; Y < Result->End.Y; Y++)
        {
            ReadRow(Y, Row, ARRAYSIZE(Row));
            Result->BlankBetween &= IsBlank(Row);
        }
        Shared->Rounds = Round + 1;
    }

    TerminateProcess(ProcessInfo.hProcess, 0);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
    return 0;
}

START_TEST(ctrlc)
{
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 96], SharedName[64];
    DWORD ExitCode = 0xffffffff;
    CTRLC_SHARED *Shared;
    HANDLE Mapping;
    char **Arguments;
    int Round;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "helper"))
    {
        WCHAR Name[64];

        MultiByteToWideChar(CP_ACP, 0, Arguments[3], -1, Name, ARRAYSIZE(Name));
        ExitProcess(RunHelper(Name));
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
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ctrlc helper %s", Application, SharedName);
    if (CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &StartupInfo,
                       &ProcessInfo))
    {
        ok(WaitForSingleObject(ProcessInfo.hProcess, 20000) == WAIT_OBJECT_0, "The helper did not exit\n");
        GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    else
    {
        ok(0, "CreateProcessW failed with error %lu\n", GetLastError());
    }

    ok(ExitCode == 0, "The helper exited with %lu, error %lu\n", ExitCode, Shared->Error);
    trace("console foreground %d, %u inputs sent, %d rounds\n", Shared->Foreground, Shared->Sent, Shared->Rounds);
    if (ExitCode == 0 && (Shared->Sent != 4 || !Shared->Foreground))
    {
        skip("The cmd console window has no keyboard focus\n");
        Shared->Rounds = 0;
    }
    for (Round = 0; Round < Shared->Rounds; Round++)
    {
        const CTRLC_ROUND *Result = &Shared->Round[Round];

        trace("round %d: (%d,%d) \"%S\" -> (%d,%d) \"%S\", settled %d, blank between %d\n", Round, Result->Start.X,
              Result->Start.Y, Result->StartRow, Result->End.X, Result->End.Y, Result->EndRow, Result->Settled,
              Result->BlankBetween);
        ok(Result->Typed, "round %d: the typed text was not echoed\n", Round);
        ok(Result->Settled, "round %d: the prompt did not settle\n", Round);
        ok(!wcsncmp(Result->StartRow, L">abc ", 5), "round %d: the abandoned line shows \"%S\"\n", Round,
           Result->StartRow);
        ok(Result->End.X == 1, "round %d: the cursor is in column %d\n", Round, Result->End.X);
        ok(Result->End.Y == Result->Start.Y + 2,
           "round %d: the prompt moved from row %d to row %d\n", Round, Result->Start.Y, Result->End.Y);
        ok(!wcsncmp(Result->EndRow, L"> ", 2) && IsBlank(Result->EndRow + 1), "round %d: the prompt row shows \"%S\"\n",
           Round, Result->EndRow);
        ok(Result->BlankBetween, "round %d: a row between the abandoned line and the prompt is not blank\n", Round);
    }

    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
}
