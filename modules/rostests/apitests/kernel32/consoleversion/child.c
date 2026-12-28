/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report the version seen by a manifested console application.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/rtlfuncs.h>

int main(void)
{
    RTL_OSVERSIONINFOW Native = { sizeof(Native) };
    OSVERSIONINFOEXW Version = { sizeof(Version) };
    OSVERSIONINFOEXW Minimum = { sizeof(Minimum) };
    ULONGLONG Mask = 0;
    DWORD Failures = 0;

    if (!NT_SUCCESS(RtlGetVersion(&Native)) || !GetVersionExW((OSVERSIONINFOW *)&Version))
        return 1;

    if (Native.dwMajorVersion != Version.dwMajorVersion ||
        Native.dwMinorVersion != Version.dwMinorVersion ||
        Native.dwBuildNumber != Version.dwBuildNumber)
        Failures |= 2;

    Minimum.dwMajorVersion = 10;
    VER_SET_CONDITION(Mask, VER_MAJORVERSION, VER_GREATER_EQUAL);
    VER_SET_CONDITION(Mask, VER_MINORVERSION, VER_GREATER_EQUAL);
    VER_SET_CONDITION(Mask, VER_SERVICEPACKMAJOR, VER_GREATER_EQUAL);
    if (!VerifyVersionInfoW(&Minimum, VER_MAJORVERSION | VER_MINORVERSION | VER_SERVICEPACKMAJOR, Mask))
        Failures |= 4;
    return Failures;
}
