/*
 * PROJECT:     LiberNT Kernel Security Support Provider Interface Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entropy source functions of cng.sys
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

typedef PVOID ENTROPY_SOURCE_HANDLE;

/* FIXME: Windows 11 accepts types 1 to 3; that 3 is the high push one follows the order of the Windows 10 RNG paper only */
typedef enum _ENTROPY_SOURCE_TYPE
{
    ENTROPY_SOURCE_TYPE_HIGH_PUSH = 3
} ENTROPY_SOURCE_TYPE;

NTSTATUS
NTAPI
EntropyRegisterSource(
    _Out_ ENTROPY_SOURCE_HANDLE *phEntropySource,
    _In_ ENTROPY_SOURCE_TYPE entropySourceType,
    _In_ PCWSTR entropySourceName);

NTSTATUS
NTAPI
EntropyUnregisterSource(
    _In_ ENTROPY_SOURCE_HANDLE hEntropySource);

NTSTATUS
NTAPI
EntropyProvideData(
    _In_ ENTROPY_SOURCE_HANDLE hEntropySource,
    _In_reads_bytes_(cbData) const UCHAR *pbData,
    _In_ SIZE_T cbData,
    _In_ ULONG entropyEstimateInMilliBits);
