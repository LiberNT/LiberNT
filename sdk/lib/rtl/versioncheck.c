/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native version queries and condition masks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>
#include <libernt/versioncheck.h>

ULONGLONG
NTAPI
VerSetConditionMask(ULONGLONG Mask, ULONG Type, UCHAR Condition)
{
    ULONGLONG Bits = Condition & VER_CONDITION_MASK;

    if (!Type)
        return 0;

    return LNT_VERSION_MASK_TAG | Mask | (Bits << LntVersionShift(Type));
}

NTSTATUS
NTAPI
RtlVerifyVersionInfo(PRTL_OSVERSIONINFOEXW Version, ULONG Type, ULONGLONG Mask)
{
    RTL_OSVERSIONINFOEXW Actual = { sizeof(Actual) };
    NTSTATUS Status;

    Status = RtlGetVersion((PRTL_OSVERSIONINFOW)&Actual);
    if (!NT_SUCCESS(Status))
        return Status;

    return LntCheckVersion(&Actual, Version, Type, Mask);
}
