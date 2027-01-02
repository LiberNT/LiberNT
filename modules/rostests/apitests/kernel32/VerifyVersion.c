/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Version comparison order, masks and Win32 status translation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
CheckVersion(BOOL Native,
             OSVERSIONINFOEXW *Version,
             DWORD Fields,
             ULONGLONG Conditions,
             NTSTATUS Expected,
             int Line)
{
    OSVERSIONINFOEXA Ansi = { sizeof(Ansi) };
    DWORD Error, ExpectedError;
    NTSTATUS Status;
    BOOL Match;

    if (Native)
    {
        Status = RtlVerifyVersionInfo(Version, Fields, Conditions);
        ok(Status == Expected, "Line %d: RTL returned %#lx, expected %#lx\n", Line, Status, Expected);
        return;
    }

    Ansi.dwMajorVersion = Version->dwMajorVersion;
    Ansi.dwMinorVersion = Version->dwMinorVersion;
    Ansi.dwBuildNumber = Version->dwBuildNumber;
    Ansi.dwPlatformId = Version->dwPlatformId;
    Ansi.wServicePackMajor = Version->wServicePackMajor;
    Ansi.wServicePackMinor = Version->wServicePackMinor;
    Ansi.wSuiteMask = Version->wSuiteMask;
    Ansi.wProductType = Version->wProductType;

    ExpectedError = Expected == STATUS_SUCCESS ? 0x1234 :
                    Expected == STATUS_INVALID_PARAMETER ? ERROR_BAD_ARGUMENTS : ERROR_OLD_WIN_VERSION;
    SetLastError(0x1234);
    Match = VerifyVersionInfoW(Version, Fields, Conditions);
    Error = GetLastError();
    ok(Match == (Expected == STATUS_SUCCESS), "Line %d: W returned %d\n", Line, Match);
    ok(Error == ExpectedError, "Line %d: W error %lu, expected %lu\n", Line, Error, ExpectedError);

    SetLastError(0x1234);
    Match = VerifyVersionInfoA(&Ansi, Fields, Conditions);
    Error = GetLastError();
    ok(Match == (Expected == STATUS_SUCCESS), "Line %d: A returned %d\n", Line, Match);
    ok(Error == ExpectedError, "Line %d: A error %lu, expected %lu\n", Line, Error, ExpectedError);
}

static void
TestVersion(BOOL Native)
{
    OSVERSIONINFOEXW Current = { sizeof(Current) }, Version;
    DWORD Fields;
    ULONGLONG Conditions;
    BOOL HaveVersion;

    /* Native and manifested processes can see different version numbers. */
    HaveVersion = Native ? RtlGetVersion((PRTL_OSVERSIONINFOW)&Current) == STATUS_SUCCESS :
                           GetVersionExW((LPOSVERSIONINFOW)&Current);
    ok(HaveVersion, "Could not read the current version (native %d)\n", Native);
    if (!HaveVersion)
        return;

#define Check(Fields, Mask, Status) CheckVersion(Native, &Version, Fields, Mask, Status, __LINE__)
    Version = Current;
    Check(0, 0, STATUS_INVALID_PARAMETER);
    Check(VER_MAJORVERSION, 0, STATUS_SUCCESS);
    Check(VER_BUILDNUMBER, 0, STATUS_REVISION_MISMATCH);
    Check(VER_BUILDNUMBER, 1ULL << 16, STATUS_SUCCESS);
    Check(VER_MAJORVERSION, VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER), STATUS_SUCCESS);
    Check(VER_SERVICEPACKMINOR, VerSetConditionMask(0, VER_SERVICEPACKMINOR, VER_GREATER), STATUS_REVISION_MISMATCH);

    ++Version.wServicePackMinor;
    Conditions = VerSetConditionMask(0, VER_SERVICEPACKMINOR, VER_EQUAL);
    Check(VER_SERVICEPACKMINOR, Conditions, STATUS_REVISION_MISMATCH);
    Fields = VER_SERVICEPACKMAJOR | VER_SERVICEPACKMINOR;
    Conditions = VerSetConditionMask(Conditions, VER_SERVICEPACKMAJOR, VER_LESS);
    Check(Fields, Conditions, STATUS_SUCCESS);
    Conditions = VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL);
    Conditions = VerSetConditionMask(Conditions, VER_MINORVERSION, VER_LESS);
    Fields |= VER_MAJORVERSION | VER_MINORVERSION;
    Check(Fields, Conditions, STATUS_REVISION_MISMATCH);
    --Version.dwMajorVersion;
    Check(Fields, Conditions, STATUS_SUCCESS);

    Version = Current;
    Version.dwMajorVersion = MAXDWORD;
    Version.dwBuildNumber = MAXDWORD;
    Conditions = VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER);
    Conditions = VerSetConditionMask(Conditions, VER_BUILDNUMBER, VER_GREATER);
    Check(VER_MAJORVERSION, Conditions, STATUS_SUCCESS);
    Check(VER_BUILDNUMBER, Conditions, STATUS_SUCCESS);
    Check(VER_MAJORVERSION | VER_BUILDNUMBER, Conditions, STATUS_SUCCESS);
    Version.dwBuildNumber = Current.dwBuildNumber;
    Check(VER_MAJORVERSION | VER_BUILDNUMBER, Conditions, STATUS_REVISION_MISMATCH);

    Version = Current;
    Conditions = VerSetConditionMask(0, VER_SUITENAME, VER_EQUAL);
    Version.wSuiteMask = 0;
    Check(VER_SUITENAME, Conditions, STATUS_SUCCESS);
    Version.wSuiteMask = 1;
    Check(VER_SUITENAME, Conditions, STATUS_INVALID_PARAMETER);
    Check(VER_SUITENAME | VER_PRODUCT_TYPE, Conditions, STATUS_INVALID_PARAMETER);
    Version.wSuiteMask = Current.wSuiteMask;
    Check(VER_SUITENAME, VerSetConditionMask(0, VER_SUITENAME, VER_AND), STATUS_SUCCESS);
    Version.wProductType = 0xff;
    Check(VER_PRODUCT_TYPE, VerSetConditionMask(0, VER_PRODUCT_TYPE, VER_LESS), STATUS_SUCCESS);
#undef Check
}

START_TEST(VerifyVersion)
{
    const ULONGLONG Tagged = 1ULL << 63;
    ULONGLONG Mask;

    ok(VerSetConditionMask(7, 0, VER_LESS) == 0, "Empty type must clear the mask\n");
    Mask = VerSetConditionMask(1, VER_MINORVERSION, VER_LESS);
    ok(Mask == (Tagged | 5), "Condition bits were not accumulated\n");
    Mask = VerSetConditionMask(0, VER_MAJORVERSION | VER_MINORVERSION, VER_EQUAL);
    ok(Mask == (Tagged | 8), "Wrong field for combined type\n");
    ok(VerSetConditionMask(0, VER_PRODUCT_TYPE, 8) == Tagged, "Expected a three-bit condition\n");
    TestVersion(TRUE);
    TestVersion(FALSE);
}
