/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot status data file, shared with ntdll and the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTL_BOOT_STATUS_FILE L"\\SystemRoot\\bootstat.dat"

VOID
NTAPI
RtlpAcquireBootStatusLock(VOID);

VOID
NTAPI
RtlpReleaseBootStatusLock(VOID);

NTSTATUS
NTAPI
RtlpVerifyBootStatusData(
    _In_ HANDLE FileHandle,
    _Out_ PBOOLEAN Verified);

NTSTATUS
NTAPI
RtlpWriteDefaultBootStatusData(
    _In_ HANDLE FileHandle);
