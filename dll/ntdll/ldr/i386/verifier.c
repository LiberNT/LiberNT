/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x86 verifier-provider exception status contract
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <ntdll.h>

NTSTATUS
LdrpArchVerifierExceptionStatus(NTSTATUS ExceptionStatus)
{
    UNREFERENCED_PARAMETER(ExceptionStatus);
    return STATUS_DLL_INIT_FAILED;
}
