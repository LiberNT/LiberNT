/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare a requested version with a native or manifested version
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LNT_VERSION_MASK_TAG (1ULL << 63)

static inline ULONG
LntVersionShift(ULONG Type)
{
    ULONG Shift = 0;

    ASSERT(Type != 0);
    /* VerSetConditionMask selects the highest field when passed several. */
    while (Type >>= 1)
        Shift += VER_NUM_BITS_PER_CONDITION_MASK;

    return Shift & 63;
}

static inline UCHAR
LntVersionCondition(ULONGLONG Mask, ULONG Field)
{
    ASSERT(Field != 0);
    ASSERT((Field & (Field - 1)) == 0);

    if (Mask & LNT_VERSION_MASK_TAG)
        return (UCHAR)((Mask >> LntVersionShift(Field)) & VER_CONDITION_MASK);

    /* Windows 11 also accepts masks supplied without VerSetConditionMask.
     * Single-bit probes locate three byte-wide conditions in these masks. */
    switch (Field)
    {
        case VER_MINORVERSION: return (UCHAR)(Mask >> 2);
        case VER_MAJORVERSION: return (UCHAR)(Mask >> 4);
        case VER_BUILDNUMBER:  return (UCHAR)(Mask >> 16);
        default:               return 0;
    }
}

static inline BOOLEAN
LntVersionMatches(LONG Actual, LONG Requested, UCHAR Condition)
{
    switch (Condition)
    {
        case VER_EQUAL:         return Actual == Requested;
        case VER_GREATER:       return Actual > Requested;
        case VER_GREATER_EQUAL: return Actual >= Requested;
        case VER_LESS:          return Actual < Requested;
        case VER_LESS_EQUAL:    return Actual <= Requested;
        default:                return FALSE;
    }
}

static inline NTSTATUS
LntCheckVersion(const RTL_OSVERSIONINFOEXW *Actual,
                const RTL_OSVERSIONINFOEXW *Requested,
                ULONG Fields,
                ULONGLONG Mask)
{
    UCHAR Condition;
    USHORT Suites;

    ASSERT(Actual != NULL);
    ASSERT(Actual->dwOSVersionInfoSize == sizeof(*Actual));
    if (Fields == 0)
        return STATUS_INVALID_PARAMETER;

    if ((Fields & VER_SUITENAME) && Requested->wSuiteMask)
    {
        Suites = Actual->wSuiteMask & Requested->wSuiteMask;
        switch (LntVersionCondition(Mask, VER_SUITENAME))
        {
            case VER_AND:
                if (Suites != Requested->wSuiteMask)
                    return STATUS_REVISION_MISMATCH;
                break;
            case VER_OR:
                if (!Suites)
                    return STATUS_REVISION_MISMATCH;
                break;
            default:
                return STATUS_INVALID_PARAMETER;
        }
    }

    /* These fields are independent even if the major version differs. */
    if ((Fields & VER_PRODUCT_TYPE) &&
        !LntVersionMatches(Actual->wProductType, Requested->wProductType, LntVersionCondition(Mask, VER_PRODUCT_TYPE)))
        return STATUS_REVISION_MISMATCH;

    if ((Fields & VER_PLATFORMID) &&
        !LntVersionMatches((LONG)Actual->dwPlatformId, (LONG)Requested->dwPlatformId, LntVersionCondition(Mask, VER_PLATFORMID)))
        return STATUS_REVISION_MISMATCH;

    if ((Fields & VER_BUILDNUMBER) &&
        !LntVersionMatches((LONG)Actual->dwBuildNumber, (LONG)Requested->dwBuildNumber, LntVersionCondition(Mask, VER_BUILDNUMBER)))
        return STATUS_REVISION_MISMATCH;

    /* For the ordered version tuple, carry the first non-equality operator
     * down to the first difference. The final SP minor test includes ties. */
    Condition = VER_EQUAL;
    if (Fields & VER_MAJORVERSION)
    {
        Condition = LntVersionCondition(Mask, VER_MAJORVERSION);
        if (Actual->dwMajorVersion != Requested->dwMajorVersion)
            return LntVersionMatches((LONG)Actual->dwMajorVersion, (LONG)Requested->dwMajorVersion, Condition) ?
                   STATUS_SUCCESS : STATUS_REVISION_MISMATCH;
    }

    if (Fields & VER_MINORVERSION)
    {
        if (Condition == VER_EQUAL)
            Condition = LntVersionCondition(Mask, VER_MINORVERSION);
        if (Actual->dwMinorVersion != Requested->dwMinorVersion)
            return LntVersionMatches((LONG)Actual->dwMinorVersion, (LONG)Requested->dwMinorVersion, Condition) ?
                   STATUS_SUCCESS : STATUS_REVISION_MISMATCH;
    }

    if (Fields & VER_SERVICEPACKMAJOR)
    {
        if (Condition == VER_EQUAL)
            Condition = LntVersionCondition(Mask, VER_SERVICEPACKMAJOR);
        if (Actual->wServicePackMajor != Requested->wServicePackMajor)
            return LntVersionMatches(Actual->wServicePackMajor, Requested->wServicePackMajor, Condition) ?
                   STATUS_SUCCESS : STATUS_REVISION_MISMATCH;
    }

    if (Fields & VER_SERVICEPACKMINOR)
    {
        if (Condition == VER_EQUAL)
            Condition = LntVersionCondition(Mask, VER_SERVICEPACKMINOR);
        if (!LntVersionMatches(Actual->wServicePackMinor, Requested->wServicePackMinor, Condition))
            return STATUS_REVISION_MISMATCH;
    }

    return STATUS_SUCCESS;
}
