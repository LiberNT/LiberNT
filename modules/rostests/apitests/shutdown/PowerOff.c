/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that shutdown /p asks for a shutdown
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <strsafe.h>

static HANDLE hRestrictedToken;
static WCHAR szShutdown[MAX_PATH];

static BOOL TokenHasPrivilege(HANDLE hToken, LPCWSTR pszName)
{
    PTOKEN_PRIVILEGES pPrivileges;
    DWORD cbPrivileges = 0;
    LUID Luid;
    BOOL bFound = FALSE;
    DWORD i;

    if (!LookupPrivilegeValueW(NULL, pszName, &Luid))
        return FALSE;

    GetTokenInformation(hToken, TokenPrivileges, NULL, 0, &cbPrivileges);
    pPrivileges = HeapAlloc(GetProcessHeap(), 0, cbPrivileges);
    if (!pPrivileges)
        return FALSE;

    if (GetTokenInformation(hToken, TokenPrivileges, pPrivileges, cbPrivileges, &cbPrivileges))
    {
        for (i = 0; i < pPrivileges->PrivilegeCount; i++)
        {
            if (pPrivileges->Privileges[i].Luid.LowPart == Luid.LowPart &&
                pPrivileges->Privileges[i].Luid.HighPart == Luid.HighPart)
            {
                bFound = TRUE;
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, pPrivileges);
    return bFound;
}

static BOOL RunShutdown(LPCWSTR pszArgs, PDWORD pdwExitCode)
{
    WCHAR szCmd[MAX_PATH + 64];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;

    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" %s", szShutdown, pszArgs);
    if (!CreateProcessAsUserW(hRestrictedToken, NULL, szCmd, NULL, NULL, FALSE, 0,
                              NULL, NULL, &si, &pi))
    {
        return FALSE;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, pdwExitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return TRUE;
}

START_TEST(PowerOff)
{
    HANDLE hToken;
    DWORD dwShutdownExit = 0, dwPowerOffExit = 0;

    GetSystemDirectoryW(szShutdown, _countof(szShutdown));
    StringCchCatW(szShutdown, _countof(szShutdown), L"\\shutdown.exe");

    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY,
                          &hToken))
    {
        skip("OpenProcessToken failed %lu\n", GetLastError());
        return;
    }

    ok(CreateRestrictedToken(hToken, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL,
                             &hRestrictedToken),
       "CreateRestrictedToken failed %lu\n", GetLastError());
    CloseHandle(hToken);
    if (!hRestrictedToken)
        return;

    if (TokenHasPrivilege(hRestrictedToken, L"SeShutdownPrivilege"))
    {
        skip("The restricted token still holds the shutdown privilege\n");
        CloseHandle(hRestrictedToken);
        return;
    }

    ok(RunShutdown(L"/s /t 0", &dwShutdownExit), "Running shutdown /s failed %lu\n", GetLastError());
    ok(dwShutdownExit == ERROR_ACCESS_DENIED, "shutdown /s without the privilege exited with %lu\n", dwShutdownExit);

    if (dwShutdownExit != 0)
    {
        ok(RunShutdown(L"/p", &dwPowerOffExit), "Running shutdown /p failed %lu\n", GetLastError());
        ok(dwPowerOffExit == ERROR_PRIVILEGE_NOT_HELD, "shutdown /p without the privilege exited with %lu\n", dwPowerOffExit);
    }

    CloseHandle(hRestrictedToken);
}
