/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pins the exact cacls /s SDDL output form against Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * Windows 11 reference rows (throwaway-overlay black box, host DESKTOP-EKAA8K3):
 *   mkdir700-style fixture directory with the DACL written explicitly:
 *     cacls <dir> /s -> <dir> "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)"
 *   The line is <path as passed> SPACE "SDDL" CRLF; exit code 0.
 *   Unlike the default view, /s does not skip directories.
 */
#include <apitest.h>
#include <winbase.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

static WCHAR szCacls[MAX_PATH];

/* The DACL the fixture objects carry, as both input and expected output */
static const WCHAR szFixtureSddl[] =
    L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)";

static BOOL ApplyFixtureDacl(LPCWSTR pszPath)
{
    PSECURITY_DESCRIPTOR pSD = NULL;
    PACL pDacl = NULL;
    BOOL bPresent = FALSE, bDefaulted = FALSE;
    DWORD dwRet;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            szFixtureSddl, SDDL_REVISION_1, &pSD, NULL))
        return FALSE;
    if (!GetSecurityDescriptorDacl(pSD, &bPresent, &pDacl, &bDefaulted) || !bPresent)
    {
        LocalFree(pSD);
        return FALSE;
    }
    dwRet = SetNamedSecurityInfoW((LPWSTR)pszPath, SE_FILE_OBJECT,
                                  DACL_SECURITY_INFORMATION |
                                  PROTECTED_DACL_SECURITY_INFORMATION,
                                  NULL, NULL, pDacl, NULL);
    LocalFree(pSD);
    return dwRet == ERROR_SUCCESS;
}

/* Run "<cacls> <args>" capturing stdout; returns the process exit code or -1 */
static DWORD RunCaclsCapture(LPCWSTR pszArgs, LPSTR pszOut, SIZE_T cbOut)
{
    WCHAR szCmd[MAX_PATH * 2];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hPipeRead = NULL, hPipeWrite = NULL;
    DWORD dwRc = (DWORD)-1, dwTotal = 0;
    BOOL ret;

    pszOut[0] = '\0';
    if (!CreatePipe(&hPipeRead, &hPipeWrite, &sa, 0))
        return (DWORD)-1;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hPipeWrite;
    si.hStdError = hPipeWrite;

    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" %s", szCacls, pszArgs);
    ret = CreateProcessW(NULL, szCmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    CloseHandle(hPipeWrite);
    if (!ret)
    {
        CloseHandle(hPipeRead);
        return (DWORD)-1;
    }
    for (;;)
    {
        DWORD dwRead = 0;
        if (!ReadFile(hPipeRead, pszOut + dwTotal, (DWORD)(cbOut - 1 - dwTotal), &dwRead, NULL) ||
            dwRead == 0)
            break;
        dwTotal += dwRead;
        if (dwTotal + 1 >= cbOut)
            break;
    }
    pszOut[dwTotal] = '\0';
    WaitForSingleObject(pi.hProcess, 15000);
    GetExitCodeProcess(pi.hProcess, &dwRc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hPipeRead);
    return dwRc;
}

START_TEST(SddlOutput)
{
    WCHAR szTemp[MAX_PATH];
    WCHAR szDir[MAX_PATH];
    WCHAR szFile[MAX_PATH];
    WCHAR szExpect[MAX_PATH * 2];
    WCHAR szArgs[MAX_PATH * 2];
    CHAR szOut[4096];
    CHAR szExpectA[MAX_PATH * 2];
    HANDLE hFile;
    DWORD dwRc;
    SIZE_T len;

    if (!GetTempPathW(_countof(szTemp), szTemp))
    {
        skip("no temp path\n");
        return;
    }
    StringCchPrintfW(szDir, _countof(szDir), L"%scaclsd%x", szTemp, GetCurrentProcessId());
    if (!CreateDirectoryW(szDir, NULL))
    {
        skip("cannot create temp dir (%lu)\n", GetLastError());
        return;
    }
    StringCchPrintfW(szFile, _countof(szFile), L"%s\\f1.txt", szDir);
    hFile = CreateFileW(szFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        skip("cannot create temp file (%lu)\n", GetLastError());
        RemoveDirectoryW(szDir);
        return;
    }
    CloseHandle(hFile);

    if (!GetModuleFileNameW(NULL, szCacls, _countof(szCacls)))
    {
        skip("no module path\n");
        goto Cleanup;
    }
    /* cacls.exe sits next to the test binary in the rostests layout */
    {
        LPWSTR pSlash = wcsrchr(szCacls, L'\\');
        if (pSlash)
            StringCchCopyW(pSlash + 1, _countof(szCacls) - (pSlash + 1 - szCacls), L"cacls.exe");
    }
    if (GetFileAttributesW(szCacls) == INVALID_FILE_ATTRIBUTES)
    {
        /* Not next to the test binary: Windows keeps cacls in system32 */
        if (!GetSystemDirectoryW(szCacls, _countof(szCacls)))
        {
            skip("no system directory\n");
            goto Cleanup;
        }
        StringCchCatW(szCacls, _countof(szCacls), L"\\cacls.exe");
        if (GetFileAttributesW(szCacls) == INVALID_FILE_ATTRIBUTES)
        {
            skip("cacls.exe not found\n");
            goto Cleanup;
        }
    }

    ok(ApplyFixtureDacl(szDir), "cannot write the fixture DACL on the dir (%lu)\n", GetLastError());
    ok(ApplyFixtureDacl(szFile), "cannot write the fixture DACL on the file (%lu)\n", GetLastError());

    /*
     * Directory: /s prints it instead of skipping it. The expectation is
     * byte-exact: the path as passed, one space, the quoted SDDL, CRLF.
     */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /s", szDir);
    dwRc = RunCaclsCapture(szArgs, szOut, sizeof(szOut));
    ok(dwRc == 0, "cacls dir /s exit code %lu\n", dwRc);
    StringCchPrintfW(szExpect, _countof(szExpect), L"%s \"%s\"\r\n", szDir, szFixtureSddl);
    len = WideCharToMultiByte(CP_OEMCP, 0, szExpect, -1, szExpectA, sizeof(szExpectA), NULL, NULL);
    if (len == 0)
        WideCharToMultiByte(CP_ACP, 0, szExpect, -1, szExpectA, sizeof(szExpectA), NULL, NULL);
    ok(!strcmp(szOut, szExpectA), "cacls dir /s output mismatch:\n  got [%s]\n  exp [%s]\n",
       szOut, szExpectA);

    /* File: same shape */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /s", szFile);
    dwRc = RunCaclsCapture(szArgs, szOut, sizeof(szOut));
    ok(dwRc == 0, "cacls file /s exit code %lu\n", dwRc);
    StringCchPrintfW(szExpect, _countof(szExpect), L"%s \"%s\"\r\n", szFile, szFixtureSddl);
    len = WideCharToMultiByte(CP_OEMCP, 0, szExpect, -1, szExpectA, sizeof(szExpectA), NULL, NULL);
    if (len == 0)
        WideCharToMultiByte(CP_ACP, 0, szExpect, -1, szExpectA, sizeof(szExpectA), NULL, NULL);
    ok(!strcmp(szOut, szExpectA), "cacls file /s output mismatch:\n  got [%s]\n  exp [%s]\n",
       szOut, szExpectA);

    /* Regression: without /s the default view must not print the quoted SDDL line */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\"", szFile);
    dwRc = RunCaclsCapture(szArgs, szOut, sizeof(szOut));
    ok(dwRc == 0, "cacls file exit code %lu\n", dwRc);
    ok(strstr(szOut, "\"D:P(A;OICI;FA;;;SY)") == NULL,
       "default view prints the SDDL line: [%s]\n", szOut);

Cleanup:
    DeleteFileW(szFile);
    RemoveDirectoryW(szDir);
}
