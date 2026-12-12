/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how shutdown fails without the shutdown privilege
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

static BOOL RunShutdown(LPCWSTR pszArgs, PDWORD pdwExitCode, PSTR pszOutput, DWORD cbOutput)
{
    WCHAR szCmd[MAX_PATH + 64];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    HANDLE hRead, hWrite;
    DWORD cbTotal = 0, cbRead;

    pszOutput[0] = ANSI_NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0))
        return FALSE;
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" %s", szShutdown, pszArgs);
    if (!CreateProcessAsUserW(hRestrictedToken, NULL, szCmd, NULL, NULL, TRUE, 0,
                              NULL, NULL, &si, &pi))
    {
        CloseHandle(hWrite);
        CloseHandle(hRead);
        return FALSE;
    }

    CloseHandle(hWrite);
    while (cbTotal < cbOutput - 1 &&
           ReadFile(hRead, pszOutput + cbTotal, cbOutput - 1 - cbTotal, &cbRead, NULL) && cbRead)
    {
        cbTotal += cbRead;
    }
    pszOutput[cbTotal] = ANSI_NULL;
    CloseHandle(hRead);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, pdwExitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return TRUE;
}

static VOID CheckOutput(LPCWSTR pszArgs, PCSTR pszOutput, DWORD dwError)
{
    CHAR szMessage[512], szExpected[600];
    DWORD cch;

    cch = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, dwError, 0,
                         szMessage, sizeof(szMessage), NULL);
    while (cch && (szMessage[cch - 1] == '\r' || szMessage[cch - 1] == '\n' || szMessage[cch - 1] == ' '))
        szMessage[--cch] = ANSI_NULL;
    StringCchPrintfA(szExpected, _countof(szExpected), "%s(%lu)\n", szMessage, dwError);
    if (strcmp(pszOutput, szExpected))
        StringCchPrintfA(szExpected, _countof(szExpected), "%s(%lu)\r\n", szMessage, dwError);
    ok(!strcmp(pszOutput, szExpected), "shutdown %ls printed '%s', expected '%s'\n", pszArgs, pszOutput, szExpected);
}

static VOID CheckFailure(LPCWSTR pszArgs, DWORD dwError)
{
    CHAR szOutput[1024];
    DWORD dwExit = 0;

    ok(RunShutdown(pszArgs, &dwExit, szOutput, sizeof(szOutput)), "Running shutdown %ls failed %lu\n", pszArgs, GetLastError());
    ok(dwExit == dwError, "shutdown %ls without the privilege exited with %lu\n", pszArgs, dwExit);
    CheckOutput(pszArgs, szOutput, dwError);
}

START_TEST(PowerOff)
{
    HANDLE hToken;
    DWORD dwShutdownExit = 0, dwPowerOffExit = 0;
    CHAR szOutput[1024];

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

    ok(RunShutdown(L"/s /t 0", &dwShutdownExit, szOutput, sizeof(szOutput)), "Running shutdown /s failed %lu\n", GetLastError());
    ok(dwShutdownExit == ERROR_ACCESS_DENIED, "shutdown /s without the privilege exited with %lu\n", dwShutdownExit);
    CheckOutput(L"/s /t 0", szOutput, ERROR_ACCESS_DENIED);

    if (dwShutdownExit != 0)
    {
        ok(RunShutdown(L"/p", &dwPowerOffExit, szOutput, sizeof(szOutput)), "Running shutdown /p failed %lu\n", GetLastError());
        ok(dwPowerOffExit == ERROR_PRIVILEGE_NOT_HELD, "shutdown /p without the privilege exited with %lu\n", dwPowerOffExit);
        CheckOutput(L"/p", szOutput, ERROR_PRIVILEGE_NOT_HELD);
    }

    CheckFailure(L"/r /t 0", ERROR_ACCESS_DENIED);
    CheckFailure(L"/s /t 30 /c x", ERROR_ACCESS_DENIED);
    CheckFailure(L"/a", ERROR_ACCESS_DENIED);

    CloseHandle(hRestrictedToken);
}
