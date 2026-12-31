/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     MmCopyMemory copies whole RAM pages and reports where it stopped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntfault.c"
#include <hostrt.h>

#define FRAMES 4
#define VIRTUAL_PAGE(Page) (MM_SYSTEM_BASE + (ULONG64)(Page) * PAGE_SIZE)
#define MM_SYSTEM_BASE 0xFFFFF80000000000ULL

MI_SYSTEM MiSystem;
MI_PROCESS_MANAGER MiProcessManager;
static UCHAR Pages[FRAMES][PAGE_SIZE];
static ULONG Maps, Unmaps, WindowMaps, WindowUnmaps, Translations;
static ULONG64 FailFrame;

BOOLEAN MiFrameIsRam(ULONG64 Frame) { return Frame == 1 || Frame == 2; }

static PVOID MapPage(ULONG64 Frame)
{
    Maps++;
    return Frame >= FRAMES || Frame == FailFrame ? NULL : Pages[Frame];
}

PVOID MiArchMapFrame(ULONG64 Frame) { return MapPage(Frame); }

VOID MiArchUnmapFrame(PVOID Mapping)
{
    HOST_CHECK(Mapping != NULL);
    Unmaps++;
}

PVOID MiPfnWindowMap(PMI_PFN_DATABASE Db, ULONG Frame)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Frame >= Db->DirectFrames && Frame < Db->FrameCount);
    WindowMaps++;
    return MapPage(Frame);
}

VOID MiPfnWindowUnmap(PMI_PFN_DATABASE Db, PVOID Mapping)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Mapping != NULL);
    WindowUnmaps++;
    Unmaps++;
}

BOOLEAN MmIsSessionAddress(PVOID Address)
{
    (void)Address;
    return FALSE;
}

BOOLEAN MiArchIsSelfMapAddress(ULONG64 Address)
{
    (void)Address;
    return FALSE;
}

BOOLEAN MiPtTranslate(PMI_ADDRESS_SPACE Space, ULONG64 Address, PULONG64 Physical, PMI_PTE LeafPte)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace);
    HOST_CHECK(LeafPte == NULL);
    Translations++;
    if (Address < VIRTUAL_PAGE(8) || Address >= VIRTUAL_PAGE(12))
        return FALSE;
    *Physical = Address - VIRTUAL_PAGE(8);
    return TRUE;
}

static UCHAR PageByte(ULONG64 Physical) { return (UCHAR)(Physical ^ (Physical >> PAGE_SHIFT) * 0x35); }

static void CheckCopy(ULONG Flags, ULONG64 Address, SIZE_T Length, NTSTATUS Expected, SIZE_T Bytes, ULONG Attempts, ULONG Walks)
{
    MM_COPY_ADDRESS Source;
    UCHAR Target[8];
    SIZE_T Copied = 99, Index;
    NTSTATUS Status;

    Maps = Unmaps = WindowMaps = WindowUnmaps = Translations = 0;
    RtlFillMemory(Target, sizeof(Target), 0xCC);
    if (Flags == MM_COPY_MEMORY_VIRTUAL)
        Source.VirtualAddress = (PVOID)(ULONG_PTR)Address;
    else
        Source.PhysicalAddress.QuadPart = (LONGLONG)Address;
    Status = MmCopyMemory(Target, Source, Length, Flags, &Copied);
    HOST_CHECK_MSG(Status == Expected, "flags %u address %#llx: status %#x, expected %#x", Flags, Address, Status, Expected);
    HOST_CHECK_MSG(Copied == Bytes, "flags %u address %#llx: copied %u, expected %u", Flags, Address, (ULONG)Copied, (ULONG)Bytes);
    HOST_CHECK_MSG(Maps == Attempts, "flags %u address %#llx: %u maps, expected %u", Flags, Address, Maps, Attempts);
    HOST_CHECK(Unmaps == (Bytes == 0 ? 0 : 1 + (ULONG)((Address % PAGE_SIZE + Bytes - 1) / PAGE_SIZE)));
    HOST_CHECK(Translations == Walks);
    for (Index = 0; Index < sizeof(Target); Index++)
        HOST_CHECK(Target[Index] == (Index < Bytes ? PageByte(Address % (8 * PAGE_SIZE) + Index) : 0xCC));
}

static void CheckCopies(ULONG FrameCount, ULONG DirectFrames)
{
    MiSystem.Pfn.FrameCount = FrameCount;
    MiSystem.Pfn.DirectFrames = DirectFrames;
    FailFrame = 0;

    CheckCopy(0, PAGE_SIZE, 1, STATUS_INVALID_PARAMETER_4, 0, 0, 0);
    CheckCopy(3, PAGE_SIZE, 1, STATUS_INVALID_PARAMETER_4, 0, 0, 0);
    CheckCopy(5, PAGE_SIZE, 1, STATUS_INVALID_PARAMETER_4, 0, 0, 0);
    CheckCopy(6, PAGE_SIZE, 0, STATUS_INVALID_PARAMETER_4, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, PAGE_SIZE, 0, STATUS_CONFLICTING_ADDRESSES, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, MAXULONG64, 2, STATUS_CONFLICTING_ADDRESSES, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, MAXULONG_PTR, 0, STATUS_CONFLICTING_ADDRESSES, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, MAXULONG_PTR, 1, STATUS_PARTIAL_COPY, 0, 0, 1);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, MAXULONG_PTR, 2, STATUS_CONFLICTING_ADDRESSES, 0, 0, 0);

    CheckCopy(MM_COPY_MEMORY_PHYSICAL, 2 * PAGE_SIZE - 2, 6, STATUS_SUCCESS, 6, 2, 0);
    HOST_CHECK(WindowMaps == (FrameCount > 2 && DirectFrames <= 2));
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, VIRTUAL_PAGE(10) - 2, 6, STATUS_SUCCESS, 6, 2, 4);
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, 3 * PAGE_SIZE, 1, STATUS_INVALID_ADDRESS, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, 4 * PAGE_SIZE, 1, STATUS_INVALID_ADDRESS, 0, 0, 0);
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, 3 * PAGE_SIZE - 2, 6, STATUS_INVALID_ADDRESS, 2, 1, 0);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, VIRTUAL_PAGE(11) - 2, 6, STATUS_PARTIAL_COPY, 0, 0, 2);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, VIRTUAL_PAGE(8) - 2, 6, STATUS_PARTIAL_COPY, 0, 0, 1);
    CheckCopy(MM_COPY_MEMORY_VIRTUAL, VIRTUAL_PAGE(12) - 2, 6, STATUS_PARTIAL_COPY, 0, 0, 1);
    FailFrame = 2;
    CheckCopy(MM_COPY_MEMORY_PHYSICAL, 2 * PAGE_SIZE - 2, 6, STATUS_INVALID_ADDRESS, 2, 2, 0);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < sizeof(Pages); Index++)
        Pages[Index / PAGE_SIZE][Index % PAGE_SIZE] = PageByte(Index);
    MmSystemRangeStart = (PVOID)(ULONG_PTR)0xFFFF800000000000ULL;
    MiSystem.SystemSpace.System = &MiSystem;

    CheckCopies(FRAMES, FRAMES);
    CheckCopies(FRAMES, 2);
    CheckCopies(2, 2);
    return HOST_CHECK_DONE();
}
