/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Code page and duration functions that kernelbase does not have
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
GetCPInfoExA(
    UINT CodePage,
    DWORD dwFlags,
    LPCPINFOEXA lpCPInfoEx)
{
    CPINFOEXW Info;

    if (!lpCPInfoEx)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetCPInfoExW(CodePage, dwFlags, &Info))
        return FALSE;

    C_ASSERT(FIELD_OFFSET(CPINFOEXA, CodePageName) == FIELD_OFFSET(CPINFOEXW, CodePageName));
    RtlCopyMemory(lpCPInfoEx, &Info, FIELD_OFFSET(CPINFOEXA, CodePageName));
    if (!WideCharToMultiByte(CP_ACP, 0, Info.CodePageName, -1, lpCPInfoEx->CodePageName,
                             sizeof(lpCPInfoEx->CodePageName), NULL, NULL))
    {
        lpCPInfoEx->CodePageName[0] = ANSI_NULL;
    }
    return TRUE;
}

ULONG
WINAPI
NlsGetCacheUpdateCount(VOID)
{
    /* TODO: a change of the locale settings is not counted */
    return 0;
}

int
WINAPI
GetDurationFormat(
    _In_ LCID Locale,
    _In_ DWORD dwFlags,
    _In_opt_ CONST SYSTEMTIME *lpDuration,
    _In_ ULONGLONG ullDuration,
    _In_opt_ LPCWSTR lpFormat,
    _Out_writes_opt_(cchDuration) LPWSTR lpDurationStr,
    _In_ int cchDuration)
{
    WCHAR LocaleName[LOCALE_NAME_MAX_LENGTH];

    if (!LCIDToLocaleName(Locale, LocaleName, ARRAYSIZE(LocaleName), 0))
        return 0;

    return GetDurationFormatEx(LocaleName,
                               dwFlags,
                               lpDuration,
                               ullDuration,
                               lpFormat,
                               lpDurationStr,
                               cchDuration);
}
