/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enclave support query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

BOOL
WINAPI
IsEnclaveTypeSupported(
    _In_ DWORD EnclaveType)
{
    /* TODO: SGX and VBS enclaves are not implemented; every type is reported as unsupported */
    UNREFERENCED_PARAMETER(EnclaveType);
    return FALSE;
}
