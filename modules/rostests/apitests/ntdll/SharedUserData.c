/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the version and processor fields of KUSER_SHARED_DATA
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(SharedUserData)
{
    PPEB Peb = NtCurrentPeb();
    RTL_OSVERSIONINFOEXW Version;
    SYSTEM_INFO Info;

    ok_dec(SharedUserData->NtMajorVersion, Peb->OSMajorVersion);
    ok_dec(SharedUserData->NtMinorVersion, Peb->OSMinorVersion);
    ok_dec(SharedUserData->NtBuildNumber, Peb->OSBuildNumber);
    ok(SharedUserData->NtBuildNumber >= 10240, "NtBuildNumber is %lu\n", SharedUserData->NtBuildNumber);

    ok_hex(SharedUserData->SuiteMask, VER_SUITE_TERMINAL | VER_SUITE_SINGLEUSERTS);
    RtlZeroMemory(&Version, sizeof(Version));
    Version.dwOSVersionInfoSize = sizeof(Version);
    ok_ntstatus(RtlGetVersion((PRTL_OSVERSIONINFOW)&Version), STATUS_SUCCESS);
    ok_hex(Version.wSuiteMask, VER_SUITE_SINGLEUSERTS);

    GetNativeSystemInfo(&Info);
    ok(Info.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_UNKNOWN, "No native architecture\n");
    ok_dec(SharedUserData->NativeProcessorArchitecture, Info.wProcessorArchitecture);
    ok(SharedUserData->CyclesPerYield != 0, "The cost of a processor yield was not measured\n");
    ok(SharedUserData->NumberOfPhysicalPages != 0, "No physical pages\n");
    ok(SharedUserData->FullNumberOfPhysicalPages == SharedUserData->NumberOfPhysicalPages, "FullNumberOfPhysicalPages %I64u, NumberOfPhysicalPages %lu\n",
       SharedUserData->FullNumberOfPhysicalPages, SharedUserData->NumberOfPhysicalPages);
}
