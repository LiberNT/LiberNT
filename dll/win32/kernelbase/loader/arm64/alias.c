/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ntdll that x64 code sees in an ARM64X process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../loader.h"

NTSYSAPI BOOLEAN NTAPI RtlIsEcCode(ULONG_PTR CodeAddress);

PCWSTR
BasepResolveModuleAlias(
    _In_ PCWSTR Name,
    _In_ PVOID Caller)
{
    static const UNICODE_STRING Aliased[] = { RTL_CONSTANT_STRING(L"ntdll.dll"), RTL_CONSTANT_STRING(L"ntdll") };
    PIMAGE_NT_HEADERS Headers;
    UNICODE_STRING Requested;

    if (!NtCurrentPeb()->ChpeV2ProcessInfo || !NT_SUCCESS(RtlInitUnicodeStringEx(&Requested, Name)))
        return Name;
    if (!RtlEqualUnicodeString(&Requested, &Aliased[0], TRUE) && !RtlEqualUnicodeString(&Requested, &Aliased[1], TRUE))
        return Name;

    Headers = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
    if (!Headers ||
        (Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 && Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64EC) ||
        RtlIsEcCode((ULONG_PTR)Caller))
    {
        return Name;
    }
    return L"ntdll_chpe.dll";
}
