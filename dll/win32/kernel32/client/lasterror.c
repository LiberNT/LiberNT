/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Last error of a failed native call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

DWORD
WINAPI
BaseSetLastNTError(
    _In_ NTSTATUS Status)
{
    DWORD Error = RtlNtStatusToDosError(Status);

    SetLastError(Error);
    return Error;
}
