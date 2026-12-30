/*
 * PROJECT:     shell32
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Utility functions
 * COPYRIGHT:   Copyright 2023-2024 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include "precomp.h"
#include <propkey.h>
#include <propvarutil.h>
#include <lmcons.h>
#include <lmapibuf.h>
#include <lmaccess.h>
#include <lmserver.h>
#include <secext.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

static PCSTR StrEndNA(_In_ PCSTR psz, _In_ INT_PTR cch)
{
    PCSTR pch, pchEnd = &psz[cch];
    for (pch = psz; *pch && pch < pchEnd; pch = CharNextA(pch))
        ;
    if (pchEnd < pch) // A double-byte character detected at last?
        pch -= 2; // The width of a double-byte character is 2
    return pch;
}

static PCWSTR StrEndNW(_In_ PCWSTR psz, _In_ INT_PTR cch)
{
    PCWSTR pch, pchEnd = &psz[cch];
    for (pch = psz; *pch && pch < pchEnd; ++pch)
        ;
    return pch;
}

static INT _SHMergePopupMenus(HMENU hMenu, HMENU hPopupMenu, UINT uIDAdjust, UINT uIDAdjustMax)
{
    INT maxID = uIDAdjust;
    const INT itemCount = GetMenuItemCount(hPopupMenu);
    if (itemCount == -1)
        return maxID;

    MENUITEMINFOW mii = { sizeof(mii), MIIM_ID | MIIM_SUBMENU };
    for (INT i = itemCount - 1; i >= 0; --i)
    {
        if (!GetMenuItemInfoW(hPopupMenu, i, TRUE, &mii))
            continue;

        HMENU hTargetSubMenu = SHGetMenuFromID(hMenu, mii.wID);
        if (!hTargetSubMenu)
            continue;

        INT currentMax = Shell_MergeMenus(hTargetSubMenu, mii.hSubMenu, 0,
                                          uIDAdjust, uIDAdjustMax,
                                          MM_ADDSEPARATOR | MM_SUBMENUSHAVEIDS);
        maxID = max(maxID, currentMax);
    }

    return maxID;
}

static HMENU SHLoadPopupMenu(HINSTANCE hInstance, UINT uMenuId)
{
    HMENU hMenu = LoadMenuW(hInstance, MAKEINTRESOURCEW(uMenuId));
    if (!hMenu)
        return NULL;
    HMENU hSubMenu = GetSubMenu(hMenu, 0);
    RemoveMenu(hMenu, 0, MF_BYPOSITION);
    DestroyMenu(hMenu);
    return hSubMenu;
}

/*************************************************************************
 * CDefFolderMenu_MergeMenu [SHELL32.702]
 */
EXTERN_C
VOID WINAPI
CDefFolderMenu_MergeMenu(
    _In_ HINSTANCE hInstance,
    _In_ UINT uMainMerge,
    _In_ UINT uPopupMerge,
    _Inout_ LPQCMINFO lpQcmInfo)
{
    UINT idCmdFirst = lpQcmInfo->idCmdFirst;
    HMENU hPopupMenu;

    if (uMainMerge)
    {
        hPopupMenu = SHLoadPopupMenu(hInstance, uMainMerge);
        if (hPopupMenu)
        {
            enum { uFlags = MM_ADDSEPARATOR | MM_SUBMENUSHAVEIDS | MM_DONTREMOVESEPS };
            idCmdFirst = Shell_MergeMenus(lpQcmInfo->hmenu,
                                          hPopupMenu,
                                          lpQcmInfo->indexMenu,
                                          lpQcmInfo->idCmdFirst,
                                          lpQcmInfo->idCmdLast,
                                          uFlags);
            DestroyMenu(hPopupMenu);
        }
    }

    if (uPopupMerge)
    {
        hPopupMenu = LoadMenuW(hInstance, MAKEINTRESOURCEW(uPopupMerge));
        if (hPopupMenu)
        {
            UINT id = _SHMergePopupMenus(lpQcmInfo->hmenu, hPopupMenu,
                                         lpQcmInfo->idCmdFirst, lpQcmInfo->idCmdLast);
            idCmdFirst = max(idCmdFirst, id);
            DestroyMenu(hPopupMenu);
        }
    }

    lpQcmInfo->idCmdFirst = idCmdFirst;
}

/*************************************************************************
 *  StrRStrA [SHELL32.389]
 */
EXTERN_C
PSTR WINAPI
StrRStrA(
    _In_ PCSTR pszSrc,
    _In_opt_ PCSTR pszLast,
    _In_ PCSTR pszSearch)
{
    INT cchSearch = lstrlenA(pszSearch);

    PCSTR pchEnd = pszLast ? pszLast : &pszSrc[lstrlenA(pszSrc)];
    if (pchEnd == pszSrc)
        return NULL;

    INT_PTR cchEnd = pchEnd - pszSrc;
    for (;;)
    {
        --pchEnd;
        --cchEnd;
        if (!pchEnd)
            break;
        if (!StrCmpNA(pchEnd, pszSearch, cchSearch) && pchEnd == StrEndNA(pszSrc, cchEnd))
            break;
        if (pchEnd == pszSrc)
            return NULL;
    }

    return const_cast<PSTR>(pchEnd);
}

/*************************************************************************
 *  StrRStrW [SHELL32.392]
 */
EXTERN_C
PWSTR WINAPI
StrRStrW(
    _In_ PCWSTR pszSrc,
    _In_opt_ PCWSTR pszLast,
    _In_ PCWSTR pszSearch)
{
    INT cchSearch = lstrlenW(pszSearch);

    PCWSTR pchEnd = pszLast ? pszLast : &pszSrc[lstrlenW(pszSrc)];
    if (pchEnd == pszSrc)
        return NULL;

    INT_PTR cchEnd = pchEnd - pszSrc;
    for (;;)
    {
        --pchEnd;
        --cchEnd;
        if (!pchEnd)
            break;
        if (!StrCmpNW(pchEnd, pszSearch, cchSearch) && pchEnd == StrEndNW(pszSrc, cchEnd))
            break;
        if (pchEnd == pszSrc)
            return NULL;
    }

    return const_cast<PWSTR>(pchEnd);
}

/*************************************************************************
 *  SHShouldShowWizards [SHELL32.237]
 *
 * Used by printer and network features.
 * @see https://undoc.airesoft.co.uk/shell32.dll/SHShouldShowWizards.php
 */
EXTERN_C
HRESULT WINAPI
SHShouldShowWizards(_In_ IUnknown *pUnknown)
{
    HRESULT hr;
    IShellBrowser *pBrowser;

    hr = IUnknown_QueryService(pUnknown, SID_STopWindow, IID_PPV_ARG(IShellBrowser, &pBrowser));
    if (FAILED(hr))
        return hr;

    pBrowser->Release();
    return S_FALSE;
}

static BOOL
OpenEffectiveToken(
    _In_ DWORD DesiredAccess,
    _Out_ HANDLE *phToken)
{
    BOOL ret;

    if (phToken == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *phToken = NULL;

    ret = OpenThreadToken(GetCurrentThread(), DesiredAccess, FALSE, phToken);
    if (!ret && GetLastError() == ERROR_NO_TOKEN)
        ret = OpenProcessToken(GetCurrentProcess(), DesiredAccess, phToken);

    return ret;
}

/*************************************************************************
 *                SHSetFolderPathW (SHELL32.232)
 */
EXTERN_C
HRESULT WINAPI
SHELL32_SHSetFolderPathW(
    _In_ INT csidl,
    _In_ HANDLE hToken,
    _In_ DWORD dwFlags,
    _In_ LPCWSTR pszPath)
{
    return SHSetFolderPathW(csidl, hToken, dwFlags, pszPath);
}

/*************************************************************************
 *                SHSetFolderPathA (SHELL32.231)
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shlobj_core/nf-shlobj_core-shsetfolderpatha
 */
EXTERN_C
HRESULT WINAPI
SHSetFolderPathA(
    _In_ INT csidl,
    _In_ HANDLE hToken,
    _In_ DWORD dwFlags,
    _In_ LPCSTR pszPath)
{
    TRACE("(%d, %p, 0x%X, %s)\n", csidl, hToken, dwFlags, debugstr_a(pszPath));
    CStringW strPathW(pszPath);
    return SHSetFolderPathW(csidl, hToken, dwFlags, strPathW);
}

/*************************************************************************
 *                PathIsSlowW (SHELL32.239)
 *
 * @param[in] pszFile
 * Path to check for slowness.
 *
 * @param[in] dwAttr
 * File attributes of pszFile or INVALID_FILE_ATTRIBUTES to get them.
 *
 * @return
 * TRUE if the path is considered slow, FALSE if not.
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shlobj/nf-shlobj-pathissloww
 **/
EXTERN_C BOOL
WINAPI
PathIsSlowW(
    _In_ LPCWSTR pszFile,
    _In_ DWORD dwAttr)
{
    TRACE("PathIsSlowW(%s, %lx)\n", debugstr_w(pszFile), dwAttr);

    /* If we didn't get attributes, get them */
    if (dwAttr == INVALID_FILE_ATTRIBUTES)
        dwAttr = GetFileAttributesW(pszFile);

    /* Offline files are always considered slow */
    if (dwAttr != INVALID_FILE_ATTRIBUTES &&
        (dwAttr & FILE_ATTRIBUTE_OFFLINE))
    {
        return TRUE;
    }

    /* Only network paths can be slow bandwidth-wise */
    if (!PathIsNetworkPathW(pszFile))
        return FALSE;

    /* Query connection speed with MPR */
    NETRESOURCEW nr = {0};
    NETCONNECTINFOSTRUCT nci = { sizeof(nci) };

    WCHAR szRoot[MAX_PATH];
    if (FAILED(StringCchCopyW(szRoot, _countof(szRoot), pszFile)))
        return FALSE;
    PathStripToRootW(szRoot);

    nr.lpRemoteName = szRoot;
    nr.dwType = RESOURCETYPE_DISK;

    if (MultinetGetConnectionPerformanceW(&nr, &nci) == NO_ERROR)
    {
        if (nci.dwSpeed <= 400)
            return TRUE;
    }

    return FALSE;
}

/*************************************************************************
 *                PathIsSlowA (SHELL32.240)
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shlobj/nf-shlobj-pathisslowa
 */
EXTERN_C
BOOL WINAPI
PathIsSlowA(
    _In_ LPCSTR pszFile,
    _In_ DWORD dwAttr)
{
    TRACE("(%s, 0x%X)\n", debugstr_a(pszFile), dwAttr);
    CStringW strFileW(pszFile);
    return PathIsSlowW(strFileW, dwAttr);
}

/*************************************************************************
 *                ExtractIconResInfoA (SHELL32.221)
 */
EXTERN_C
WORD WINAPI
ExtractIconResInfoA(
    _In_ HANDLE hHandle,
    _In_ LPCSTR lpFileName,
    _In_ WORD wIndex,
    _Out_ LPWORD lpSize,
    _Out_ LPHANDLE lpIcon)
{
    TRACE("(%p, %s, %u, %p, %p)\n", hHandle, debugstr_a(lpFileName), wIndex, lpSize, lpIcon);

    if (!lpFileName)
        return 0;

    CStringW strFileNameW(lpFileName);
    return ExtractIconResInfoW(hHandle, strFileNameW, wIndex, lpSize, lpIcon);
}

/*************************************************************************
 *                ShortSizeFormatW (SHELL32.204)
 */
EXTERN_C
LPWSTR WINAPI
ShortSizeFormatW(
    _In_ DWORD dwNumber,
    _Out_writes_(0x8FFF) LPWSTR pszBuffer)
{
    TRACE("(%lu, %p)\n", dwNumber, pszBuffer);
    return StrFormatByteSizeW(dwNumber, pszBuffer, 0x8FFF);
}

/*************************************************************************
 *                SHOpenEffectiveToken (SHELL32.235)
 */
EXTERN_C BOOL WINAPI SHOpenEffectiveToken(_Out_ LPHANDLE phToken)
{
    TRACE("%p\n", phToken);
    return OpenEffectiveToken(TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, phToken);
}

/*************************************************************************
 *                SHGetUserSessionId (SHELL32.248)
 */
EXTERN_C DWORD WINAPI SHGetUserSessionId(_In_opt_ HANDLE hToken)
{
    DWORD dwSessionId, dwLength;
    BOOL bOpenToken = FALSE;

    TRACE("%p\n", hToken);

    if (!hToken)
        bOpenToken = SHOpenEffectiveToken(&hToken);

    if (!hToken ||
        !GetTokenInformation(hToken, TokenSessionId, &dwSessionId, sizeof(dwSessionId), &dwLength))
    {
        dwSessionId = 0;
    }

    if (bOpenToken)
        CloseHandle(hToken);

    return dwSessionId;
}

/*************************************************************************
 *                SHInvokePrivilegedFunctionW (SHELL32.246)
 */
EXTERN_C
HRESULT WINAPI
SHInvokePrivilegedFunctionW(
    _In_ LPCWSTR pszName,
    _In_ PRIVILEGED_FUNCTION fn,
    _In_opt_ LPARAM lParam)
{
    TRACE("(%s %p %p)\n", debugstr_w(pszName), fn, lParam);

    if (!pszName || !fn)
        return E_INVALIDARG;

    HANDLE hToken = NULL;
    TOKEN_PRIVILEGES NewPriv, PrevPriv;
    BOOL bAdjusted = FALSE;

    if (SHOpenEffectiveToken(&hToken) &&
        ::LookupPrivilegeValueW(NULL, pszName, &NewPriv.Privileges[0].Luid))
    {
        NewPriv.PrivilegeCount = 1;
        NewPriv.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

        DWORD dwReturnSize;
        bAdjusted = ::AdjustTokenPrivileges(hToken, FALSE, &NewPriv,
                                            sizeof(PrevPriv), &PrevPriv, &dwReturnSize);
    }

    HRESULT hr = fn(lParam);

    if (bAdjusted)
        ::AdjustTokenPrivileges(hToken, FALSE, &PrevPriv, 0, NULL, NULL);

    if (hToken)
        ::CloseHandle(hToken);

    return hr;
}

/*************************************************************************
 *                SHTestTokenPrivilegeW (SHELL32.236)
 *
 * @see http://undoc.airesoft.co.uk/shell32.dll/SHTestTokenPrivilegeW.php
 */
EXTERN_C
BOOL WINAPI
SHTestTokenPrivilegeW(
    _In_opt_ HANDLE hToken,
    _In_ LPCWSTR lpName)
{
    LUID Luid;
    DWORD dwLength;
    PTOKEN_PRIVILEGES pTokenPriv;
    HANDLE hNewToken = NULL;
    BOOL ret = FALSE;

    TRACE("(%p, %s)\n", hToken, debugstr_w(lpName));

    if (!lpName)
        return FALSE;

    if (!hToken)
    {
        if (!SHOpenEffectiveToken(&hNewToken))
            goto Quit;

        if (!hNewToken)
            return FALSE;

        hToken = hNewToken;
    }

    if (!LookupPrivilegeValueW(NULL, lpName, &Luid))
        return FALSE;

    dwLength = 0;
    if (!GetTokenInformation(hToken, TokenPrivileges, NULL, 0, &dwLength))
        goto Quit;

    pTokenPriv = (PTOKEN_PRIVILEGES)LocalAlloc(LPTR, dwLength);
    if (!pTokenPriv)
        goto Quit;

    if (GetTokenInformation(hToken, TokenPrivileges, pTokenPriv, dwLength, &dwLength))
    {
        UINT iPriv, cPrivs;
        cPrivs = pTokenPriv->PrivilegeCount;
        for (iPriv = 0; !ret && iPriv < cPrivs; ++iPriv)
        {
            ret = RtlEqualLuid(&Luid, &pTokenPriv->Privileges[iPriv].Luid);
        }
    }

    LocalFree(pTokenPriv);

Quit:
    if (hToken == hNewToken)
        CloseHandle(hNewToken);

    return ret;
}

BOOL IsShutdownAllowed(VOID)
{
    return SHTestTokenPrivilegeW(NULL, SE_SHUTDOWN_NAME);
}

/*************************************************************************
 *                IsSuspendAllowed (SHELL32.53)
 */
BOOL WINAPI IsSuspendAllowed(VOID)
{
    TRACE("()\n");
    return IsShutdownAllowed() && IsPwrSuspendAllowed();
}

/*************************************************************************
 *                SHGetShellStyleHInstance (SHELL32.749)
 */
EXTERN_C HINSTANCE
WINAPI
SHGetShellStyleHInstance(VOID)
{
    HINSTANCE hInst = NULL;
    WCHAR szPath[MAX_PATH], szColorName[100];
    HRESULT hr;
    CStringW strShellStyle;

    TRACE("SHGetShellStyleHInstance called\n");

    /* First, attempt to load the shellstyle dll from the current active theme */
    hr = GetCurrentThemeName(szPath, _countof(szPath), szColorName, _countof(szColorName), NULL, 0);
    if (FAILED(hr))
        goto DoDefault;

    /* Strip the theme filename */
    PathRemoveFileSpecW(szPath);

    strShellStyle = szPath;
    strShellStyle += L"\\Shell\\";
    strShellStyle += szColorName;
    strShellStyle += L"\\ShellStyle.dll";

    hInst = LoadLibraryExW(strShellStyle, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (hInst)
        return hInst;

    /* Otherwise, use the version stored in the System32 directory */
DoDefault:
    if (!ExpandEnvironmentStringsW(L"%SystemRoot%\\System32\\ShellStyle.dll",
                                   szPath, _countof(szPath)))
    {
        ERR("Expand failed\n");
        return NULL;
    }
    return LoadLibraryExW(szPath, NULL, LOAD_LIBRARY_AS_DATAFILE);
}

/*************************************************************************
 *                SHCreatePropertyBag (SHELL32.715)
 */
EXTERN_C HRESULT
WINAPI
SHCreatePropertyBag(_In_ REFIID riid, _Out_ void **ppvObj)
{
    return SHCreatePropertyBagOnMemory(STGM_READWRITE, riid, ppvObj);
}

// The helper function for SHGetUnreadMailCountW
static DWORD
SHELL_ReadSingleUnreadMailCount(
    _In_ HKEY hKey,
    _Out_opt_ PDWORD pdwCount,
    _Out_opt_ PFILETIME pFileTime,
    _Out_writes_opt_(cchShellExecuteCommand) LPWSTR pszShellExecuteCommand,
    _In_ INT cchShellExecuteCommand)
{
    DWORD dwType, dwCount, cbSize = sizeof(dwCount);
    DWORD error = SHQueryValueExW(hKey, L"MessageCount", 0, &dwType, &dwCount, &cbSize);
    if (error)
        return error;
    if (dwType != REG_DWORD || cbSize != sizeof(dwCount))
        return ERROR_INVALID_DATA;
    if (pdwCount)
        *pdwCount = dwCount;

    FILETIME FileTime;
    cbSize = sizeof(FileTime);
    error = SHQueryValueExW(hKey, L"TimeStamp", 0, &dwType, &FileTime, &cbSize);
    if (error)
        return error;
    if (dwType != REG_BINARY || cbSize != sizeof(FileTime))
        return ERROR_INVALID_DATA;
    if (pFileTime)
        *pFileTime = FileTime;

    WCHAR szName[2 * MAX_PATH];
    cbSize = sizeof(szName);
    error = SHQueryValueExW(hKey, L"Application", 0, &dwType, szName, &cbSize);
    if (error)
        return error;
    if (dwType != REG_SZ || cbSize < sizeof(WCHAR) || cbSize > sizeof(szName) ||
        cbSize % sizeof(WCHAR) || szName[cbSize / sizeof(WCHAR) - 1])
    {
        return ERROR_INVALID_DATA;
    }

    if (pszShellExecuteCommand &&
        FAILED(StringCchCopyW(pszShellExecuteCommand, cchShellExecuteCommand, szName)))
    {
        return ERROR_INSUFFICIENT_BUFFER;
    }

    return ERROR_SUCCESS;
}

/*************************************************************************
 *  SHGetUnreadMailCountW [SHELL32.320]
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shgetunreadmailcountw
 */
EXTERN_C
HRESULT WINAPI
SHGetUnreadMailCountW(
    _In_opt_ HKEY hKeyUser,
    _In_opt_ PCWSTR pszMailAddress,
    _Out_opt_ PDWORD pdwCount,
    _Inout_opt_ PFILETIME pFileTime,
    _Out_writes_opt_(cchShellExecuteCommand) PWSTR pszShellExecuteCommand,
    _In_ INT cchShellExecuteCommand)
{
    LSTATUS error;
    HKEY hKey;

    if (!hKeyUser)
        hKeyUser = HKEY_CURRENT_USER;

    if (pszMailAddress)
    {
        CStringW strKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\UnreadMail";
        strKey += L'\\';
        strKey += pszMailAddress;

        error = RegOpenKeyExW(hKeyUser, strKey, 0, KEY_QUERY_VALUE, &hKey);
        if (error)
            return HRESULT_FROM_WIN32(error);

        error = SHELL_ReadSingleUnreadMailCount(hKey, pdwCount, pFileTime,
                                                pszShellExecuteCommand, cchShellExecuteCommand);
    }
    else
    {
        if (pszShellExecuteCommand || cchShellExecuteCommand)
            return E_INVALIDARG;

        if (pdwCount)
            *pdwCount = 0;

        error = RegOpenKeyExW(hKeyUser, L"Software\\Microsoft\\Windows\\CurrentVersion\\UnreadMail",
                              0, KEY_ENUMERATE_SUB_KEYS, &hKey);
        if (error)
            return HRESULT_FROM_WIN32(error);

        for (DWORD dwIndex = 0; !error; ++dwIndex)
        {
            WCHAR Name[2 * MAX_PATH];
            DWORD cchName = _countof(Name);
            FILETIME LastWritten;
            error = RegEnumKeyExW(hKey, dwIndex, Name, &cchName, NULL, NULL, NULL, &LastWritten);
            if (error)
                break;

            HKEY hSubKey;
            error = RegOpenKeyExW(hKey, Name, 0, KEY_QUERY_VALUE, &hSubKey);
            if (error)
                break;

            FILETIME FileTime;
            DWORD dwCount;
            error = SHELL_ReadSingleUnreadMailCount(hSubKey, &dwCount, &FileTime, NULL, 0);
            if (!error && pdwCount && (!pFileTime || CompareFileTime(&FileTime, pFileTime) >= 0))
                *pdwCount += dwCount;

            RegCloseKey(hSubKey);
        }

        if (error == ERROR_NO_MORE_ITEMS)
            error = ERROR_SUCCESS;
    }

    RegCloseKey(hKey);

    return error ? HRESULT_FROM_WIN32(error) : S_OK;
}

/*************************************************************************
 *  SHSetUnreadMailCountW [SHELL32.336]
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shsetunreadmailcountw
 */
EXTERN_C
HRESULT WINAPI
SHSetUnreadMailCountW(
    _In_ PCWSTR pszMailAddress,
    _In_ DWORD dwCount,
    _In_ PCWSTR pszShellExecuteCommand)
{
    CString strKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\UnreadMail\\";
    strKey += pszMailAddress;

    HKEY hKey;
    DWORD dwDisposition;
    LSTATUS error = RegCreateKeyExW(HKEY_CURRENT_USER, strKey, 0, NULL, 0, KEY_SET_VALUE, NULL,
                                    &hKey, &dwDisposition);
    if (error)
        return HRESULT_FROM_WIN32(error);

    error = RegSetValueExW(hKey, L"MessageCount", 0, REG_DWORD, (PBYTE)&dwCount, sizeof(dwCount));
    if (error)
    {
        RegCloseKey(hKey);
        return HRESULT_FROM_WIN32(error);
    }

    FILETIME FileTime;
    GetSystemTimeAsFileTime(&FileTime);

    error = RegSetValueExW(hKey, L"TimeStamp", 0, REG_BINARY, (PBYTE)&FileTime, sizeof(FileTime));
    if (error)
    {
        RegCloseKey(hKey);
        return HRESULT_FROM_WIN32(error);
    }

    WCHAR szBuff[2 * MAX_PATH];
    if (!PathUnExpandEnvStringsW(pszShellExecuteCommand, szBuff, _countof(szBuff)))
    {
        HRESULT hr = StringCchCopyW(szBuff, _countof(szBuff), pszShellExecuteCommand);
        if (FAILED_UNEXPECTEDLY(hr))
        {
            RegCloseKey(hKey);
            return hr;
        }
    }

    DWORD cbValue = (lstrlenW(szBuff) + 1) * sizeof(WCHAR);
    error = RegSetValueExW(hKey, L"Application", 0, REG_SZ, (PBYTE)szBuff, cbValue);

    RegCloseKey(hKey);
    return (error ? HRESULT_FROM_WIN32(error) : S_OK);
}

/*************************************************************************
 *                SheRemoveQuotesA (SHELL32.@)
 */
EXTERN_C LPSTR
WINAPI
SheRemoveQuotesA(LPSTR psz)
{
    PCHAR pch;

    if (*psz == '"')
    {
        for (pch = psz + 1; *pch && *pch != '"'; ++pch)
        {
            *(pch - 1) = *pch;
        }

        if (*pch == '"')
            *(pch - 1) = ANSI_NULL;
    }

    return psz;
}

/*************************************************************************
 *                SheRemoveQuotesW (SHELL32.@)
 *
 * ExtractAssociatedIconExW uses this function.
 */
EXTERN_C LPWSTR
WINAPI
SheRemoveQuotesW(LPWSTR psz)
{
    PWCHAR pch;

    if (*psz == L'"')
    {
        for (pch = psz + 1; *pch && *pch != L'"'; ++pch)
        {
            *(pch - 1) = *pch;
        }

        if (*pch == L'"')
            *(pch - 1) = UNICODE_NULL;
    }

    return psz;
}

/*************************************************************************
 *  SHEnumerateUnreadMailAccountsW [SHELL32.287]
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shenumerateunreadmailaccountsw
 */
EXTERN_C
HRESULT WINAPI
SHEnumerateUnreadMailAccountsW(
    _In_opt_ HKEY hKeyUser,
    _In_ DWORD dwIndex,
    _Out_writes_(cchMailAddress) PWSTR pszMailAddress,
    _In_ INT cchMailAddress)
{
    if (!hKeyUser)
        hKeyUser = HKEY_CURRENT_USER;

    HKEY hKey;
    LSTATUS error = RegOpenKeyExW(hKeyUser,
                                  L"Software\\Microsoft\\Windows\\CurrentVersion\\UnreadMail",
                                  0, KEY_ENUMERATE_SUB_KEYS, &hKey);
    if (error)
        return HRESULT_FROM_WIN32(error);

    FILETIME FileTime;
    error = RegEnumKeyExW(hKey, dwIndex, pszMailAddress, (PDWORD)&cchMailAddress, NULL, NULL,
                          NULL, &FileTime);
    if (error)
        *pszMailAddress = UNICODE_NULL;

    RegCloseKey(hKey);
    return error ? HRESULT_FROM_WIN32(error) : S_OK;
}

/*************************************************************************
 *  SHFindComputer [SHELL32.91]
 *
 * Invokes the shell search in My Computer. Used in SHFindFiles.
 * Two parameters are ignored.
 */
EXTERN_C BOOL
WINAPI
SHFindComputer(LPCITEMIDLIST pidlRoot, LPCITEMIDLIST pidlSavedSearch)
{
    UNREFERENCED_PARAMETER(pidlRoot);
    UNREFERENCED_PARAMETER(pidlSavedSearch);

    TRACE("%p %p\n", pidlRoot, pidlSavedSearch);

    IContextMenu *pCM;
    HRESULT hr = CoCreateInstance(CLSID_ShellSearchExt, NULL, CLSCTX_INPROC_SERVER,
                                  IID_IContextMenu, (void **)&pCM);
    if (FAILED(hr))
    {
        ERR("0x%08X\n", hr);
#ifdef __LIBERNT__
        return FALSE;
#else
        return hr;
#endif
    }

    CMINVOKECOMMANDINFO InvokeInfo = { sizeof(InvokeInfo) };
    InvokeInfo.lpParameters = "{996E1EB1-B524-11D1-9120-00A0C98BA67D}";
    InvokeInfo.nShow = SW_SHOWNORMAL;
    hr = pCM->InvokeCommand(&InvokeInfo);
    pCM->Release();

    return SUCCEEDED(hr);
}

static HRESULT
Int64ToStr(
    _In_ LONGLONG llValue,
    _Out_writes_(cchValue) LPWSTR pszValue,
    _In_ UINT cchValue)
{
    WCHAR szBuff[40];
    UINT ich = 0, ichValue;
    BOOL bMinus = (llValue < 0);

    if (bMinus)
        llValue = -llValue;

    if (cchValue <= 0)
        return E_FAIL;

    do
    {
        szBuff[ich++] = (WCHAR)(L'0' + (llValue % 10));
        llValue /= 10;
    } while (llValue != 0 && ich < _countof(szBuff) - 1);

    if (bMinus && ich < _countof(szBuff))
        szBuff[ich++] = '-';

    for (ichValue = 0; ich > 0 && ichValue < cchValue; ++ichValue)
    {
        --ich;
        pszValue[ichValue] = szBuff[ich];
    }

    if (ichValue >= cchValue)
    {
        pszValue[cchValue - 1] = UNICODE_NULL;
        return E_FAIL;
    }

    pszValue[ichValue] = UNICODE_NULL;
    return S_OK;
}

static VOID
Int64GetNumFormat(
    _Out_ NUMBERFMTW *pDest,
    _In_opt_ const NUMBERFMTW *pSrc,
    _In_ DWORD dwNumberFlags,
    _Out_writes_(cchDecimal) LPWSTR pszDecimal,
    _In_ INT cchDecimal,
    _Out_writes_(cchThousand) LPWSTR pszThousand,
    _In_ INT cchThousand)
{
    WCHAR szBuff[20];

    if (pSrc)
        *pDest = *pSrc;
    else
        dwNumberFlags = 0;

    if (!(dwNumberFlags & FMT_USE_NUMDIGITS))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IDIGITS, szBuff, _countof(szBuff));
        pDest->NumDigits = StrToIntW(szBuff);
    }

    if (!(dwNumberFlags & FMT_USE_LEADZERO))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ILZERO, szBuff, _countof(szBuff));
        pDest->LeadingZero = StrToIntW(szBuff);
    }

    if (!(dwNumberFlags & FMT_USE_GROUPING))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SGROUPING, szBuff, _countof(szBuff));
        pDest->Grouping = StrToIntW(szBuff);
    }

    if (!(dwNumberFlags & FMT_USE_DECIMAL))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SDECIMAL, pszDecimal, cchDecimal);
        pDest->lpDecimalSep = pszDecimal;
    }

    if (!(dwNumberFlags & FMT_USE_THOUSAND))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STHOUSAND, pszThousand, cchThousand);
        pDest->lpThousandSep = pszThousand;
    }

    if (!(dwNumberFlags & FMT_USE_NEGNUMBER))
    {
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_INEGNUMBER, szBuff, _countof(szBuff));
        pDest->NegativeOrder = StrToIntW(szBuff);
    }
}

/*************************************************************************
 *  Int64ToString [SHELL32.209]
 *
 * @see http://undoc.airesoft.co.uk/shell32.dll/Int64ToString.php
 */
EXTERN_C
INT WINAPI
Int64ToString(
    _In_ LONGLONG llValue,
    _Out_writes_(cchOut) LPWSTR pszOut,
    _In_ UINT cchOut,
    _In_ BOOL bUseFormat,
    _In_opt_ const NUMBERFMTW *pNumberFormat,
    _In_ DWORD dwNumberFlags)
{
    INT ret;
    NUMBERFMTW NumFormat;
    WCHAR szValue[80], szDecimalSep[6], szThousandSep[6];

    Int64ToStr(llValue, szValue, _countof(szValue));

    if (bUseFormat)
    {
        Int64GetNumFormat(&NumFormat, pNumberFormat, dwNumberFlags,
                          szDecimalSep, _countof(szDecimalSep),
                          szThousandSep, _countof(szThousandSep));
        ret = GetNumberFormatW(LOCALE_USER_DEFAULT, 0, szValue, &NumFormat, pszOut, cchOut);
        if (ret)
            --ret;
        return ret;
    }

    if (FAILED(StringCchCopyW(pszOut, cchOut, szValue)))
        return 0;

    return lstrlenW(pszOut);
}

/*************************************************************************
 *  LargeIntegerToString [SHELL32.210]
 *
 * @see http://undoc.airesoft.co.uk/shell32.dll/LargeIntegerToString.php
 */
EXTERN_C
INT WINAPI
LargeIntegerToString(
    _In_ const LARGE_INTEGER *pLargeInt,
    _Out_writes_(cchOut) LPWSTR pszOut,
    _In_ UINT cchOut,
    _In_ BOOL bUseFormat,
    _In_opt_ const NUMBERFMTW *pNumberFormat,
    _In_ DWORD dwNumberFlags)
{
    return Int64ToString(pLargeInt->QuadPart, pszOut, cchOut, bUseFormat,
                         pNumberFormat, dwNumberFlags);
}

/*************************************************************************
 *  CopyStreamUI [SHELL32.726]
 *
 * Copy a stream to another stream with optional progress display.
 */
EXTERN_C
HRESULT WINAPI
CopyStreamUI(
    _In_ IStream *pSrc,
    _Out_ IStream *pDst,
    _Inout_opt_ IProgressDialog *pProgress,
    _In_opt_ DWORDLONG dwlSize)
{
    HRESULT hr = E_FAIL;
    DWORD cbBuff, cbRead, dwSizeToWrite;
    DWORDLONG cbDone;
    LPVOID pBuff;
    CComHeapPtr<BYTE> pHeapPtr;
    STATSTG Stat;
    BYTE abBuff[1024];

    TRACE("(%p, %p, %p, %I64u)\n", pSrc, pDst, pProgress, dwlSize);

    if (dwlSize == 0) // Invalid size?
    {
        // Get the stream size
        ZeroMemory(&Stat, sizeof(Stat));
        if (FAILED(pSrc->Stat(&Stat, STATFLAG_NONAME)))
            pProgress = NULL; // No size info. Disable progress
        else
            dwlSize = Stat.cbSize.QuadPart;
    }

    if (!pProgress) // Progress is disabled?
    {
        ULARGE_INTEGER uliSize;

        if (dwlSize > 0)
            uliSize.QuadPart = dwlSize;
        else
            uliSize.HighPart = uliSize.LowPart = INVALID_FILE_SIZE;

        return pSrc->CopyTo(pDst, uliSize, NULL, NULL); // One punch
    }

    // Allocate the buffer if necessary
    if (dwlSize > 0 && dwlSize <= sizeof(abBuff))
    {
        cbBuff = sizeof(abBuff);
        pBuff = abBuff;
    }
    else
    {
#define COPY_STREAM_DEFAULT_BUFFER_SIZE 0x4000
        cbBuff = COPY_STREAM_DEFAULT_BUFFER_SIZE;
        if (pHeapPtr.AllocateBytes(cbBuff))
        {
            pBuff = pHeapPtr;
        }
        else // Low memory?
        {
            cbBuff = sizeof(abBuff);
            pBuff = abBuff;
        }
#undef COPY_STREAM_DEFAULT_BUFFER_SIZE
    }

    // Start reading
    LARGE_INTEGER zero;
    zero.QuadPart = 0;
    pSrc->Seek(zero, 0, NULL);
    pDst->Seek(zero, 0, NULL);
    cbDone = 0;
    pProgress->SetProgress64(cbDone, dwlSize);

    // Repeat reading and writing until goal
    for (;;)
    {
        hr = pSrc->Read(pBuff, cbBuff, &cbRead);
        if (FAILED(hr))
            break;

        // Calculate the size to write
        if (dwlSize > 0)
            dwSizeToWrite = (DWORD)min((DWORDLONG)(dwlSize - cbDone), (DWORDLONG)cbRead);
        else
            dwSizeToWrite = cbRead;

        if (dwSizeToWrite == 0) // No need to write?
        {
            hr = S_OK;
            break;
        }

        hr = pDst->Write(pBuff, dwSizeToWrite, NULL);
        if (hr != S_OK)
            break;

        cbDone += dwSizeToWrite;

        if (pProgress->HasUserCancelled()) // Cancelled?
        {
            hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            break;
        }
        pProgress->SetProgress64(cbDone, dwlSize);

        if (dwlSize > 0 && cbDone >= dwlSize) // Reached the goal?
        {
            hr = S_OK;
            break;
        }
    }

    return hr;
}

/*************************************************************************
 *  Activate_RunDLL [SHELL32.105]
 *
 * Unlocks the foreground window and allows the shell window to become the
 * foreground window. Every parameter is unused.
 */
EXTERN_C
BOOL WINAPI
Activate_RunDLL(
    _In_ HWND hwnd,
    _In_ HINSTANCE hinst,
    _In_ LPCWSTR cmdline,
    _In_ INT cmdshow)
{
    DWORD dwProcessID;

    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(hinst);
    UNREFERENCED_PARAMETER(cmdline);
    UNREFERENCED_PARAMETER(cmdshow);

    TRACE("(%p, %p, %s, %d)\n", hwnd, hinst, debugstr_w(cmdline), cmdline);

    GetWindowThreadProcessId(GetShellWindow(), &dwProcessID);
    return AllowSetForegroundWindow(dwProcessID);
}

/*************************************************************************
 *                SHStartNetConnectionDialogA (SHELL32.12)
 *
 * @see https://learn.microsoft.com/en-us/windows/win32/api/shlobj_core/nf-shlobj_core-shstartnetconnectiondialoga
 */
EXTERN_C
HRESULT WINAPI
SHStartNetConnectionDialogA(
    _In_ HWND hwnd,
    _In_ LPCSTR pszRemoteName,
    _In_ DWORD dwType)
{
    LPCWSTR pszRemoteNameW = NULL;
    CStringW strRemoteNameW;

    TRACE("(%p, %s, %lu)\n", hwnd, debugstr_a(pszRemoteName), dwType);

    if (pszRemoteName)
    {
        strRemoteNameW = pszRemoteName;
        pszRemoteNameW = strRemoteNameW;
    }

    return SHStartNetConnectionDialogW(hwnd, pszRemoteNameW, dwType);
}

/*************************************************************************
 * Helper functions for PathIsEqualOrSubFolder
 */

static INT
DynamicPathCommonPrefixW(
    _In_ LPCWSTR lpszPath1,
    _In_ LPCWSTR lpszPath2,
    _Out_ CStringW& strPath)
{
    SIZE_T cchPath1 = wcslen(lpszPath1);
    SIZE_T cchPath2 = wcslen(lpszPath2);
    LPWSTR lpszPath = strPath.GetBuffer((INT)max(cchPath1, cchPath2) + 16);
    INT ret = PathCommonPrefixW(lpszPath1, lpszPath2, lpszPath);
    strPath.ReleaseBuffer();
    return ret;
}

EXTERN_C HRESULT WINAPI
SHGetPathCchFromIDListW(LPCITEMIDLIST pidl, LPWSTR pszPath, SIZE_T cchPathMax);

static HRESULT
DynamicSHGetPathFromIDListW(
    _In_ LPCITEMIDLIST pidl,
    _Out_ CStringW& strPath)
{
    HRESULT hr;

    for (UINT cchPath = MAX_PATH;; cchPath *= 2)
    {
        LPWSTR lpszPath = strPath.GetBuffer(cchPath);
        if (!lpszPath)
            return E_OUTOFMEMORY;

        hr = SHGetPathCchFromIDListW(pidl, lpszPath, cchPath);
        strPath.ReleaseBuffer();

        if (hr != E_NOT_SUFFICIENT_BUFFER)
            break;

        if (cchPath >= MAXUINT / 2)
        {
            hr = E_FAIL;
            break;
        }
    }

    if (FAILED(hr))
        strPath.Empty();

    return hr;
}

static HRESULT
DynamicSHGetSpecialFolderPathW(
    _In_ HWND hwndOwner,
    _Out_ CStringW& strPath,
    _In_ INT nCSIDL,
    _In_ BOOL bCreate)
{
    LPITEMIDLIST pidl;
    HRESULT hr = SHGetSpecialFolderLocation(hwndOwner, nCSIDL, &pidl);
    if (SUCCEEDED(hr))
    {
        hr = DynamicSHGetPathFromIDListW(pidl, strPath);
        CoTaskMemFree(pidl);
    }

    if (FAILED(hr))
        strPath.Empty();
    else if (bCreate)
        CreateDirectoryW(strPath, NULL);

    return hr;
}

static VOID
DynamicPathRemoveBackslashW(
    _Out_ CStringW& strPath)
{
    INT nLength = strPath.GetLength();
    if (nLength > 0 && strPath[nLength - 1] == L'\\')
        strPath = strPath.Left(nLength - 1);
}

/*************************************************************************
 *                PathIsEqualOrSubFolder (SHELL32.755)
 */
EXTERN_C
BOOL WINAPI
PathIsEqualOrSubFolder(
    _In_ LPCWSTR pszPath1OrCSIDL,
    _In_ LPCWSTR pszPath2)
{
    CStringW strCommon, strPath1;

    TRACE("(%s %s)\n", debugstr_w(pszPath1OrCSIDL), debugstr_w(pszPath2));

    if (IS_INTRESOURCE(pszPath1OrCSIDL))
    {
        DynamicSHGetSpecialFolderPathW(
            NULL, strPath1, LOWORD(pszPath1OrCSIDL) | CSIDL_FLAG_DONT_VERIFY, FALSE);
    }
    else
    {
        strPath1 = pszPath1OrCSIDL;
    }

    DynamicPathRemoveBackslashW(strPath1);

    if (!DynamicPathCommonPrefixW(strPath1, pszPath2, strCommon))
        return FALSE;

    return strPath1.CompareNoCase(strCommon) == 0;
}

/*************************************************************************
 *  SHGetRealIDL [SHELL32.98]
 */
EXTERN_C
HRESULT WINAPI
SHGetRealIDL(
    _In_ IShellFolder *psf,
    _In_ PCUITEMID_CHILD pidlSimple,
    _Outptr_ PITEMID_CHILD *ppidlReal)
{
    HRESULT hr;
    STRRET strret;
    WCHAR szPath[MAX_PATH];
    SFGAOF attrs;

    *ppidlReal = NULL;

    hr = IShellFolder_GetDisplayNameOf(psf, pidlSimple, SHGDN_INFOLDER | SHGDN_FORPARSING,
                                       &strret, 0);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = StrRetToBufW(&strret, pidlSimple, szPath, _countof(szPath));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    attrs = SFGAO_FILESYSTEM;
    hr = psf->GetAttributesOf(1, &pidlSimple, &attrs);
    if (SUCCEEDED(hr) && !(attrs & SFGAO_FILESYSTEM))
        return SHILClone(pidlSimple, ppidlReal);

    hr = IShellFolder_ParseDisplayName(psf, NULL, NULL, szPath, NULL, ppidlReal, NULL);
    if (hr == E_INVALIDARG || hr == E_NOTIMPL)
        return SHILClone(pidlSimple, ppidlReal);

    return hr;
}

EXTERN_C HRESULT
IUnknown_InitializeCommand(
    _In_ IUnknown *pUnk,
    _In_ PCWSTR pszCommandName,
    _In_opt_ IPropertyBag *pPB)
{
    HRESULT hr;
    CComPtr<IInitializeCommand> pIC;
    if (SUCCEEDED(hr = pUnk->QueryInterface(IID_PPV_ARG(IInitializeCommand, &pIC))))
        hr = pIC->Initialize(pszCommandName, pPB);
    return hr;
}

EXTERN_C HRESULT
InvokeIExecuteCommand(
    _In_ IExecuteCommand *pEC,
    _In_ PCWSTR pszCommandName,
    _In_opt_ IPropertyBag *pPB,
    _In_opt_ IShellItemArray *pSIA,
    _In_opt_ LPCMINVOKECOMMANDINFOEX pICI,
    _In_opt_ IUnknown *pSite)
{
    if (!pEC)
        return E_INVALIDARG;

    CScopedSetObjectWithSite site(pEC, pSite);
    IUnknown_InitializeCommand(pEC, pszCommandName, pPB);

    CComPtr<IObjectWithSelection> pOWS;
    if (pSIA && SUCCEEDED(pEC->QueryInterface(IID_PPV_ARG(IObjectWithSelection, &pOWS))))
        pOWS->SetSelection(pSIA);

    DWORD dwKeyState = 0, fMask = pICI ? pICI->fMask : 0;
    pEC->SetNoShowUI((fMask & CMIC_MASK_FLAG_NO_UI) != 0);
    pEC->SetShowWindow(pICI ? pICI->nShow : SW_SHOW);
    if (fMask & CMIC_MASK_SHIFT_DOWN)
        dwKeyState |= MK_SHIFT;
    if (fMask & CMIC_MASK_CONTROL_DOWN)
        dwKeyState |= MK_CONTROL;
    pEC->SetKeyState(dwKeyState);
    if ((fMask & CMIC_MASK_UNICODE) && pICI->lpDirectoryW)
        pEC->SetDirectory(pICI->lpDirectoryW);
    if ((fMask & CMIC_MASK_UNICODE) && pICI->lpParametersW)
        pEC->SetParameters(pICI->lpParametersW);
    if (fMask & CMIC_MASK_PTINVOKE)
        pEC->SetPosition(pICI->ptInvoke);

    return pEC->Execute();
}

EXTERN_C HRESULT
InvokeIExecuteCommandWithDataObject(
    _In_ IExecuteCommand *pEC,
    _In_ PCWSTR pszCommandName,
    _In_opt_ IPropertyBag *pPB,
    _In_ IDataObject *pDO,
    _In_opt_ LPCMINVOKECOMMANDINFOEX pICI,
    _In_opt_ IUnknown *pSite)
{
    CComPtr<IShellItemArray> pSIA;
    HRESULT hr = SHCreateShellItemArrayFromDataObject(pDO, IID_PPV_ARG(IShellItemArray, &pSIA));
    return SUCCEEDED(hr) ? InvokeIExecuteCommand(pEC, pszCommandName, pPB, pSIA, pICI, pSite) : hr;
}

static HRESULT
GetCommandStringA(_In_ IContextMenu *pCM, _In_ UINT_PTR Id, _In_ UINT GCS, _Out_writes_(cchMax) LPSTR Buf, _In_ UINT cchMax)
{
    HRESULT hr = pCM->GetCommandString(Id, GCS & ~GCS_UNICODE, NULL, Buf, cchMax);
    if (FAILED(hr))
    {
        WCHAR buf[MAX_PATH];
        hr = pCM->GetCommandString(Id, GCS | GCS_UNICODE, NULL, (LPSTR)buf, _countof(buf));
        if (SUCCEEDED(hr))
            hr = SHUnicodeToAnsi(buf, Buf, cchMax) > 0 ? S_OK : E_FAIL;
    }
    return hr;
}

UINT
GetDfmCmd(_In_ IContextMenu *pCM, _In_ LPCSTR verba)
{
    CHAR buf[MAX_PATH];
    if (IS_INTRESOURCE(verba))
    {
        if (FAILED(GetCommandStringA(pCM, LOWORD(verba), GCS_VERB, buf, _countof(buf))))
            return 0;
        verba = buf;
    }
    return MapVerbToDfmCmd(verba); // Returns DFM_CMD_* or 0
}

HRESULT
SHELL_CreateShell32DefaultExtractIcon(int IconIndex, REFIID riid, LPVOID *ppvOut)
{
    CComPtr<IDefaultExtractIconInit> initIcon;
    HRESULT hr = SHCreateDefaultExtractIcon(IID_PPV_ARG(IDefaultExtractIconInit, &initIcon));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    initIcon->SetNormalIcon(swShell32Name, IconIndex);
    return initIcon->QueryInterface(riid, ppvOut);
}

int DCIA_AddEntry(HDCIA hDCIA, REFCLSID rClsId)
{
    for (UINT i = 0;; ++i)
    {
        const CLSID *pClsId = DCIA_GetEntry(hDCIA, i);
        if (!pClsId)
            break;
        if (IsEqualGUID(*pClsId, rClsId))
            return i; // Don't allow duplicates
    }
    return DSA_AppendItem((HDSA)hDCIA, const_cast<CLSID*>(&rClsId));
}

void DCIA_AddShellExSubkey(HDCIA hDCIA, HKEY hProgId, PCWSTR pszSubkey)
{
    WCHAR szKey[200];
    PathCombineW(szKey, L"shellex", pszSubkey);
    HKEY hEnum;
    if (RegOpenKeyExW(hProgId, szKey, 0, KEY_READ, &hEnum) != ERROR_SUCCESS)
        return;
    for (UINT i = 0; RegEnumKeyW(hEnum, i++, szKey, _countof(szKey)) == ERROR_SUCCESS;)
    {
        CLSID clsid;
        if (SUCCEEDED(SHELL_GetShellExtensionRegCLSID(hEnum, szKey, &clsid)))
            DCIA_AddEntry(hDCIA, clsid);
    }
    RegCloseKey(hEnum);
}

/*************************************************************************
 *  SHIsBadInterfacePtr [SHELL32.84]
 *
 * Retired in 6.0 from Windows Vista and higher.
 */
EXTERN_C
BOOL WINAPI
SHIsBadInterfacePtr(
    _In_ LPCVOID pv,
    _In_ UINT_PTR ucb)
{
    struct CUnknownVtbl
    {
        HRESULT (STDMETHODCALLTYPE *QueryInterface)(REFIID riid, LPVOID *ppvObj);
        ULONG (STDMETHODCALLTYPE *AddRef)();
        ULONG (STDMETHODCALLTYPE *Release)();
    };
    struct CUnknown { CUnknownVtbl *lpVtbl; };
    const CUnknown *punk = reinterpret_cast<const CUnknown *>(pv);
    return !punk || IsBadReadPtr(punk, sizeof(punk->lpVtbl)) ||
           IsBadReadPtr(punk->lpVtbl, ucb) ||
           IsBadCodePtr((FARPROC)punk->lpVtbl->Release);
}

/*************************************************************************
 *  SHGetUserDisplayName [SHELL32.241]
 *
 * @see https://undoc.airesoft.co.uk/shell32.dll/SHGetUserDisplayName.php
 */
EXTERN_C
HRESULT WINAPI
SHGetUserDisplayName(
    _Out_writes_to_(*puSize, *puSize) PWSTR pName,
    _Inout_ PULONG puSize)
{
    if (!pName || !puSize)
        return E_INVALIDARG;

    if (GetUserNameExW(NameDisplay, pName, puSize))
        return S_OK;

    LONG error = GetLastError(); // for ERROR_NONE_MAPPED
    HRESULT hr = HRESULT_FROM_WIN32(error);

    WCHAR UserName[MAX_PATH];
    DWORD cchUserName = _countof(UserName);
    if (!GetUserNameW(UserName, &cchUserName))
        return HRESULT_FROM_WIN32(GetLastError());

    // Was the user name not available in the specified format (NameDisplay)?
    if (error == ERROR_NONE_MAPPED)
    {
        // Try to get the user name by using Network API
        PUSER_INFO_2 UserInfo;
        DWORD NetError = NetUserGetInfo(NULL, UserName, 2, (PBYTE*)&UserInfo);
        if (NetError)
        {
            hr = HRESULT_FROM_WIN32(NetError);
        }
        else
        {
            if (UserInfo->usri2_full_name)
            {
                hr = StringCchCopyW(pName, *puSize, UserInfo->usri2_full_name);
                if (SUCCEEDED(hr))
                {
                    // Include the NUL-terminator
                    *puSize = lstrlenW(UserInfo->usri2_full_name) + 1;
                }
            }

            NetApiBufferFree(UserInfo);
        }
    }

    if (FAILED(hr))
    {
        hr = StringCchCopyW(pName, *puSize, UserName);
        if (SUCCEEDED(hr))
            *puSize = cchUserName;
    }

    return hr;
}

// Skip leading backslashes
static PCWSTR
SHELL_SkipServerSlashes(
    _In_ PCWSTR pszPath)
{
    PCWSTR pch;
    for (pch = pszPath; *pch == L'\\'; ++pch)
        ;
    return pch;
}

// The registry key for server computer descriptions cache
#define COMPUTER_DESCRIPTIONS_KEY \
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ComputerDescriptions"

// Get server computer description from cache
static HRESULT
SHELL_GetCachedComputerDescription(
    _Out_writes_z_(cchDescMax) PWSTR pszDesc,
    _In_ DWORD cchDescMax,
    _In_ PCWSTR pszServerName)
{
    cchDescMax *= sizeof(WCHAR);
    DWORD error = SHGetValueW(HKEY_CURRENT_USER, COMPUTER_DESCRIPTIONS_KEY,
                              SHELL_SkipServerSlashes(pszServerName), NULL, pszDesc, &cchDescMax);
    return HRESULT_FROM_WIN32(error);
}

// Do cache a server computer description
static VOID
SHELL_CacheComputerDescription(
    _In_ PCWSTR pszServerName,
    _In_ PCWSTR pszDesc)
{
    if (!pszDesc)
        return;

    SIZE_T cbDesc = (wcslen(pszDesc) + 1) * sizeof(WCHAR);
    SHSetValueW(HKEY_CURRENT_USER, COMPUTER_DESCRIPTIONS_KEY,
                SHELL_SkipServerSlashes(pszServerName), REG_SZ, pszDesc, (DWORD)cbDesc);
}

// Get real server computer description
static HRESULT
SHELL_GetComputerDescription(
    _Out_writes_z_(cchDescMax) PWSTR pszDesc,
    _In_ SIZE_T cchDescMax,
    _In_ PWSTR pszServerName)
{
    PSERVER_INFO_101 bufptr;
    NET_API_STATUS error = NetServerGetInfo(pszServerName, 101, (PBYTE*)&bufptr);
    HRESULT hr = (error > 0) ? HRESULT_FROM_WIN32(error) : error;
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    PCWSTR comment = bufptr->sv101_comment;
    if (comment && comment[0])
        StringCchCopyW(pszDesc, cchDescMax, comment);
    else
        hr = E_FAIL;

    NetApiBufferFree(bufptr);
    return hr;
}

// Build computer display name
static HRESULT
SHELL_BuildDisplayMachineName(
    _Out_writes_z_(cchNameMax) PWSTR pszName,
    _In_ DWORD cchNameMax,
    _In_ PCWSTR pszServerName,
    _In_ PCWSTR pszDescription)
{
    if (!pszDescription || !*pszDescription)
        return E_FAIL;

    PCWSTR pszFormat = (SHRestricted(REST_ALLOWCOMMENTTOGGLE) ? L"%2 (%1)" : L"%1 (%2)");
    PCWSTR args[] = { pszDescription , SHELL_SkipServerSlashes(pszServerName) };
    return (FormatMessageW(FORMAT_MESSAGE_ARGUMENT_ARRAY | FORMAT_MESSAGE_FROM_STRING,
                           pszFormat, 0, 0, pszName, cchNameMax, (va_list *)args) ? S_OK : E_FAIL);
}

/*************************************************************************
 *  SHGetComputerDisplayNameW [SHELL32.752]
 */
EXTERN_C
HRESULT WINAPI
SHGetComputerDisplayNameW(
    _In_opt_ PWSTR pszServerName,
    _In_ DWORD dwFlags,
    _Out_writes_z_(cchNameMax) PWSTR pszName,
    _In_ DWORD cchNameMax)
{
    WCHAR szDesc[256], szCompName[MAX_COMPUTERNAME_LENGTH + 1];

    // If no server name is specified, retrieve the local computer name
    if (!pszServerName)
    {
        // Use computer name as server name
        DWORD cchCompName = _countof(szCompName);
        if (!GetComputerNameW(szCompName, &cchCompName))
            return E_FAIL;
        pszServerName = szCompName;

        // Don't use the cache for the local machine
        dwFlags |= SHGCDN_NOCACHE;
    }

    // Get computer description from cache if necessary
    HRESULT hr = E_FAIL;
    if (!(dwFlags & SHGCDN_NOCACHE))
        hr = SHELL_GetCachedComputerDescription(szDesc, _countof(szDesc), pszServerName);

    // Actually retrieve the computer description if it is not in the cache
    if (FAILED(hr))
    {
        hr = SHELL_GetComputerDescription(szDesc, _countof(szDesc), pszServerName);
        if (FAILED(hr))
            szDesc[0] = UNICODE_NULL;

        // Cache the description if necessary
        if (!(dwFlags & SHGCDN_NOCACHE))
            SHELL_CacheComputerDescription(pszServerName, szDesc);
    }

    // If getting the computer description failed, store the server name only
    if (FAILED(hr) || !szDesc[0])
    {
        if (dwFlags & SHGCDN_NOSERVERNAME)
            return hr; // Bail out if no server name is requested

        StringCchCopyW(pszName, cchNameMax, SHELL_SkipServerSlashes(pszServerName));
        return S_OK;
    }

    // If no server name is requested, store the description only
    if (dwFlags & SHGCDN_NOSERVERNAME)
    {
        StringCchCopyW(pszName, cchNameMax, szDesc);
        return S_OK;
    }

    // Build a string like "Description (SERVERNAME)"
    return SHELL_BuildDisplayMachineName(pszName, cchNameMax, pszServerName, szDesc);
}

/*************************************************************************
 *              SHSetLocalizedName (SHELL32.@)
 *
 * https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shsetlocalizedname
 */
static HRESULT
SHELL_GetLocalizedNameLocation(
    _In_ PCWSTR pszPath,
    _Out_writes_(MAX_PATH) PWSTR pszFolder,
    _Out_writes_(MAX_PATH) PWSTR pszIni,
    _Out_ PCWSTR *ppszSection,
    _Out_ PCWSTR *ppszKey)
{
    DWORD dwAttrs;

    if (!pszPath)
        return E_INVALIDARG;

    dwAttrs = GetFileAttributesW(pszPath);
    if (dwAttrs == INVALID_FILE_ATTRIBUTES)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

    if (FAILED(StringCchCopyW(pszFolder, MAX_PATH, pszPath)))
        return E_INVALIDARG;

    if (dwAttrs & FILE_ATTRIBUTE_DIRECTORY)
    {
        *ppszSection = L".ShellClassInfo";
        *ppszKey = L"LocalizedResourceName";
    }
    else
    {
        *ppszSection = L"LocalizedFileNames";
        *ppszKey = PathFindFileNameW(pszPath);
        PathRemoveFileSpecW(pszFolder);
    }

    if (FAILED(StringCchCopyW(pszIni, MAX_PATH, pszFolder)) || !PathAppendW(pszIni, L"desktop.ini"))
        return E_INVALIDARG;
    return S_OK;
}

static BOOL
SHELL_IniHasKeys(_In_ PCWSTR pszIni)
{
    WCHAR szSections[1024], szKeys[64];
    PCWSTR pszSection;

    if (!GetPrivateProfileSectionNamesW(szSections, _countof(szSections), pszIni))
        return FALSE;
    for (pszSection = szSections; *pszSection; pszSection += wcslen(pszSection) + 1)
    {
        if (GetPrivateProfileSectionW(pszSection, szKeys, _countof(szKeys), pszIni))
            return TRUE;
    }
    return FALSE;
}

EXTERN_C
HRESULT WINAPI
SHSetLocalizedName(
    _In_ PCWSTR pszPath,
    _In_ PCWSTR pszResModule,
    _In_ INT idsRes)
{
    WCHAR szFolder[MAX_PATH], szIni[MAX_PATH], szShort[MAX_PATH], szValue[MAX_PATH + 16];
    PCWSTR pszSection, pszKey;
    DWORD dwAttrs;
    HRESULT hr;

    hr = SHELL_GetLocalizedNameLocation(pszPath, szFolder, szIni, &pszSection, &pszKey);
    if (FAILED(hr))
        return hr;

    if (GetShortPathNameW(pszResModule, szShort, _countof(szShort)))
        pszResModule = szShort;

    hr = StringCchPrintfW(szValue, _countof(szValue), L"@%s,%d", pszResModule, -idsRes);
    if (FAILED(hr))
        return hr;

    dwAttrs = GetFileAttributesW(szIni);
    if (dwAttrs != INVALID_FILE_ATTRIBUTES)
        SetFileAttributesW(szIni, FILE_ATTRIBUTE_NORMAL);

    if (!WritePrivateProfileStringW(pszSection, pszKey, szValue, szIni))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        if (dwAttrs != INVALID_FILE_ATTRIBUTES)
            SetFileAttributesW(szIni, dwAttrs);
        return hr;
    }
    WritePrivateProfileStringW(NULL, NULL, NULL, szIni);

    SetFileAttributesW(szIni, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
    PathMakeSystemFolderW(szFolder);
    return S_OK;
}

EXTERN_C
HRESULT WINAPI
SHRemoveLocalizedName(_In_ PCWSTR pszPath)
{
    WCHAR szFolder[MAX_PATH], szIni[MAX_PATH];
    PCWSTR pszSection, pszKey;
    DWORD dwAttrs;
    HRESULT hr;

    hr = SHELL_GetLocalizedNameLocation(pszPath, szFolder, szIni, &pszSection, &pszKey);
    if (FAILED(hr))
        return hr;

    dwAttrs = GetFileAttributesW(szIni);
    if (dwAttrs == INVALID_FILE_ATTRIBUTES)
        return S_OK;

    SetFileAttributesW(szIni, FILE_ATTRIBUTE_NORMAL);
    WritePrivateProfileStringW(pszSection, pszKey, NULL, szIni);
    WritePrivateProfileStringW(NULL, NULL, NULL, szIni);

    if (!SHELL_IniHasKeys(szIni))
        DeleteFileW(szIni);
    else
        SetFileAttributesW(szIni, dwAttrs);
    return S_OK;
}

EXTERN_C
HRESULT WINAPI
SHGetLocalizedName(
    _In_ PCWSTR pszPath,
    _Out_writes_(cch) PWSTR pszResModule,
    _In_ UINT cch,
    _Out_ int *pidsRes)
{
    WCHAR szFolder[MAX_PATH], szIni[MAX_PATH], szValue[MAX_PATH + 32];
    PCWSTR pszSection, pszKey;
    PWSTR pszModule, pszComma;
    int idsRes;
    HRESULT hr;

    TRACE("(%s, %p, %u, %p)\n", debugstr_w(pszPath), pszResModule, cch, pidsRes);

    if (!pszResModule || !cch || !pidsRes)
        return E_INVALIDARG;

    *pszResModule = UNICODE_NULL;
    *pidsRes = 0;

    hr = SHELL_GetLocalizedNameLocation(pszPath, szFolder, szIni, &pszSection, &pszKey);
    if (FAILED(hr))
        return hr;

    if (!PathIsSystemFolderW(szFolder, 0))
        return E_INVALIDARG;

    if (!GetPrivateProfileStringW(pszSection, pszKey, L"", szValue, _countof(szValue), szIni) || !szValue[0])
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

    pszComma = wcsrchr(szValue, L',');
    if (!pszComma)
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    *pszComma++ = UNICODE_NULL;
    idsRes = _wtoi(pszComma);
    if (idsRes >= 0)
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    pszModule = (szValue[0] == L'@') ? &szValue[1] : szValue;
    if (wcslen(pszModule) >= cch)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);

    StringCchCopyW(pszResModule, cch, pszModule);
    *pidsRes = -idsRes;
    return S_OK;
}

EXTERN_C
HRESULT WINAPI
SHGetDriveMedia(
    _In_ PCWSTR pszDrive,
    _Out_ DWORD *pdwMediaContent)
{
    WCHAR szRoot[] = L"A:\\";
    int iDrive;

    *pdwMediaContent = ARCONTENT_NONE;

    iDrive = PathGetDriveNumberW(pszDrive);
    if (iDrive < 0)
        return E_INVALIDARG;

    szRoot[0] += iDrive;
    switch (GetDriveTypeW(szRoot))
    {
        case DRIVE_UNKNOWN:
        case DRIVE_NO_ROOT_DIR:
            return E_INVALIDARG;
    }

    /* FIXME: optical media (audio CD, DVD movie, blank discs) is not classified; media without a file system is reported as ARCONTENT_NONE */
    if (GetVolumeInformationW(szRoot, NULL, 0, NULL, NULL, NULL, NULL, 0))
        *pdwMediaContent = ARCONTENT_UNKNOWNCONTENT;
    return S_OK;
}

static HRESULT
SHELL_AddDefaultsFromList(
    _In_ HKEY hkey,
    _In_opt_ PCWSTR pszSubKey,
    _In_ IPropertyStore *pStore,
    _In_ PCWSTR pszUser)
{
    WCHAR szList[1024];
    DWORD cbList = sizeof(szList);
    PWSTR pszName, pszNext;
    FILETIME ftNow;

    if (RegGetValueW(hkey, pszSubKey, L"SetDefaultsFor", RRF_RT_REG_SZ, NULL, szList, &cbList) != ERROR_SUCCESS)
        return S_OK;
    if (_wcsnicmp(szList, L"prop:", 5))
        return S_OK;

    GetSystemTimeAsFileTime(&ftNow);
    for (pszName = szList + 5; *pszName; pszName = pszNext)
    {
        CComPtr<IPropertyDescription> pDesc;
        PROPERTYKEY key;
        PROPVARIANT pv;
        VARTYPE vt;

        pszNext = wcschr(pszName, L';');
        if (pszNext)
            *pszNext++ = UNICODE_NULL;
        else
            pszNext = pszName + wcslen(pszName);
        if (!*pszName)
            continue;

        if (FAILED(PSGetPropertyKeyFromName(pszName, &key)))
            continue;

        PropVariantInit(&pv);
        if (SUCCEEDED(pStore->GetValue(key, &pv)) && pv.vt != VT_EMPTY)
        {
            PropVariantClear(&pv);
            continue;
        }

        if (IsEqualPropertyKey(key, PKEY_Author))
        {
            if (FAILED(InitPropVariantFromStringVector(&pszUser, 1, &pv)))
                continue;
        }
        else if (SUCCEEDED(PSGetPropertyDescription(key, IID_PPV_ARG(IPropertyDescription, &pDesc))) &&
                 SUCCEEDED(pDesc->GetPropertyType(&vt)) && vt == VT_FILETIME)
        {
            InitPropVariantFromFileTime(&ftNow, &pv);
        }
        else
        {
            FIXME("No default value for %s\n", debugstr_w(pszName));
            continue;
        }

        pStore->SetValue(key, pv);
        PropVariantClear(&pv);
    }
    return S_OK;
}

EXTERN_C
HRESULT WINAPI
SHAddDefaultPropertiesByExt(
    _In_ PCWSTR pszExt,
    _In_ IPropertyStore *pPropStore)
{
    WCHAR szUser[UNLEN + 1], szKey[MAX_PATH];
    DWORD cchUser = _countof(szUser);

    if (!pszExt || !*pszExt || !pPropStore)
        return E_INVALIDARG;
    if (*pszExt != L'.')
        return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);

    if (!GetUserNameW(szUser, &cchUser))
        szUser[0] = UNICODE_NULL;

    if (SUCCEEDED(StringCchPrintfW(szKey, _countof(szKey), L"SystemFileAssociations\\%s", pszExt)))
        SHELL_AddDefaultsFromList(HKEY_CLASSES_ROOT, szKey, pPropStore, szUser);
    SHELL_AddDefaultsFromList(HKEY_CLASSES_ROOT, L"*", pPropStore, szUser);
    SHELL_AddDefaultsFromList(HKEY_CLASSES_ROOT, L"AllFilesystemObjects", pPropStore, szUser);
    return S_OK;
}

EXTERN_C
HRESULT WINAPI
SHCreateDefaultPropertiesOp(
    _In_ IShellItem *psi,
    _Outptr_ IFileOperation **ppFileOp)
{
    CComPtr<IShellItem2> pItem;
    CComPtr<IPropertyStore> pStore;
    HRESULT hr;

    *ppFileOp = NULL;

    hr = psi->QueryInterface(IID_PPV_ARG(IShellItem2, &pItem));
    if (FAILED(hr))
        return hr;
    hr = pItem->GetPropertyStore(GPS_READWRITE, IID_PPV_ARG(IPropertyStore, &pStore));
    if (FAILED(hr))
        return E_FAIL;

    /* FIXME: applying the defaults needs property change arrays, which propsys does not implement */
    return E_NOTIMPL;
}

EXTERN_C
HRESULT WINAPI
SHSetDefaultProperties(
    _In_opt_ HWND hwnd,
    _In_ IShellItem *psi,
    DWORD dwFileOpFlags,
    _In_opt_ IFileOperationProgressSink *pfops)
{
    CComPtr<IFileOperation> pOperation;
    DWORD dwCookie = 0;
    HRESULT hr;

    hr = SHCreateDefaultPropertiesOp(psi, &pOperation);
    if (FAILED(hr))
        return hr;

    if (hwnd)
        pOperation->SetOwnerWindow(hwnd);
    hr = pOperation->SetOperationFlags(dwFileOpFlags);
    if (SUCCEEDED(hr) && pfops)
        hr = pOperation->Advise(pfops, &dwCookie);
    if (SUCCEEDED(hr))
        hr = pOperation->PerformOperations();
    if (dwCookie)
        pOperation->Unadvise(dwCookie);
    return hr;
}

/*************************************************************************
 *              LinkWindow_RegisterClass (SHELL32.258)
 *
 * https://learn.microsoft.com/en-us/windows/win32/shell/linkwindow-registerclass
 */
EXTERN_C BOOL WINAPI LinkWindow_RegisterClass(VOID)
{
    INITCOMMONCONTROLSEX iccx = { sizeof(iccx), ICC_LINK_CLASS };
    InitCommonControlsEx(&iccx);

    WNDCLASSEXW wcx = { sizeof(wcx) };
    if (!GetClassInfoExW(NULL, L"SysLink", &wcx))
        return FALSE;

    /* Superclassing! */
    wcx.lpszClassName = L"Link Window";
    return RegisterClassExW(&wcx) || (GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
}

/*************************************************************************
 *              LinkWindow_UnregisterClass (SHELL32.259)
 */
EXTERN_C BOOL WINAPI LinkWindow_UnregisterClass(_In_ DWORD dwUnused)
{
    /* Do nothing. This is correct. */
    return TRUE;
}
