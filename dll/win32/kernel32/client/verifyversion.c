/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check version requirements against the application's version
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>
#include <libernt/versioncheck.h>

BOOL
WINAPI
VerifyVersionInfoW(LPOSVERSIONINFOEXW Version, DWORD Type, DWORDLONG Mask)
{
    OSVERSIONINFOEXW Actual = { sizeof(Actual) };
    NTSTATUS Status;

    /* KernelBase applies the process manifest before comparison. */
    if (!GetVersionExW((LPOSVERSIONINFOW)&Actual))
        return FALSE;

    Status = LntCheckVersion(&Actual, Version, Type, Mask);
    if (NT_SUCCESS(Status))
        return TRUE;

    ASSERT(Status == STATUS_INVALID_PARAMETER || Status == STATUS_REVISION_MISMATCH);
    SetLastError(Status == STATUS_INVALID_PARAMETER ? ERROR_BAD_ARGUMENTS : ERROR_OLD_WIN_VERSION);
    return FALSE;
}

BOOL
WINAPI
VerifyVersionInfoA(LPOSVERSIONINFOEXA Version, DWORD Type, DWORDLONG Mask)
{
    OSVERSIONINFOEXW Wide = { sizeof(Wide) };

    /* No condition selects the localized service-pack description. */
    Wide.dwMajorVersion = Version->dwMajorVersion;
    Wide.dwMinorVersion = Version->dwMinorVersion;
    Wide.dwBuildNumber = Version->dwBuildNumber;
    Wide.dwPlatformId = Version->dwPlatformId;
    Wide.wServicePackMajor = Version->wServicePackMajor;
    Wide.wServicePackMinor = Version->wServicePackMinor;
    Wide.wSuiteMask = Version->wSuiteMask;
    Wide.wProductType = Version->wProductType;
    return VerifyVersionInfoW(&Wide, Type, Mask);
}
