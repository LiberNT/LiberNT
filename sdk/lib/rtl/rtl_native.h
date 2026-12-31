/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waiting on addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtl.h"

NTSTATUS
NTAPI
RtlWaitOnAddress(
    _In_ const VOID *Address,
    _In_ const VOID *CompareAddress,
    _In_ SIZE_T AddressSize,
    _In_opt_ const LARGE_INTEGER *Timeout);

VOID
NTAPI
RtlWakeAddressAll(
    _In_ const VOID *Address);

VOID
NTAPI
RtlWakeAddressSingle(
    _In_ const VOID *Address);
