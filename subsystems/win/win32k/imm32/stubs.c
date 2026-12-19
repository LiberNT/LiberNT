/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The imm32.dll exports not written yet: each fails with ERROR_CALL_NOT_IMPLEMENTED
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>

/* TODO: each function below is an export still to be written */

ULONG_PTR WINAPI ImmSetHotKey(ULONG_PTR A1, ULONG_PTR A2, ULONG_PTR A3, ULONG_PTR A4)
{
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    UNREFERENCED_PARAMETER(A3);
    UNREFERENCED_PARAMETER(A4);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}
