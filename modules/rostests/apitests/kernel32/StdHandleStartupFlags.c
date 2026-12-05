/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests standard handles hidden by the hotkey and shell data startup flags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winbase_undoc.h>

#define TEST_INPUT  ((HANDLE)(ULONG_PTR)0x1110)
#define TEST_OUTPUT ((HANDLE)(ULONG_PTR)0x1234)
#define TEST_ERROR  ((HANDLE)(ULONG_PTR)0x2220)
#define TEST_HOTKEY ((HANDLE)(ULONG_PTR)0x0741)
#define TEST_SHELL  ((HANDLE)(ULONG_PTR)0x10001)

#define CHILD_FLAGS_NOT_CLEARED     0x01
#define CHILD_STARTUP_FLAGS         0x02
#define CHILD_INPUT_HIDDEN          0x04
#define CHILD_OUTPUT_HIDDEN         0x08
#define CHILD_ERROR_CHANGED         0x10

typedef struct _FLAG_CASE
{
    ULONG WindowFlags;
    BOOL InputHidden;
    BOOL OutputHidden;
} FLAG_CASE;

static const FLAG_CASE FlagCases[] =
{
    { STARTF_HASSHELLDATA, FALSE, TRUE },
    { STARTF_USEHOTKEY, TRUE, FALSE },
    { STARTF_USEHOTKEY | STARTF_HASSHELLDATA, TRUE, TRUE },
    { STARTF_USESTDHANDLES | STARTF_HASSHELLDATA, FALSE, TRUE },
    { STARTF_USESTDHANDLES | STARTF_USEHOTKEY, TRUE, FALSE },
    { STARTF_USESHOWWINDOW | STARTF_HASSHELLDATA, FALSE, TRUE },
    { STARTF_USESTDHANDLES, FALSE, FALSE },
    { STARTF_USESHOWWINDOW, FALSE, FALSE },
    { STARTF_TITLEISLINKNAME, FALSE, FALSE },
    { STARTF_SCREENSAVER, FALSE, FALSE },
};

static
VOID
TestCallTimeFilter(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    HANDLE SavedInput = Parameters->StandardInput;
    HANDLE SavedOutput = Parameters->StandardOutput;
    HANDLE SavedError = Parameters->StandardError;
    ULONG SavedFlags = Parameters->WindowFlags;
    HANDLE Input, Output, Error, Shown;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(FlagCases); i++)
    {
        Parameters->StandardInput = TEST_INPUT;
        Parameters->StandardOutput = TEST_OUTPUT;
        Parameters->StandardError = TEST_ERROR;
        Parameters->WindowFlags = FlagCases[i].WindowFlags;

        Input = GetStdHandle(STD_INPUT_HANDLE);
        Output = GetStdHandle(STD_OUTPUT_HANDLE);
        Error = GetStdHandle(STD_ERROR_HANDLE);

        Parameters->WindowFlags = SavedFlags;
        Parameters->StandardInput = SavedInput;
        Parameters->StandardOutput = SavedOutput;
        Parameters->StandardError = SavedError;

        ok(Input == (FlagCases[i].InputHidden ? NULL : TEST_INPUT),
           "[0x%lx] input %p\n", FlagCases[i].WindowFlags, Input);
        ok(Output == (FlagCases[i].OutputHidden ? NULL : TEST_OUTPUT),
           "[0x%lx] output %p\n", FlagCases[i].WindowFlags, Output);
        ok(Error == TEST_ERROR, "[0x%lx] error %p\n", FlagCases[i].WindowFlags, Error);
    }

    Parameters->WindowFlags = STARTF_HASSHELLDATA | STARTF_USEHOTKEY;
    Parameters->StandardInput = TEST_HOTKEY;
    Parameters->StandardOutput = TEST_SHELL;
    SetStdHandle(STD_INPUT_HANDLE, TEST_INPUT);
    SetStdHandle(STD_OUTPUT_HANDLE, TEST_OUTPUT);
    Input = Parameters->StandardInput;
    Output = Parameters->StandardOutput;
    Shown = GetStdHandle(STD_OUTPUT_HANDLE);
    Parameters->WindowFlags = SavedFlags;
    Parameters->StandardInput = SavedInput;
    Parameters->StandardOutput = SavedOutput;

    ok(Input == TEST_INPUT, "SetStdHandle stored input %p\n", Input);
    ok(Output == TEST_OUTPUT, "SetStdHandle stored output %p\n", Output);
    ok(Shown == NULL, "output after SetStdHandle %p\n", Shown);
}

static
int
RunChild(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    STARTUPINFOW Startup;
    int Result = 0;

    if (Parameters->WindowFlags != STARTF_USESHOWWINDOW)
        Result |= CHILD_FLAGS_NOT_CLEARED;

    GetStartupInfoW(&Startup);
    if (Startup.dwFlags != STARTF_USESHOWWINDOW)
        Result |= CHILD_STARTUP_FLAGS;

    if (GetStdHandle(STD_INPUT_HANDLE) != Parameters->StandardInput)
        Result |= CHILD_INPUT_HIDDEN;
    if (GetStdHandle(STD_OUTPUT_HANDLE) != Parameters->StandardOutput ||
        Parameters->StandardOutput == NULL)
    {
        Result |= CHILD_OUTPUT_HIDDEN;
    }
    if (GetStdHandle(STD_ERROR_HANDLE) != Parameters->StandardError)
        Result |= CHILD_ERROR_CHANGED;

    return Result;
}

static
VOID
TestConsoleChild(
    _In_ PCWSTR Application,
    _In_ ULONG Flags,
    _In_ HANDLE Input,
    _In_ HANDLE Output)
{
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW Startup;
    WCHAR CommandLine[MAX_PATH + 64];
    DWORD ExitCode = MAXULONG, Wait;
    BOOL Success;

    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = Flags;
    Startup.hStdInput = Input;
    Startup.hStdOutput = Output;

    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" StdHandleStartupFlags child", Application);
    Success = CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &ProcessInfo);
    ok(Success, "[0x%lx] CreateProcessW failed with %lu\n", Flags, GetLastError());
    if (!Success)
        return;

    Wait = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok(Wait == WAIT_OBJECT_0, "[0x%lx] wait returned %lu\n", Flags, Wait);
    if (Wait != WAIT_OBJECT_0)
        TerminateProcess(ProcessInfo.hProcess, MAXULONG);

    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    ok(ExitCode == 0, "[0x%lx] child result 0x%lx\n", Flags, ExitCode);

    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(StdHandleStartupFlags)
{
    WCHAR Application[MAX_PATH];
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 3 && !strcmp(Arguments[2], "child"))
        TerminateProcess(GetCurrentProcess(), RunChild());

    TestCallTimeFilter();

    if (!GetModuleFileNameW(NULL, Application, ARRAYSIZE(Application)))
    {
        ok(0, "GetModuleFileNameW failed with %lu\n", GetLastError());
        return;
    }

    TestConsoleChild(Application, STARTF_USESHOWWINDOW | STARTF_HASSHELLDATA, NULL, TEST_SHELL);
    TestConsoleChild(Application, STARTF_USESHOWWINDOW | STARTF_USEHOTKEY, TEST_HOTKEY, NULL);
}
