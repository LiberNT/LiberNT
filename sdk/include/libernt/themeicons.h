/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Icons that the selected theme draws itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <uxtheme.h>
#include <shlwapi.h>
#include <libernt/lnttheme.h>

/* An icon of the selected theme, NULL when it has none; the caller destroys it */
static inline HICON
ShellLoadThemeIcon(LPCWSTR pszName, INT nSize)
{
    typedef HICON(WINAPI *PFN_LOAD_ICON)(PCWSTR, INT);
    static PFN_LOAD_ICON pLoadIcon;
    static BOOL bLoaded;

    if (!bLoaded)
    {
        HMODULE hEngine = LoadLibraryW(L"lnttheme.dll");

        if (hEngine)
            pLoadIcon = (PFN_LOAD_ICON)GetProcAddress(hEngine, "LntThemeLoadIcon");
        bLoaded = TRUE;
    }
    return pLoadIcon && IsThemeActive() ? pLoadIcon(pszName, nSize) : NULL;
}

/* The theme's name for a program that comes with the system, such as app-notepad */
static inline BOOL
ShellThemeProgramName(LPCWSTR pszPath, LPWSTR pszName, SIZE_T cchName)
{
    WCHAR szRoot[MAX_PATH];
    LPCWSTR pszFile = pszPath ? PathFindFileNameW(pszPath) : NULL;
    DWORD cch;
    BOOL bSystem;

    if (!pszFile || pszFile == pszPath || lstrcmpiW(PathFindExtensionW(pszFile), L".exe"))
        return FALSE;
    cch = GetWindowsDirectoryW(szRoot, ARRAYSIZE(szRoot));
    bSystem = cch && cch < ARRAYSIZE(szRoot) && PathIsPrefixW(szRoot, pszPath);
    if (!bSystem)
    {
        cch = ExpandEnvironmentStringsW(L"%ProgramFiles%\\Internet Explorer", szRoot, ARRAYSIZE(szRoot));
        bSystem = cch && cch <= ARRAYSIZE(szRoot) && PathIsPrefixW(szRoot, pszPath);
    }
    if (!bSystem || (SIZE_T)lstrlenW(pszFile) + ARRAYSIZE(L"app-") > cchName)
        return FALSE;
    lstrcpyW(pszName, L"app-");
    lstrcatW(pszName, pszFile);
    PathRemoveExtensionW(pszName);
    return TRUE;
}
