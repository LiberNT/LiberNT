/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Calling the window manager through its registered callout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/win32callout.h>

NTSTATUS
NTAPI
PsInvokeWin32Callout(
    _In_ W32_CALLOUT_OPERATION Operation,
    _Inout_ PVOID Parameters);

BOOLEAN
NTAPI
PsWin32CalloutsEstablished(VOID);

NTSTATUS
NTAPI
PspInvokeW32JobCallout(
    _In_ PEJOB Job,
    _In_ ULONG Event,
    _In_opt_ PVOID Data);
