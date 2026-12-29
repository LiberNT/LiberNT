/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Drive the native heap's page allocation and protection operations from PLV3
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/exfuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>

BOOLEAN
CheckNativeSystem(PSYSTEM_BASIC_INFORMATION Basic)
{
    SYSTEM_BASIC_INFORMATION Pair[2];
    PVOID ReadOnly = RtlGetCurrentPeb()->AnsiCodePageData;
    ULONG Length = 0;
    NTSTATUS Status;

    C_ASSERT(sizeof(*Basic) == 64);
    C_ASSERT(FIELD_OFFSET(SYSTEM_BASIC_INFORMATION, NumberOfProcessors) == 56);
    if (NtQuerySystemInformation((SYSTEM_INFORMATION_CLASS)-1, NULL, 0, NULL) != STATUS_INVALID_INFO_CLASS ||
        NtQuerySystemInformation(SystemBasicInformation, NULL, 0, &Length) != STATUS_INFO_LENGTH_MISMATCH ||
        Length != sizeof(*Basic) ||
        NtQuerySystemInformation(SystemBasicInformation, NULL, sizeof(*Basic), NULL) != STATUS_ACCESS_VIOLATION ||
        NtQuerySystemInformation(SystemBasicInformation, ReadOnly, sizeof(*Basic), NULL) != STATUS_ACCESS_VIOLATION)
    {
        return FALSE;
    }

    Pair[0].PageSize = MAXULONG;
    Length = 0;
    if (NtQuerySystemInformation(SystemBasicInformation, Pair, sizeof(Pair), &Length) != STATUS_INFO_LENGTH_MISMATCH ||
        Length != sizeof(*Basic) || Pair[0].PageSize != MAXULONG ||
        NtQuerySystemInformation(SystemBasicInformation, Pair, sizeof(*Basic), ReadOnly) != STATUS_ACCESS_VIOLATION ||
        Pair[0].PageSize != MAXULONG)
    {
        return FALSE;
    }
    Status = NtQuerySystemInformation(SystemBasicInformation, Pair, sizeof(*Basic), NULL);
    if (!NT_SUCCESS(Status) || Pair[0].PageSize != PAGE_SIZE)
        return FALSE;

    Length = 0;
    Status = NtQuerySystemInformation(SystemBasicInformation, Basic, sizeof(*Basic), &Length);
    return NT_SUCCESS(Status) && Length == sizeof(*Basic) && !Basic->Reserved &&
           Basic->TimerResolution && Basic->TimerResolution == Pair[0].TimerResolution &&
           Basic->PageSize == PAGE_SIZE && Basic->NumberOfPhysicalPages &&
           Basic->NumberOfPhysicalPages == SharedUserData->NumberOfPhysicalPages &&
           Basic->LowestPhysicalPageNumber <= Basic->HighestPhysicalPageNumber &&
           Basic->NumberOfPhysicalPages - 1 <= Basic->HighestPhysicalPageNumber - Basic->LowestPhysicalPageNumber &&
           Basic->AllocationGranularity == MM_ALLOCATION_GRANULARITY &&
           Basic->MinimumUserModeAddress == MM_ALLOCATION_GRANULARITY &&
           Basic->MaximumUserModeAddress == (ULONG_PTR)MI_HIGHEST_USER_ADDRESS &&
           Basic->NumberOfProcessors == 1 && Basic->ActiveProcessorsAffinityMask == 1;
}

static BOOLEAN
CheckRegion(PVOID Base, PVOID Allocation, SIZE_T Length, ULONG State, ULONG Protection)
{
    MEMORY_BASIC_INFORMATION Info;
    SIZE_T Returned = 0;
    NTSTATUS Status;

    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  Base,
                                  MemoryBasicInformation,
                                  &Info,
                                  sizeof(Info),
                                  &Returned);
    if (!NT_SUCCESS(Status) || Returned != sizeof(Info) || Info.BaseAddress != Base ||
        Info.AllocationBase != Allocation || Info.State != State || Info.Protect != Protection)
        return FALSE;
    if (State == MEM_FREE)
        return !Info.Type && Info.RegionSize >= Length;
    return Info.Type == MEM_PRIVATE && Info.AllocationProtect == PAGE_READWRITE && Info.RegionSize == Length;
}

ULONG_PTR
CheckNativeMemory(VOID)
{
    MEMORY_BASIC_INFORMATION Info;
    PVOID Base = NULL, Page, Released;
    SIZE_T Bytes = PAGE_SIZE + 1;
    SIZE_T Returned;
    ULONG Previous;
    volatile ULONG64 *First, *Second;
    BOOLEAN Passed = FALSE;
    NTSTATUS Status;

    Status = NtAllocateVirtualMemory(NtCurrentProcess(),
                                     &Base,
                                     0,
                                     &Bytes,
                                     MEM_RESERVE | MEM_COMMIT,
                                     PAGE_READWRITE);
    if (!NT_SUCCESS(Status) || !Base)
        return 0;
    if (Bytes != 2ULL * PAGE_SIZE || ((ULONG_PTR)Base & (PAGE_SIZE - 1)) ||
        !CheckRegion(Base, Base, Bytes, MEM_COMMIT, PAGE_READWRITE))
        goto Cleanup;

    First = Base;
    Second = (volatile ULONG64 *)((PUCHAR)Base + PAGE_SIZE);
    if (*First || *Second)
        goto Cleanup;
    *First = 0x6264;
    *Second = 0x1234;
    Page = Base;
    Bytes = 1;
    Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                    &Page,
                                    &Bytes,
                                    PAGE_READONLY,
                                    &Previous);
    if (!NT_SUCCESS(Status) || Page != Base || Bytes != PAGE_SIZE || Previous != PAGE_READWRITE ||
        NtQuerySystemTime(Base) != STATUS_ACCESS_VIOLATION || *First != 0x6264 || *Second != 0x1234 ||
        !CheckRegion(Base, Base, PAGE_SIZE, MEM_COMMIT, PAGE_READONLY) ||
        !CheckRegion((PVOID)Second, Base, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE))
        goto Cleanup;

    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  Base,
                                  MemoryBasicInformation,
                                  &Info,
                                  sizeof(Info) - 1,
                                  &Returned);
    if (Status != STATUS_INFO_LENGTH_MISMATCH)
        goto Cleanup;
    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  Base,
                                  MemoryBasicInformation,
                                  &Info,
                                  sizeof(Info),
                                  Base);
    if (Status != STATUS_ACCESS_VIOLATION || *First != 0x6264)
        goto Cleanup;
    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  Base,
                                  MemoryBasicInformation,
                                  &Info,
                                  sizeof(Info),
                                  NULL);
    if (!NT_SUCCESS(Status) || Info.Protect != PAGE_READONLY)
        goto Cleanup;
    Page = (PVOID)Second;
    Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                    &Page,
                                    &Bytes,
                                    PAGE_READONLY,
                                    Base);
    if (Status != STATUS_ACCESS_VIOLATION || *First != 0x6264 || *Second != 0x1234 ||
        !CheckRegion(Page, Base, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE))
        goto Cleanup;
    Status = NtFreeVirtualMemory(NtCurrentProcess(),
                                 &Page,
                                 &Bytes,
                                 MEM_DECOMMIT);
    if (!NT_SUCCESS(Status) || Page != Second || Bytes != PAGE_SIZE ||
        !CheckRegion(Page, Base, PAGE_SIZE, MEM_RESERVE, 0))
        goto Cleanup;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(),
                                     &Page,
                                     0,
                                     &Bytes,
                                     MEM_COMMIT,
                                     PAGE_READWRITE);
    Passed = NT_SUCCESS(Status) && Page == Second && Bytes == PAGE_SIZE && !*Second && *First == 0x6264;

Cleanup:
    Released = Base;
    Bytes = 0;
    Status = NtFreeVirtualMemory(NtCurrentProcess(),
                                 &Released,
                                 &Bytes,
                                 MEM_RELEASE);
    if (!NT_SUCCESS(Status) || !Passed || !CheckRegion(Base, NULL, 2ULL * PAGE_SIZE, MEM_FREE, PAGE_NOACCESS))
        return 0;
    return (ULONG_PTR)Base;
}

BOOLEAN
CheckNativeStack(PTEB Teb)
{
    PUCHAR Top = Teb->NtTib.StackBase;
    PUCHAR Limit = Teb->NtTib.StackLimit;
    PVOID Bottom = Teb->DeallocationStack;
    const SIZE_T Guard = (SIZE_T)MM_USER_STACK_GUARD_PAGES * PAGE_SIZE;

    return Limit == Top - 4 * PAGE_SIZE &&
           CheckRegion(Limit, Bottom, Top - Limit, MEM_COMMIT, PAGE_READWRITE) &&
           CheckRegion(Limit - Guard, Bottom, Guard, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD) &&
           CheckRegion(Bottom, Bottom, Limit - Guard - (PUCHAR)Bottom, MEM_RESERVE, 0);
}
