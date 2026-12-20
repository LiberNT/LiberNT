/*
 * PROJECT:     LiberNT Windows PowerShell launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run Windows PowerShell 5.1 command lines with PowerShell 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wincon.h>
#include <strsafe.h>
#include <conutils.h>

#include "pscmdline.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

#define PS_COMMAND_LINE_ERROR 0xFFFD0000

static BOOL
PsFindPwshInView(
    _In_ DWORD ViewFlags,
    _Out_writes_z_(PathLength) PWSTR Path,
    _In_ DWORD PathLength)
{
    DWORD Size = PathLength * sizeof(WCHAR);
    SIZE_T Length;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\pwsh.exe", NULL,
                     RRF_RT_REG_SZ | ViewFlags, NULL, Path, &Size) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    Length = wcslen(Path);
    if (Length >= 2 && Path[0] == L'"' && Path[Length - 1] == L'"')
    {
        MoveMemory(Path, Path + 1, (Length - 2) * sizeof(WCHAR));
        Path[Length - 2] = UNICODE_NULL;
    }
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
PsFindPwsh(
    _Out_writes_z_(PathLength) PWSTR Path,
    _In_ DWORD PathLength)
{
    DWORD Length;

    if (PsFindPwshInView(0, Path, PathLength) ||
        PsFindPwshInView(RRF_SUBKEY_WOW6464KEY, Path, PathLength))
    {
        return TRUE;
    }

    Length = SearchPathW(NULL, L"pwsh.exe", NULL, PathLength, Path, NULL);
    return Length != 0 && Length < PathLength;
}

/* The policy of the LocalMachine and CurrentUser scopes, which PowerShell 7 does not read from these keys. */
static VOID
PsGetExecutionPolicy(
    _Out_writes_z_(PolicyLength) PWSTR Policy,
    _In_ DWORD PolicyLength)
{
    static const PCWSTR Key = L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell";
    DWORD Size = PolicyLength * sizeof(WCHAR);

    if (RegGetValueW(HKEY_CURRENT_USER, Key, L"ExecutionPolicy", RRF_RT_REG_SZ, NULL, Policy, &Size) == ERROR_SUCCESS &&
        Policy[0])
    {
        return;
    }
    Size = PolicyLength * sizeof(WCHAR);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"ExecutionPolicy", RRF_RT_REG_SZ, NULL, Policy, &Size) == ERROR_SUCCESS &&
        Policy[0])
    {
        return;
    }
    StringCchCopyW(Policy, PolicyLength, L"Restricted");
}

static BOOL
WINAPI
PsCtrlHandler(
    _In_ DWORD CtrlType)
{
    return CtrlType == CTRL_C_EVENT || CtrlType == CTRL_BREAK_EVENT;
}

static DWORD
PsRun(
    _In_ PCWSTR Pwsh,
    _In_ PCWSTR Policy,
    _In_ PCWSTR Arguments)
{
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    PWSTR CommandLine;
    SIZE_T Length;
    DWORD ExitCode;

    Length = wcslen(Pwsh) + wcslen(Policy) + wcslen(Arguments) + 24;
    CommandLine = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!CommandLine)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (FAILED(StringCchPrintfW(CommandLine, Length, Policy[0] ? L"\"%s\" -ExecutionPolicy %s %s" : L"\"%s\"%s %s",
                                Pwsh, Policy, Arguments)))
    {
        HeapFree(GetProcessHeap(), 0, CommandLine);
        return ERROR_INSUFFICIENT_BUFFER;
    }

    GetStartupInfoW(&StartupInfo);
    StartupInfo.lpReserved = NULL;
    StartupInfo.lpDesktop = NULL;
    StartupInfo.lpTitle = NULL;
    StartupInfo.cbReserved2 = 0;
    StartupInfo.lpReserved2 = NULL;
    StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    SetConsoleCtrlHandler(PsCtrlHandler, TRUE);
    if (!CreateProcessW(Pwsh, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ExitCode = GetLastError();
        HeapFree(GetProcessHeap(), 0, CommandLine);
        ConResPrintf(StdErr, IDS_START_FAILED, Pwsh, ExitCode);
        return ExitCode;
    }
    HeapFree(GetProcessHeap(), 0, CommandLine);
    CloseHandle(ProcessInfo.hThread);

    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
        ExitCode = GetLastError();
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static UINT
PsStatusMessage(
    _In_ PS_TRANSLATE_STATUS Status)
{
    switch (Status)
    {
        case PsTranslateUnsupported:
            return IDS_UNSUPPORTED;
        case PsTranslateBadValue:
            return IDS_BAD_ENCODED;
        case PsTranslateMissingValue:
            return IDS_MISSING_VALUE;
        case PsTranslateNotScript:
            return IDS_NOT_SCRIPT;
        case PsTranslateBadPolicy:
            return IDS_BAD_POLICY;
        default:
            ASSERT(Status == PsTranslateBufferTooSmall);
            return IDS_TOO_LONG;
    }
}

int
wmain(void)
{
    WCHAR Pwsh[MAX_PATH];
    WCHAR File[MAX_PATH];
    WCHAR Policy[64];
    PCWSTR Arguments;
    BOOLEAN HasExecutionPolicy;
    PWSTR Translated;
    SIZE_T Length;
    PS_TRANSLATE_STATUS Status;
    DWORD ExitCode;

    ConInitStdStreams();

    Arguments = PsSkipProgramName(GetCommandLineW());
    Length = PsTranslatedLength(Arguments);
    Translated = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Translated)
        return ERROR_NOT_ENOUGH_MEMORY;

    Status = PsTranslateArguments(Arguments, Translated, Length, File, ARRAYSIZE(File), &HasExecutionPolicy);
    if (Status != PsTranslateSuccess)
    {
        ConResPuts(StdErr, PsStatusMessage(Status));
        HeapFree(GetProcessHeap(), 0, Translated);
        return Status == PsTranslateBadPolicy ? 1 : (int)PS_COMMAND_LINE_ERROR;
    }

    if (File[0] && GetFileAttributesW(File) == INVALID_FILE_ATTRIBUTES)
    {
        ConResPrintf(StdErr, IDS_FILE_NOT_FOUND, File);
        HeapFree(GetProcessHeap(), 0, Translated);
        return (int)PS_COMMAND_LINE_ERROR;
    }

    if (!PsFindPwsh(Pwsh, ARRAYSIZE(Pwsh)))
    {
        ConResPuts(StdErr, IDS_NO_PWSH);
        HeapFree(GetProcessHeap(), 0, Translated);
        return 1;
    }

    Policy[0] = UNICODE_NULL;
    if (!HasExecutionPolicy && !GetEnvironmentVariableW(L"PSExecutionPolicyPreference", NULL, 0))
        PsGetExecutionPolicy(Policy, ARRAYSIZE(Policy));
    ExitCode = PsRun(Pwsh, Policy, Translated);
    HeapFree(GetProcessHeap(), 0, Translated);
    return (int)ExitCode;
}
