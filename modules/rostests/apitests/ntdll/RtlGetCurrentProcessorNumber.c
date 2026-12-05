/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the current processor number on every processor and the counts in KUSER_SHARED_DATA
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#if defined(_M_ARM64)
static
ULONG64
ReadProcessorNumberRegister(VOID)
{
    ULONG64 Value;

    __asm__ __volatile__("mrs %0, tpidrro_el0" : "=r"(Value));
    return Value;
}
#endif

START_TEST(RtlGetCurrentProcessorNumber)
{
    ULONG Count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    WORD Groups = GetActiveProcessorGroupCount();
    DWORD_PTR OldAffinity;
    PROCESSOR_NUMBER Number;
    ULONG Processor;

    ok(Count != 0, "GetActiveProcessorCount failed, error %lu\n", GetLastError());
    ok(Groups != 0, "GetActiveProcessorGroupCount failed, error %lu\n", GetLastError());
    ok(SharedUserData->ActiveProcessorCount == Count, "ActiveProcessorCount is %lu, expected %lu\n",
       SharedUserData->ActiveProcessorCount, Count);
    ok(SharedUserData->ActiveGroupCount == Groups, "ActiveGroupCount is %u, expected %u\n",
       (UINT)SharedUserData->ActiveGroupCount, (UINT)Groups);

    if (Groups != 1)
    {
        skip("%u processor groups\n", (UINT)Groups);
        return;
    }

    OldAffinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    ok(OldAffinity != 0, "SetThreadAffinityMask failed, error %lu\n", GetLastError());
    for (Processor = 0; Processor < Count && Processor < sizeof(DWORD_PTR) * 8; Processor++)
    {
        ok(SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << Processor) != 0,
           "SetThreadAffinityMask(%lu) failed, error %lu\n", Processor, GetLastError());
        Sleep(1);

        ok(NtGetCurrentProcessorNumber() == Processor, "NtGetCurrentProcessorNumber is %lu on %lu\n",
           NtGetCurrentProcessorNumber(), Processor);
        ok(RtlGetCurrentProcessorNumber() == Processor, "RtlGetCurrentProcessorNumber is %lu on %lu\n",
           RtlGetCurrentProcessorNumber(), Processor);
        ok(GetCurrentProcessorNumber() == Processor, "GetCurrentProcessorNumber is %lu on %lu\n",
           GetCurrentProcessorNumber(), Processor);

        memset(&Number, 0xAA, sizeof(Number));
        GetCurrentProcessorNumberEx(&Number);
        ok(Number.Group == 0, "GetCurrentProcessorNumberEx group is %u on %lu\n", (UINT)Number.Group, Processor);
        ok(Number.Number == Processor, "GetCurrentProcessorNumberEx number is %u on %lu\n", (UINT)Number.Number, Processor);
        ok(Number.Reserved == 0, "GetCurrentProcessorNumberEx reserved is %u on %lu\n", (UINT)Number.Reserved, Processor);

#if defined(_M_ARM64)
        ok(ReadProcessorNumberRegister() == Processor, "TPIDRRO_EL0 is 0x%llx on %lu\n",
           ReadProcessorNumberRegister(), Processor);
#endif
    }
    SetThreadAffinityMask(GetCurrentThread(), OldAffinity);
}
