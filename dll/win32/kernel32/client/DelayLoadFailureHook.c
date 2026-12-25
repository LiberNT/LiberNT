/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports a delay-loaded module or procedure that is missing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

FARPROC
WINAPI
DelayLoadFailureHook(
    _In_ LPCSTR pszDllName,
    _In_ LPCSTR pszProcName)
{
    ULONG_PTR Arguments[] = { (ULONG_PTR)pszDllName, (ULONG_PTR)pszProcName };

    RaiseException(ERROR_DELAY_LOAD_FAILED, EXCEPTION_NONCONTINUABLE, ARRAYSIZE(Arguments), Arguments);
    return NULL;
}
