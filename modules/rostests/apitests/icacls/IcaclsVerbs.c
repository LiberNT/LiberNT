/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pins icacls verbs against Windows 11, checked per check
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * Windows 11 reference rows (throwaway-overlay black box, host DESKTOP-EKAA8K3):
 *   display of an object carrying D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW):
 *       <path>
 *           NT AUTHORITY\SYSTEM:(OI)(CI)(F)
 *           BUILTIN\Administrators:(OI)(CI)(F)
 *           OWNER RIGHTS:(OI)(CI)(F)
 *       (blank line, then the localized "Successfully processed 1 files" footer)
 *   icacls <f> /grant *S-1-1-0:R        -> exit 0, DACL gains (A;;0x120089;;;WD)
 *   icacls <f> /deny *S-1-5-7:W         -> exit 0, deny ACE first, mask 0x120116
 *   icacls <f> /remove *S-1-1-0         -> exit 0, grant ACE gone
 *   icacls <missing>                    -> exit 2
 *   Non-existing names unresolvable on the machine yield exit 1332; the test
 *   therefore uses *SID forms exclusively, which are locale-independent.
 */
#include <apitest.h>
#include <winbase.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

#define ICACLS_OK            0
#define ICACLS_FILE_NOTFOUND 2

#define MASK_READ  0x00120089  /* FILE_GENERIC_READ: what icacls writes for R */
#define MASK_WRITE 0x00120116  /* FILE_GENERIC_WRITE: what icacls writes for W */

static WCHAR szIcacls[MAX_PATH];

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

/* Run "<icacls> <args>" capturing stdout+stderr; returns the exit code or -1 */
static DWORD RunIcacls(LPCWSTR pszArgs, LPSTR pszOut, SIZE_T cbOut)
{
    WCHAR szCmd[MAX_PATH * 2];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE hPipeRead = NULL, hPipeWrite = NULL;
    DWORD dwRc = (DWORD)-1, dwTotal = 0;
    BOOL ret;

    if (pszOut) pszOut[0] = '\0';
    if (!CreatePipe(&hPipeRead, &hPipeWrite, &sa, 0))
        return (DWORD)-1;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hPipeWrite;
    si.hStdError = hPipeWrite;

    StringCchPrintfW(szCmd, _countof(szCmd), L"\"%s\" %s", szIcacls, pszArgs);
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
        if (!pszOut ||
            !ReadFile(hPipeRead, pszOut + dwTotal, (DWORD)(cbOut - 1 - dwTotal), &dwRead, NULL) ||
            dwRead == 0)
        {
            /* drain so the child cannot block on a full pipe */
            CHAR buf[256];
            while (ReadFile(hPipeRead, buf, sizeof(buf), &dwRead, NULL) && dwRead)
                ;
            break;
        }
        dwTotal += dwRead;
        if (dwTotal + 1 >= cbOut)
            break;
    }
    if (pszOut) pszOut[dwTotal] = '\0';
    WaitForSingleObject(pi.hProcess, 15000);
    GetExitCodeProcess(pi.hProcess, &dwRc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hPipeRead);
    return dwRc;
}

/*
 * Look for an ACE for the given SID in the object's DACL.
 * Returns the ACE type/mask/flags through out params, or FALSE if absent.
 */
static BOOL FindAce(LPCWSTR pszPath, LPCWSTR pszSidStr,
                    LPBYTE pType, LPDWORD pMask, LPBYTE pFlags, DWORD *pIndex)
{
    PSECURITY_DESCRIPTOR pSD = NULL;
    PACL pDacl = NULL;
    PSID pSid = NULL;
    DWORD i;
    BOOL bFound = FALSE;

    if (!ConvertStringSidToSidW(pszSidStr, &pSid))
        return FALSE;
    if (GetNamedSecurityInfoW((LPWSTR)pszPath, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              NULL, NULL, &pDacl, NULL, &pSD) != ERROR_SUCCESS)
    {
        LocalFree(pSid);
        return FALSE;
    }
    for (i = 0; i < pDacl->AceCount; i++)
    {
        PACCESS_ALLOWED_ACE pAce;
        if (!GetAce(pDacl, i, (PVOID*)&pAce))
            continue;
        if ((pAce->Header.AceType == ACCESS_ALLOWED_ACE_TYPE ||
             pAce->Header.AceType == ACCESS_DENIED_ACE_TYPE) &&
            EqualSid(&pAce->SidStart, pSid))
        {
            *pType = pAce->Header.AceType;
            *pMask = pAce->Mask;
            *pFlags = pAce->Header.AceFlags;
            if (pIndex) *pIndex = i;
            bFound = TRUE;
            break;
        }
    }
    LocalFree(pSD);
    LocalFree(pSid);
    return bFound;
}

START_TEST(IcaclsVerbs)
{
    WCHAR szTemp[MAX_PATH];
    WCHAR szDir[MAX_PATH];
    WCHAR szFile[MAX_PATH];
    WCHAR szArgs[MAX_PATH * 2];
    CHAR szOut[8192];
    HANDLE hFile;
    DWORD dwRc;
    BYTE bType = 0, bFlags = 0;
    DWORD dwMask = 0, dwIndex = 0;

    if (!GetTempPathW(_countof(szTemp), szTemp))
    {
        skip("no temp path\n");
        return;
    }
    StringCchPrintfW(szDir, _countof(szDir), L"%sicaclsd%x", szTemp, GetCurrentProcessId());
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

    if (!GetModuleFileNameW(NULL, szIcacls, _countof(szIcacls)))
    {
        skip("no module path\n");
        goto Cleanup;
    }
    {
        LPWSTR pSlash = wcsrchr(szIcacls, L'\\');
        if (pSlash)
            StringCchCopyW(pSlash + 1, _countof(szIcacls) - (pSlash + 1 - szIcacls), L"icacls.exe");
    }
    if (GetFileAttributesW(szIcacls) == INVALID_FILE_ATTRIBUTES)
    {
        /* Not next to the test binary: Windows keeps icacls in system32 */
        if (!GetSystemDirectoryW(szIcacls, _countof(szIcacls)))
        {
            skip("no system directory\n");
            goto Cleanup;
        }
        StringCchCatW(szIcacls, _countof(szIcacls), L"\\icacls.exe");
        if (GetFileAttributesW(szIcacls) == INVALID_FILE_ATTRIBUTES)
        {
            skip("icacls.exe not found\n");
            goto Cleanup;
        }
    }

    ok(ApplyFixtureDacl(szDir), "cannot write fixture DACL on dir (%lu)\n", GetLastError());
    ok(ApplyFixtureDacl(szFile), "cannot write fixture DACL on file (%lu)\n", GetLastError());

    /* 1. missing file -> exit 2 */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\\nosuchfile.xyz\"", szDir);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_FILE_NOTFOUND, "icacls missing file: exit %lu, expected 2\n", dwRc);

    /* 2. display: rc 0, path line plus ACE rows in the <name>:(flags)(perms) shape */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\"", szFile);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_OK, "icacls display: exit %lu\n", dwRc);
    ok(strstr(szOut, ":(OI)(CI)(F)") != NULL || strstr(szOut, ":(F)") != NULL,
       "display lacks the (F) ACE row shape: [%s]\n", szOut);
    /* the path itself is echoed as passed, first line */
    {
        CHAR szPathA[MAX_PATH];
        WideCharToMultiByte(CP_OEMCP, 0, szFile, -1, szPathA, sizeof(szPathA), NULL, NULL);
        ok(strncmp(szOut, szPathA, strlen(szPathA)) == 0,
           "display does not start with the file path: [%s]\n", szOut);
    }

    /* 3. /grant *S-1-1-0:R -> exit 0, DACL gains an allow ACE, mask 0x120089 */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /grant *S-1-1-0:R", szFile);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_OK, "/grant: exit %lu [%s]\n", dwRc, szOut);
    ok(FindAce(szFile, L"S-1-1-0", &bType, &dwMask, &bFlags, &dwIndex),
       "/grant: no Everyone ACE in the DACL afterwards\n");
    ok(bType == ACCESS_ALLOWED_ACE_TYPE, "/grant ACE type %u, expected allow\n", bType);
    ok(dwMask == MASK_READ, "/grant mask 0x%lx, expected 0x%lx\n", dwMask, (DWORD)MASK_READ);

    /* 4. /deny *S-1-5-7:W -> exit 0, deny ACE present, first position, mask 0x120116 */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /deny *S-1-5-7:W", szFile);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_OK, "/deny: exit %lu [%s]\n", dwRc, szOut);
    ok(FindAce(szFile, L"S-1-5-7", &bType, &dwMask, &bFlags, &dwIndex),
       "/deny: no anonymous ACE afterwards\n");
    ok(bType == ACCESS_DENIED_ACE_TYPE, "/deny ACE type %u, expected deny\n", bType);
    ok(dwMask == MASK_WRITE, "/deny mask 0x%lx, expected 0x%lx\n", dwMask, (DWORD)MASK_WRITE);
    ok(dwIndex == 0, "/deny ACE at index %lu, expected first (deny-first ordering)\n", dwIndex);

    /* 5. /remove *S-1-1-0 -> exit 0, the grant ACE disappears */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /remove *S-1-1-0", szFile);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_OK, "/remove: exit %lu [%s]\n", dwRc, szOut);
    ok(!FindAce(szFile, L"S-1-1-0", &bType, &dwMask, &bFlags, NULL),
       "/remove: Everyone ACE still in the DACL\n");

    /* 6. /inheritance:e on the protected fixture -> exit 0 */
    StringCchPrintfW(szArgs, _countof(szArgs), L"\"%s\" /inheritance:e", szFile);
    dwRc = RunIcacls(szArgs, szOut, sizeof(szOut));
    ok(dwRc == ICACLS_OK, "/inheritance:e: exit %lu [%s]\n", dwRc, szOut);

Cleanup:
    DeleteFileW(szFile);
    RemoveDirectoryW(szDir);
}
