/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the version and processor fields of KUSER_SHARED_DATA
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
USHORT
ArchitectureOfMachine(
    _In_ USHORT Machine)
{
    switch (Machine)
    {
        case IMAGE_FILE_MACHINE_I386:
            return PROCESSOR_ARCHITECTURE_INTEL;
        case IMAGE_FILE_MACHINE_AMD64:
            return PROCESSOR_ARCHITECTURE_AMD64;
        case IMAGE_FILE_MACHINE_ARM64:
            return PROCESSOR_ARCHITECTURE_ARM64;
        case IMAGE_FILE_MACHINE_ARMNT:
            return PROCESSOR_ARCHITECTURE_ARM;
        case IMAGE_FILE_MACHINE_RISCV64:
            return PROCESSOR_ARCHITECTURE_RISCV64;
        default:
            return PROCESSOR_ARCHITECTURE_UNKNOWN;
    }
}

START_TEST(SharedUserData)
{
    PPEB Peb = NtCurrentPeb();
    RTL_OSVERSIONINFOEXW Version;
    USHORT ProcessMachine = 0, NativeMachine = 0;

    ok_dec(SharedUserData->NtMajorVersion, Peb->OSMajorVersion);
    ok_dec(SharedUserData->NtMinorVersion, Peb->OSMinorVersion);
    ok_dec(SharedUserData->NtBuildNumber, Peb->OSBuildNumber);
    ok(SharedUserData->NtBuildNumber >= 10240, "NtBuildNumber is %lu\n", SharedUserData->NtBuildNumber);

    ok_hex(SharedUserData->SuiteMask, VER_SUITE_TERMINAL | VER_SUITE_SINGLEUSERTS);
    RtlZeroMemory(&Version, sizeof(Version));
    Version.dwOSVersionInfoSize = sizeof(Version);
    ok_ntstatus(RtlGetVersion((PRTL_OSVERSIONINFOW)&Version), STATUS_SUCCESS);
    ok_hex(Version.wSuiteMask, VER_SUITE_SINGLEUSERTS);

    /* GetNativeSystemInfo describes the emulated processor to a program that runs under emulation */
    ok(IsWow64Process2(GetCurrentProcess(), &ProcessMachine, &NativeMachine), "IsWow64Process2 failed: %lu\n", GetLastError());
    ok_dec(SharedUserData->NativeProcessorArchitecture, ArchitectureOfMachine(NativeMachine));
    ok(SharedUserData->CyclesPerYield != 0, "The cost of a processor yield was not measured\n");
    /* Every x86 pause takes several cycles, so on an x86 processor one is what a counter that did not move gives */
    if (SharedUserData->NativeProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ||
        SharedUserData->NativeProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64)
        ok(SharedUserData->CyclesPerYield > 1, "The cycle counter did not move while the yield was measured\n");
    trace("A processor yield takes %u cycles on native architecture %u\n", SharedUserData->CyclesPerYield,
          SharedUserData->NativeProcessorArchitecture);
    ok(SharedUserData->NumberOfPhysicalPages != 0, "No physical pages\n");
    ok(SharedUserData->FullNumberOfPhysicalPages == SharedUserData->NumberOfPhysicalPages, "FullNumberOfPhysicalPages %I64u, NumberOfPhysicalPages %lu\n",
       SharedUserData->FullNumberOfPhysicalPages, SharedUserData->NumberOfPhysicalPages);
}
