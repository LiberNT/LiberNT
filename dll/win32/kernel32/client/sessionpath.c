/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Console session and session paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

DWORD
WINAPI
WTSGetActiveConsoleSessionId(VOID)
{
    return SharedUserData->ActiveConsoleId;
}

static PVOID
BasepCopyToLocal(const VOID *Source, SIZE_T Size)
{
    PVOID Copy = LocalAlloc(LMEM_FIXED, Size);

    if (Copy)
        RtlCopyMemory(Copy, Source, Size);

    return Copy;
}

BOOL
WINAPI
DosPathToSessionPathW(DWORD SessionId, LPCWSTR Path, LPWSTR *SessionPath)
{
    UNREFERENCED_PARAMETER(SessionId);

    if (!Path || !SessionPath)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *SessionPath = BasepCopyToLocal(Path, (wcslen(Path) + 1) * sizeof(WCHAR));
    return *SessionPath != NULL;
}

BOOL
WINAPI
DosPathToSessionPathA(DWORD SessionId, LPCSTR Path, LPSTR *SessionPath)
{
    UNREFERENCED_PARAMETER(SessionId);

    if (!Path || !SessionPath)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *SessionPath = BasepCopyToLocal(Path, strlen(Path) + 1);
    return *SessionPath != NULL;
}
