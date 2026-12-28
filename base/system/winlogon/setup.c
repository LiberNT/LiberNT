/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Winlogon
 * FILE:            base/system/winlogon/setup.c
 * PURPOSE:         Setup support functions
 * PROGRAMMERS:     Eric Kohl
 */

/* INCLUDES *****************************************************************/

#include "winlogon.h"

/* FUNCTIONS ****************************************************************/

DWORD
GetSetupType(VOID)
{
    DWORD dwError;
    HKEY hKey;
    DWORD dwType;
    DWORD dwSize;
    DWORD dwSetupType;

    TRACE("GetSetupType()\n");

    /* Open key */
    dwError = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\Setup",
                            0,
                            KEY_QUERY_VALUE,
                            &hKey);
    if (dwError != ERROR_SUCCESS)
        return 0;

    /* Read key */
    dwSize = sizeof(DWORD);
    dwError = RegQueryValueExW(hKey,
                               L"SetupType",
                               NULL,
                               &dwType,
                               (LPBYTE)&dwSetupType,
                               &dwSize);

    /* Close key, and check if returned values are correct */
    RegCloseKey(hKey);
    if (dwError != ERROR_SUCCESS || dwType != REG_DWORD || dwSize != sizeof(DWORD))
        return 0;

    TRACE("GetSetupType() returns %lu\n", dwSetupType);
    return dwSetupType;
}


static
BOOL
IsMiniSetupCommandLine(
    _In_opt_ PCWSTR CommandLine)
{
    PCWSTR Ptr = CommandLine;
    BOOL HasMini = FALSE;

    if (!Ptr)
        return FALSE;

    while (*Ptr != UNICODE_NULL)
    {
        PCWSTR Start;
        SIZE_T Len;

        while (*Ptr == L' ' || *Ptr == L'\t')
            Ptr++;
        if (*Ptr == UNICODE_NULL)
            break;

        if (*Ptr == L'"')
        {
            Ptr++;
            Start = Ptr;
            while (*Ptr != UNICODE_NULL && *Ptr != L'"')
                Ptr++;
            Len = (SIZE_T)(Ptr - Start);
            if (*Ptr == L'"')
                Ptr++;
        }
        else
        {
            Start = Ptr;
            while (*Ptr != UNICODE_NULL && *Ptr != L' ' && *Ptr != L'\t')
                Ptr++;
            Len = (SIZE_T)(Ptr - Start);
        }

        if (Len == 5 && _wcsnicmp(Start, L"-mini", 5) == 0)
            HasMini = TRUE;
        else if ((Len == 9 && _wcsnicmp(Start, L"-newsetup", 9) == 0) ||
                 (Len == 7 && _wcsnicmp(Start, L"-target", 7) == 0))
            return FALSE;
    }

    return HasMini;
}

static
BOOL
HasPreinstallUserName(VOID)
{
    HKEY hKey;
    DWORD Type = 0;
    DWORD Size = 0;
    DWORD AllocSize = 0;
    PWSTR UserName = NULL;
    BOOL HasUser = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0,
                      KEY_QUERY_VALUE,
                      &hKey) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    if (RegQueryValueExW(hKey, L"DefaultUserName", NULL, &Type, NULL, &Size) == ERROR_SUCCESS &&
        Type == REG_SZ &&
        Size >= sizeof(WCHAR) &&
        Size <= 32768)
    {
        AllocSize = Size + sizeof(WCHAR);
        UserName = HeapAlloc(GetProcessHeap(), 0, AllocSize);
    }

    if (UserName != NULL)
    {
        DWORD ReadSize = AllocSize - sizeof(WCHAR);
        if (RegQueryValueExW(hKey, L"DefaultUserName", NULL, &Type, (LPBYTE)UserName, &ReadSize) == ERROR_SUCCESS &&
            Type == REG_SZ &&
            ReadSize >= sizeof(WCHAR) &&
            ReadSize <= AllocSize - sizeof(WCHAR))
        {
            UserName[ReadSize / sizeof(WCHAR)] = UNICODE_NULL;
            HasUser = (UserName[0] != UNICODE_NULL);
        }
        HeapFree(GetProcessHeap(), 0, UserName);
    }

    RegCloseKey(hKey);
    return HasUser;
}

static
BOOL
IsMiniSetupMode(VOID)
{
    HKEY hKey;
    DWORD Type = 0;
    DWORD Size = 0;
    DWORD AllocSize = 0;
    PWSTR CmdLine = NULL;
    BOOL Mini = FALSE;

    if (GetSetupType() == 0)
        return FALSE;

    /* Preinstalled images run setup -mini to create the initial user account,
     * clear SetupType, and hand off via WL_WM_SETUP_DONE to normal user logon.
     * Keep live-mode handling exclusively for setups that stay in a SYSTEM shell. */
    if (HasPreinstallUserName())
        return FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return FALSE;

    if (RegQueryValueExW(hKey, L"CmdLine", NULL, &Type, NULL, &Size) == ERROR_SUCCESS &&
        (Type == REG_SZ || Type == REG_EXPAND_SZ) &&
        Size >= sizeof(WCHAR) &&
        Size <= 32768)
    {
        AllocSize = Size + sizeof(WCHAR);
        CmdLine = HeapAlloc(GetProcessHeap(), 0, AllocSize);
    }

    if (CmdLine != NULL)
    {
        DWORD ReadSize = AllocSize - sizeof(WCHAR);
        if (RegQueryValueExW(hKey, L"CmdLine", NULL, &Type, (LPBYTE)CmdLine, &ReadSize) == ERROR_SUCCESS &&
            (Type == REG_SZ || Type == REG_EXPAND_SZ) &&
            ReadSize <= AllocSize - sizeof(WCHAR))
        {
            CmdLine[ReadSize / sizeof(WCHAR)] = UNICODE_NULL;
            Mini = IsMiniSetupCommandLine(CmdLine);
        }
        HeapFree(GetProcessHeap(), 0, CmdLine);
    }

    RegCloseKey(hKey);
    return Mini;
}

BOOL
IsLiveSystem(VOID)
{
    PWSTR Options = NULL, Option, Next;
    DWORD Type = 0, Size = 0, AllocSize = 0;
    BOOL Live = FALSE;
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_QUERY_VALUE, &hKey) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, NULL, &Size) == ERROR_SUCCESS &&
            Type == REG_SZ &&
            Size >= sizeof(WCHAR) &&
            Size <= 32768)
        {
            AllocSize = Size + sizeof(WCHAR);
            Options = HeapAlloc(GetProcessHeap(), 0, AllocSize);
        }
        if (Options != NULL)
        {
            DWORD ReadSize = AllocSize - sizeof(WCHAR);
            if (RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, (LPBYTE)Options, &ReadSize) == ERROR_SUCCESS &&
                Type == REG_SZ &&
                ReadSize <= AllocSize - sizeof(WCHAR))
            {
                Options[ReadSize / sizeof(WCHAR)] = UNICODE_NULL;
                for (Option = Options; Option && !Live; Option = Next)
                {
                    Next = wcschr(Option, L' ');
                    if (Next)
                        *Next++ = UNICODE_NULL;
                    Live = (_wcsicmp(Option, L"MININT") == 0);
                }
            }
            HeapFree(GetProcessHeap(), 0, Options);
        }
        RegCloseKey(hKey);
    }

    if (!Live)
        Live = IsMiniSetupMode();

    TRACE("IsLiveSystem() returns %d\n", Live);
    return Live;
}


static
DWORD
WINAPI
RunSetupThreadProc(
    IN LPVOID lpParameter)
{
    PROCESS_INFORMATION ProcessInformation;
    STARTUPINFOW StartupInfo;
    WCHAR Shell[MAX_PATH];
    WCHAR CommandLine[MAX_PATH];
    BOOL Result;
    DWORD dwError;
    HKEY hKey;
    DWORD dwType;
    DWORD dwSize;
    DWORD dwExitCode;

    TRACE("RunSetup() called\n");

    /* Open key */
    dwError = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\Setup",
                            0,
                            KEY_QUERY_VALUE,
                            &hKey);
    if (dwError != ERROR_SUCCESS)
        return FALSE;

    /* Read key */
    dwSize = sizeof(Shell);
    dwError = RegQueryValueExW(hKey,
                               L"CmdLine",
                               NULL,
                               &dwType,
                               (LPBYTE)Shell,
                               &dwSize);
    RegCloseKey(hKey);
    if (dwError != ERROR_SUCCESS)
        return FALSE;

    /* Finish string */
    Shell[dwSize / sizeof(WCHAR)] = UNICODE_NULL;

    /* Expand string (if applicable) */
    if (dwType == REG_EXPAND_SZ)
        ExpandEnvironmentStringsW(Shell, CommandLine, ARRAYSIZE(CommandLine));
    else if (dwType == REG_SZ)
        wcscpy(CommandLine, Shell);
    else
        return FALSE;

    TRACE("Should run '%s' now\n", debugstr_w(CommandLine));

    SwitchDesktop(WLSession->ApplicationDesktop);
    RemoveStatusMessage(WLSession);

    /* Start process */
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpReserved = NULL;
    StartupInfo.lpDesktop = L"WinSta0\\Default";
    StartupInfo.lpTitle = NULL;
    StartupInfo.dwFlags = 0;
    StartupInfo.cbReserved2 = 0;
    StartupInfo.lpReserved2 = 0;

    Result = CreateProcessW(NULL,
                            CommandLine,
                            NULL,
                            NULL,
                            FALSE,
                            DETACHED_PROCESS,
                            NULL,
                            NULL,
                            &StartupInfo,
                            &ProcessInformation);
    if (!Result)
    {
        TRACE("Failed to run setup process\n");
        SwitchDesktop(WLSession->WinlogonDesktop);
        return FALSE;
    }

    /* Wait for process termination */
    WaitForSingleObject(ProcessInformation.hProcess, INFINITE);

    Result = GetExitCodeProcess(ProcessInformation.hProcess, &dwExitCode);

    /* Close handles */
    CloseHandle(ProcessInformation.hThread);
    CloseHandle(ProcessInformation.hProcess);

    /* The live system has no logon: its setup exits once it has started the shell */
    if (WLSession->LiveSystem && Result && dwExitCode == ERROR_SUCCESS)
        ReportBootOk();

    // SwitchDesktop(WLSession->WinlogonDesktop);

    if (GetSetupType() == 0)
        PostMessageW(WLSession->SASWindow, WL_WM_SETUP_DONE, 0, 0);

    TRACE ("RunSetup() done\n");

    return TRUE;
}


BOOL
RunSetup(VOID)
{
    HANDLE hThread;

    hThread = CreateThread(NULL,
                           0,
                           RunSetupThreadProc,
                           NULL,
                           0,
                           NULL);
    if (hThread != NULL)
        CloseHandle(hThread);

    return hThread != NULL;
}

/* EOF */
