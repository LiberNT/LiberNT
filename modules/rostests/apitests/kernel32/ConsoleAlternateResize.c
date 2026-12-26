/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that leaving the alternate screen keeps the size the window got in the meantime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

#define SHARED_NAME L"Local\\LiberNTConsoleAlternateResize"
#define EXTRA_COLUMNS 20
#define CHILD_TIMEOUT 30000
#define PROMPT L"prompt"

typedef struct _WINDOW_STATE
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    RECT Window;
    BOOL Zoomed;
} WINDOW_STATE;

typedef struct _RESIZE_CASE
{
    BOOL Captured;
    BOOL Resized;
    WINDOW_STATE Main;
    WINDOW_STATE Alternate;
    WINDOW_STATE After;
    WCHAR Prompt[ARRAYSIZE(PROMPT)];
    DWORD LineLength;
    DWORD LineMatches;
} RESIZE_CASE;

typedef struct _RESIZE_SHARED
{
    BOOL Visible;
    RESIZE_CASE Grow;
    RESIZE_CASE Shrink;
} RESIZE_SHARED;

static HANDLE Output;
static HWND Window;

static void WriteText(PCWSTR Text)
{
    DWORD Written;

    WriteConsoleW(Output, Text, lstrlenW(Text), &Written, NULL);
}

static int Columns(const WINDOW_STATE *State)
{
    return State->Info.srWindow.Right - State->Info.srWindow.Left + 1;
}

static int Rows(const WINDOW_STATE *State)
{
    return State->Info.srWindow.Bottom - State->Info.srWindow.Top + 1;
}

static BOOL GetState(WINDOW_STATE *State)
{
    State->Zoomed = IsZoomed(Window);
    return GetConsoleScreenBufferInfo(Output, &State->Info) && GetWindowRect(Window, &State->Window);
}

static void RunCase(RESIZE_CASE *Case, int Show, int LineLength)
{
    WCHAR Line[512], Read[512];
    COORD Position;
    DWORD Count = 0, i;

    for (i = 0; i < (DWORD)LineLength; i++)
        Line[i] = L'a' + i % 26;
    Line[i] = 0;
    WriteText(L"\r\n");
    WriteText(Line);
    WriteText(L"\r\n" PROMPT);
    if (!GetState(&Case->Main))
        return;

    WriteText(L"\x1b[?1049h\x1b[H\x1b[2Jalternate\r\n\r\n\r\n");
    ShowWindow(Window, Show);
    if (!GetState(&Case->Alternate))
        return;
    Case->Resized = Columns(&Case->Alternate) != Columns(&Case->Main) || Rows(&Case->Alternate) != Rows(&Case->Main);
    WriteText(L"\x1b[?1049l");
    if (!GetState(&Case->After))
        return;

    Position.X = 0;
    Position.Y = Case->After.Info.dwCursorPosition.Y;
    if (!ReadConsoleOutputCharacterW(Output, Case->Prompt, ARRAYSIZE(Case->Prompt) - 1, Position, &Count) ||
        Count != ARRAYSIZE(Case->Prompt) - 1)
    {
        return;
    }
    Case->Captured = TRUE;
    Case->LineLength = LineLength;
    Position.Y -= (SHORT)((LineLength + Case->After.Info.dwSize.X - 1) / Case->After.Info.dwSize.X);
    if (Position.Y >= 0 && ReadConsoleOutputCharacterW(Output, Read, LineLength, Position, &Count))
    {
        while (Case->LineMatches < Count && Read[Case->LineMatches] == Line[Case->LineMatches])
            Case->LineMatches++;
    }
}

static DWORD RunChild(PCWSTR SharedName)
{
    RESIZE_SHARED *Shared;
    WINDOW_STATE State;
    HANDLE Mapping;
    int LineLength;

    Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SharedName);
    Shared = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared)) : NULL;
    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    Window = GetConsoleWindow();
    if (!Shared || Output == INVALID_HANDLE_VALUE ||
        !SetConsoleMode(Output, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
    {
        return 1;
    }
    ShowWindow(Window, SW_SHOWNORMAL);
    Shared->Visible = Window && IsWindowVisible(Window);
    if (!Shared->Visible)
        return 0;
    if (!GetState(&State))
        return 3;
    LineLength = min(Columns(&State) + EXTRA_COLUMNS, 500);
    RunCase(&Shared->Grow, SW_MAXIMIZE, LineLength);
    if (!IsZoomed(Window))
        return 2;
    RunCase(&Shared->Shrink, SW_RESTORE, LineLength);
    return 0;
}

static void CheckCase(PCSTR Name, const RESIZE_CASE *Case)
{
    int OldWidth = Case->Alternate.Window.right - Case->Alternate.Window.left;
    int OldHeight = Case->Alternate.Window.bottom - Case->Alternate.Window.top;
    int NewWidth = Case->After.Window.right - Case->After.Window.left;
    int NewHeight = Case->After.Window.bottom - Case->After.Window.top;

    ok(Case->Captured, "%s: reading the state of the console failed\n", Name);
    if (!Case->Captured)
        return;
    trace("%s: %dx%d, then %dx%d in the alternate screen, then %dx%d in a buffer of %dx%d\n", Name,
          Columns(&Case->Main), Rows(&Case->Main), Columns(&Case->Alternate), Rows(&Case->Alternate),
          Columns(&Case->After), Rows(&Case->After), Case->After.Info.dwSize.X, Case->After.Info.dwSize.Y);
    if (!Case->Resized)
    {
        skip("%s: the window did not change its size\n", Name);
        return;
    }
    ok(Case->After.Zoomed == Case->Alternate.Zoomed, "%s: maximized is %d, was %d\n", Name, Case->After.Zoomed,
       Case->Alternate.Zoomed);
    ok(NewWidth == OldWidth && NewHeight == OldHeight, "%s: the window changed from %dx%d to %dx%d\n", Name,
       OldWidth, OldHeight, NewWidth, NewHeight);
    ok(abs(Columns(&Case->After) - Columns(&Case->Alternate)) <= 4, "%s: %d columns, had %d\n", Name,
       Columns(&Case->After), Columns(&Case->Alternate));
    ok(Rows(&Case->After) == Rows(&Case->Alternate), "%s: %d rows, had %d\n", Name, Rows(&Case->After),
       Rows(&Case->Alternate));
    ok(Case->After.Info.dwSize.X == Columns(&Case->After), "%s: the buffer has %d columns, the window %d\n", Name,
       Case->After.Info.dwSize.X, Columns(&Case->After));
    ok(!wcscmp(Case->Prompt, PROMPT), "%s: the cursor line starts with \"%S\"\n", Name, Case->Prompt);
    ok(Case->After.Info.dwCursorPosition.X == ARRAYSIZE(PROMPT) - 1, "%s: the cursor is in column %d\n", Name,
       Case->After.Info.dwCursorPosition.X);
    ok(Case->After.Info.dwCursorPosition.Y >= Case->After.Info.srWindow.Top &&
       Case->After.Info.dwCursorPosition.Y <= Case->After.Info.srWindow.Bottom, "%s: the cursor row %d is not visible\n",
       Name, Case->After.Info.dwCursorPosition.Y);
    ok(Case->LineMatches == Case->LineLength, "%s: %lu of %lu characters of the long line are in place\n", Name,
       Case->LineMatches, Case->LineLength);
}

START_TEST(ConsoleAlternateResize)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 96], Name[64];
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = 0xffffffff, Wait;
    RESIZE_SHARED *Shared;
    char **Arguments;
    HANDLE Mapping;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "child"))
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
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleAlternateResize child %s", Application, Name);
    StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    StartupInfo.wShowWindow = SW_SHOWNORMAL;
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
    if (ExitCode == 0 && !Shared->Visible)
    {
        skip("The console has no visible window\n");
    }
    else if (ExitCode == 0)
    {
        CheckCase("Maximized", &Shared->Grow);
        CheckCase("Restored", &Shared->Shrink);
    }

    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
}
