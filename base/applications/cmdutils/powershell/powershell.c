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
#include <sddl.h>
#include <strsafe.h>
#include <conutils.h>

#include "pscmdline.h"
#include "pssettings.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

#define PS_COMMAND_LINE_ERROR 0xFFFD0000
#define PS_MAXIMUM_SETTINGS_SIZE (1024 * 1024)
#define PS_POLICY_LENGTH 64

static const WCHAR PsPolicyKeyName[] = L"SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell";

static WCHAR PsSettingsPath[MAX_PATH];
static WCHAR PsMachinePolicy[PS_POLICY_LENGTH];
static BOOLEAN PsMachinePolicyWritable;
static SRWLOCK PsSettingsLock = SRWLOCK_INIT;
static BOOLEAN PsSettingsActive;
static BOOLEAN PsSettingsClosed;
static HANDLE PsJob;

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
PsFindInstalledPwsh(
    _Out_writes_z_(PathLength) PWSTR Path,
    _In_ DWORD PathLength)
{
    HKEY Versions;
    WCHAR Name[64];
    WCHAR Version[64];
    DWORD Index;
    DWORD Length;
    DWORD Size;
    LONG Error;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\PowerShellCore\\InstalledVersions", 0,
                      KEY_READ, &Versions) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    for (Index = 0; !Found; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(Versions, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        Size = sizeof(Version);
        if (RegGetValueW(Versions, Name, L"SemanticVersion", RRF_RT_REG_SZ, NULL, Version, &Size) != ERROR_SUCCESS ||
            wcschr(Version, L'-'))
        {
            continue;
        }
        Size = PathLength * sizeof(WCHAR);
        if (RegGetValueW(Versions, Name, L"InstallLocation", RRF_RT_REG_SZ, NULL, Path, &Size) != ERROR_SUCCESS || !Path[0])
            continue;
        if (Path[wcslen(Path) - 1] != L'\\' && FAILED(StringCchCatW(Path, PathLength, L"\\")))
            continue;
        Found = SUCCEEDED(StringCchCatW(Path, PathLength, L"pwsh.exe")) &&
                GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
    }
    RegCloseKey(Versions);
    return Found;
}

static BOOL
PsFindPwsh(
    _Out_writes_z_(PathLength) PWSTR Path,
    _In_ DWORD PathLength)
{
    PWSTR PathList;
    DWORD PathListLength;
    DWORD Length;

    if (PsFindInstalledPwsh(Path, PathLength) ||
        PsFindPwshInView(0, Path, PathLength) ||
        PsFindPwshInView(RRF_SUBKEY_WOW6464KEY, Path, PathLength))
    {
        return TRUE;
    }

    /* Without a path of its own, SearchPathW also looks in the current folder, where anybody may have put a pwsh.exe. */
    PathListLength = GetEnvironmentVariableW(L"Path", NULL, 0);
    if (!PathListLength)
        return FALSE;
    PathList = HeapAlloc(GetProcessHeap(), 0, PathListLength * sizeof(WCHAR));
    if (!PathList)
        return FALSE;
    Length = GetEnvironmentVariableW(L"Path", PathList, PathListLength);
    if (Length && Length < PathListLength)
        Length = SearchPathW(PathList, L"pwsh.exe", NULL, PathLength, Path, NULL);
    else
        Length = 0;
    HeapFree(GetProcessHeap(), 0, PathList);
    return Length != 0 && Length < PathLength;
}

static VOID
PsGetRegistryPolicy(
    _In_ HKEY Root,
    _Out_writes_z_(PS_POLICY_LENGTH) PWSTR Policy)
{
    DWORD Size = PS_POLICY_LENGTH * sizeof(WCHAR);

    if (RegGetValueW(Root, PsPolicyKeyName, L"ExecutionPolicy", RRF_RT_REG_SZ, NULL, Policy, &Size) != ERROR_SUCCESS ||
        !PsIsExecutionPolicy(Policy))
    {
        Policy[0] = UNICODE_NULL;
    }
}

static PSTR
PsReadFile(
    _In_ PCWSTR Path,
    _Out_ PDWORD Length)
{
    HANDLE File;
    LARGE_INTEGER Size;
    PSTR Data = NULL;

    *Length = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    if (GetFileSizeEx(File, &Size) && Size.QuadPart > 0 && Size.QuadPart <= PS_MAXIMUM_SETTINGS_SIZE)
    {
        Data = HeapAlloc(GetProcessHeap(), 0, Size.LowPart);
        if (Data && (!ReadFile(File, Data, Size.LowPart, Length, NULL) || *Length != Size.LowPart))
        {
            HeapFree(GetProcessHeap(), 0, Data);
            Data = NULL;
        }
    }
    CloseHandle(File);
    return Data;
}

static PSTR
PsBuildSettings(
    _In_ PCWSTR Pwsh,
    _Out_ PSIZE_T Length)
{
    WCHAR Path[MAX_PATH];
    PWSTR Name;
    PSTR Installed = NULL;
    DWORD InstalledLength = 0;
    PSTR Settings;
    SIZE_T Size;

    if (SUCCEEDED(StringCchCopyW(Path, ARRAYSIZE(Path), Pwsh)) &&
        (Name = wcsrchr(Path, L'\\')) != NULL)
    {
        Name[1] = UNICODE_NULL;
        if (SUCCEEDED(StringCchCatW(Path, ARRAYSIZE(Path), L"powershell.config.json")))
            Installed = PsReadFile(Path, &InstalledLength);
    }

    Size = InstalledLength + PS_SETTINGS_OVERHEAD;
    Settings = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Settings &&
        (!Installed || !PsWriteSettingsPolicy(Installed, InstalledLength, PsMachinePolicy, Settings, Size, Length)) &&
        !PsWriteSettingsPolicy("{}", 2, PsMachinePolicy, Settings, Size, Length))
    {
        ASSERT(FALSE);
        HeapFree(GetProcessHeap(), 0, Settings);
        Settings = NULL;
    }
    if (Installed)
        HeapFree(GetProcessHeap(), 0, Installed);
    return Settings;
}

static BOOL
PsCreateSettingsFile(
    _In_ PCWSTR Pwsh)
{
    WCHAR Folder[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    HANDLE File = INVALID_HANDLE_VALUE;
    HKEY Key;
    PSTR Settings;
    SIZE_T Length;
    DWORD Written;
    DWORD FolderLength;
    DWORD Error;
    ULONG Index;
    BOOL Success;

    ASSERT(!PsSettingsActive);
    if (PsSettingsClosed)
        return FALSE;

    PsMachinePolicyWritable = RegOpenKeyExW(HKEY_LOCAL_MACHINE, PsPolicyKeyName, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS;
    if (PsMachinePolicyWritable)
    {
        RegCloseKey(Key);
        FolderLength = GetWindowsDirectoryW(Folder, ARRAYSIZE(Folder));
        if (!FolderLength || FolderLength >= ARRAYSIZE(Folder) || FAILED(StringCchCatW(Folder, ARRAYSIZE(Folder), L"\\Temp\\")))
            return FALSE;
    }
    else
    {
        FolderLength = GetTempPathW(ARRAYSIZE(Folder), Folder);
        if (!FolderLength || FolderLength >= ARRAYSIZE(Folder))
            return FALSE;
    }

    Settings = PsBuildSettings(Pwsh, &Length);
    if (!Settings)
        return FALSE;
    if (PsMachinePolicyWritable &&
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)", SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        DPRINT1("Building the security descriptor failed with %lu\n", GetLastError());
        HeapFree(GetProcessHeap(), 0, Settings);
        return FALSE;
    }
    ASSERT(!PsMachinePolicyWritable || Attributes.lpSecurityDescriptor);
    for (Index = 0; Index < 100 && File == INVALID_HANDLE_VALUE; Index++)
    {
        if (FAILED(StringCchPrintfW(PsSettingsPath, ARRAYSIZE(PsSettingsPath), L"%spowershell-%lu-%lu.json",
                                    Folder, GetCurrentProcessId(), Index)))
        {
            break;
        }
        File = CreateFileW(PsSettingsPath, GENERIC_WRITE, 0, &Attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            break;
    }
    Error = GetLastError();
    LocalFree(Attributes.lpSecurityDescriptor);
    if (File == INVALID_HANDLE_VALUE)
    {
        DPRINT1("Creating %S failed with %lu\n", PsSettingsPath, Error);
        HeapFree(GetProcessHeap(), 0, Settings);
        return FALSE;
    }

    Success = WriteFile(File, Settings, (DWORD)Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    HeapFree(GetProcessHeap(), 0, Settings);
    if (Success && !PsMachinePolicyWritable)
        Success = SetFileAttributesW(PsSettingsPath, FILE_ATTRIBUTE_READONLY);
    if (!Success)
    {
        DeleteFileW(PsSettingsPath);
        return FALSE;
    }
    PsSettingsActive = TRUE;
    return TRUE;
}

static BOOL
PsOpenSettingsFile(
    _In_ PCWSTR Pwsh)
{
    BOOL Success;

    AcquireSRWLockExclusive(&PsSettingsLock);
    Success = PsCreateSettingsFile(Pwsh);
    ASSERT(!Success || PsSettingsActive);
    ReleaseSRWLockExclusive(&PsSettingsLock);
    return Success;
}

static VOID
PsStoreSettingsFile(VOID)
{
    WCHAR Policy[PS_POLICY_LENGTH];
    PSTR Settings;
    DWORD Length;
    HKEY Key;
    LONG Error;

    ASSERT(PsSettingsActive);
    if (PsMachinePolicyWritable && (Settings = PsReadFile(PsSettingsPath, &Length)) != NULL)
    {
        if (PsReadSettingsPolicy(Settings, Length, Policy, ARRAYSIZE(Policy)) && _wcsicmp(Policy, PsMachinePolicy) &&
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, PsPolicyKeyName, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
        {
            if (Policy[0])
            {
                Error = RegSetValueExW(Key, L"ExecutionPolicy", 0, REG_SZ, (const BYTE *)Policy,
                                       (DWORD)((wcslen(Policy) + 1) * sizeof(WCHAR)));
            }
            else
            {
                Error = RegDeleteValueW(Key, L"ExecutionPolicy");
            }
            if (Error != ERROR_SUCCESS)
                DPRINT1("Storing the execution policy '%S' failed with %ld\n", Policy, Error);
            RegCloseKey(Key);
        }
        HeapFree(GetProcessHeap(), 0, Settings);
    }
    if (!PsMachinePolicyWritable)
        SetFileAttributesW(PsSettingsPath, FILE_ATTRIBUTE_NORMAL);
    if (!DeleteFileW(PsSettingsPath))
        DPRINT1("Deleting %S failed with %lu\n", PsSettingsPath, GetLastError());
}

static VOID
PsCloseSettingsFile(VOID)
{
    AcquireSRWLockExclusive(&PsSettingsLock);
    if (PsSettingsActive)
        PsStoreSettingsFile();
    PsSettingsActive = FALSE;
    PsSettingsClosed = TRUE;
    ReleaseSRWLockExclusive(&PsSettingsLock);
}

static BOOL
PsSetJobLimits(
    _In_ HANDLE Job,
    _In_ DWORD Limits)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Information;

    ZeroMemory(&Information, sizeof(Information));
    Information.BasicLimitInformation.LimitFlags = Limits;
    return SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Information, sizeof(Information));
}

static BOOL
WINAPI
PsCtrlHandler(
    _In_ DWORD CtrlType)
{
    if (CtrlType == CTRL_C_EVENT || CtrlType == CTRL_BREAK_EVENT)
        return TRUE;
    /* PowerShell gets the event too and may still run its exit handlers when this process is gone. */
    if (PsJob && !PsSetJobLimits(PsJob, JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK))
        DPRINT1("Releasing PowerShell from its job failed with %lu\n", GetLastError());
    PsCloseSettingsFile();
    return FALSE;
}

/* Windows PowerShell is a single process: PowerShell 7 must not outlive this one, the programs it starts may. */
static VOID
PsCreateJob(VOID)
{
    HANDLE Job = CreateJobObjectW(NULL, NULL);

    ASSERT(!PsJob);
    if (Job && !PsSetJobLimits(Job, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK))
    {
        CloseHandle(Job);
        Job = NULL;
    }
    if (!Job)
        DPRINT1("Creating the job failed with %lu\n", GetLastError());
    PsJob = Job;
}

static BOOL
PsStartInJob(
    _In_ PCWSTR Pwsh,
    _Inout_ PWSTR CommandLine,
    _In_ const STARTUPINFOW *StartupInfo,
    _Out_ PROCESS_INFORMATION *ProcessInfo)
{
    STARTUPINFOEXW Extended;
    SIZE_T Size = 0;
    BOOL Success = FALSE;

    if (!PsJob)
        return FALSE;
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Extended.StartupInfo = *StartupInfo;
    Extended.StartupInfo.cb = sizeof(Extended);
    Extended.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Extended.lpAttributeList)
        return FALSE;
    if (InitializeProcThreadAttributeList(Extended.lpAttributeList, 1, 0, &Size))
    {
        Success = UpdateProcThreadAttribute(Extended.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &PsJob, sizeof(PsJob),
                                            NULL, NULL) &&
                  CreateProcessW(Pwsh, CommandLine, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                 &Extended.StartupInfo, ProcessInfo);
        if (!Success)
            DPRINT1("Starting PowerShell in a job failed with %lu\n", GetLastError());
        DeleteProcThreadAttributeList(Extended.lpAttributeList);
    }
    HeapFree(GetProcessHeap(), 0, Extended.lpAttributeList);
    return Success;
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
    PCWSTR Settings = PsSettingsActive ? PsSettingsPath : L"";

    Length = wcslen(Pwsh) + wcslen(Settings) + wcslen(Policy) + wcslen(Arguments) + 48;
    CommandLine = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!CommandLine)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (FAILED(StringCchPrintfW(CommandLine, Length, L"\"%s\"%s%s%s%s%s %s", Pwsh,
                                Settings[0] ? L" -SettingsFile \"" : L"", Settings, Settings[0] ? L"\"" : L"",
                                Policy[0] ? L" -ExecutionPolicy " : L"", Policy, Arguments)))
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

    PsCreateJob();
    if (!PsStartInJob(Pwsh, CommandLine, &StartupInfo, &ProcessInfo) &&
        !CreateProcessW(Pwsh, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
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
    WCHAR Policy[PS_POLICY_LENGTH];
    PCWSTR Arguments;
    BOOLEAN HasExecutionPolicy;
    PWSTR Translated;
    SIZE_T Length;
    PS_TRANSLATE_STATUS Status;
    DWORD Attributes;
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

    Attributes = File[0] ? GetFileAttributesW(File) : 0;
    if (Attributes == INVALID_FILE_ATTRIBUTES || (Attributes & FILE_ATTRIBUTE_DIRECTORY))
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

    if (!SetConsoleCtrlHandler(PsCtrlHandler, TRUE))
        DPRINT1("SetConsoleCtrlHandler failed with %lu\n", GetLastError());
    PsGetRegistryPolicy(HKEY_LOCAL_MACHINE, PsMachinePolicy);
    PsGetRegistryPolicy(HKEY_CURRENT_USER, Policy);
    if (!PsOpenSettingsFile(Pwsh) && !Policy[0])
        StringCchCopyW(Policy, ARRAYSIZE(Policy), PsMachinePolicy[0] ? PsMachinePolicy : L"Restricted");
    if (HasExecutionPolicy || GetEnvironmentVariableW(L"PSExecutionPolicyPreference", NULL, 0))
        Policy[0] = UNICODE_NULL;
    ExitCode = PsRun(Pwsh, Policy, Translated);
    PsCloseSettingsFile();
    HeapFree(GetProcessHeap(), 0, Translated);
    return (int)ExitCode;
}
