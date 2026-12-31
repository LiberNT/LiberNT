/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The memory manager under the Linux memory tests, on its own host machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "world.h"
#include "ntprotectshim.h"

#define WIN_COMMIT      0x00001000
#define WIN_RESERVE     0x00002000
#define WIN_DECOMMIT    0x00004000
#define WIN_FREE        0x00010000
#define WIN_PRIVATE     0x00020000
#define WIN_MAPPED      0x00040000
#define WIN_TOP_DOWN    0x00100000

static TEST_WORLD World;

void
LxWorldCreate(uint32_t Frames, int64_t CommitLimit)
{
    WorldCreate(&World, Frames, 1, CommitLimit);
}

int
LxWorldClose(uint32_t Frames)
{
    CHECK(WorldCheck(&World) == 0);
    WorldExpectClean(&World, Frames);
    WorldDestroy(&World);
    return TestFailures;
}

void *
LxWorldSpaceCreate(void)
{
    PMI_ADDRESS_SPACE Space = calloc(1, sizeof(*Space));

    if (!NT_SUCCESS(MiAddressSpaceCreate(&World.System, Space)))
    {
        free(Space);
        return NULL;
    }
    Space->Granularity = PAGE_SIZE;
    return Space;
}

void
LxWorldSpaceDestroy(void *Space)
{
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, Space);
    free(Space);
}

void
LxWorldAttach(void *Space)
{
    if (__atomic_load_n(&World.CpuSpace[0], __ATOMIC_SEQ_CST) != Space)
        WorldAttach(&World, 0, Space);
}

int
LxWorldClone(void *Parent, void *Child)
{
    return MiCloneAddressSpace(Parent, Child);
}

uint64_t
LxWorldCount(void *Context, LX_WORLD_COUNTER Counter)
{
    PMI_ADDRESS_SPACE Space = Context;

    switch (Counter)
    {
        case LxWorldCommittedPages:
            return (uint64_t)MI_ATOMIC_READ64(&Space->CommittedPages);
        case LxWorldPageTablePages:
            return (uint64_t)MI_ATOMIC_READ64(&Space->PageTablePages);
        case LxWorldCopyOnWriteFaults:
            return (uint64_t)MI_ATOMIC_READ64(&Space->CopyOnWriteFaults);
        case LxWorldRegions:
            return Space->VadRoot.NodeCount;
    }
    abort();
}

int
LxWorldRead(uint64_t Address, void *Buffer, size_t Length)
{
    return UserRead(&World, 0, Address, Buffer, Length);
}

int
LxWorldWrite(uint64_t Address, const void *Buffer, size_t Length)
{
    return UserWrite(&World, 0, Address, Buffer, Length);
}

uint64_t
LxWorldFrame(void *Space, uint64_t Address)
{
    ULONG64 Physical = 0;

    return MiPtTranslate(Space, Address, &Physical, NULL) ? Physical >> PAGE_SHIFT : 0;
}

int
LxWorldAllocate(void *Context, uint64_t *BaseAddress, uint64_t *RegionSize, uint32_t Win32Type, uint32_t Protect,
                uint64_t Lowest, uint64_t Highest)
{
    PMI_ADDRESS_SPACE Space = Context;
    ULONG64 Base = *BaseAddress, Size = *RegionSize;
    ULONG Protection, Type = 0;
    NTSTATUS Status;

    if (!MiAllocationProtectionFromWin32(Protect, &Protection) ||
        (MI_PROT_IS_COPY(Protection) && (Win32Type & WIN_RESERVE)))
        return STATUS_INVALID_PAGE_PROTECTION;
    if (Size == 0)
        return STATUS_INVALID_PARAMETER;
    if (Win32Type & WIN_COMMIT)
        Type |= MI_MEM_COMMIT;
    if ((Win32Type & WIN_RESERVE) || (Base == 0))
        Type |= MI_MEM_RESERVE;
    if (Win32Type & WIN_TOP_DOWN)
        Type |= MI_MEM_TOP_DOWN;

    Status = MiAllocateVirtualMemoryBounded(Space, &Base, &Size, Type, Protection, Lowest,
                                            (Base != 0) ? Space->HighestVa : Highest, 0, FALSE);
    if (NT_SUCCESS(Status))
    {
        *BaseAddress = Base;
        *RegionSize = Size;
    }
    return Status;
}

int
LxWorldFree(void *Space, uint64_t *BaseAddress, uint64_t *RegionSize, uint32_t Type)
{
    ULONG64 Base = *BaseAddress, Size = *RegionSize;
    NTSTATUS Status = MiFreeVirtualMemory(Space, &Base, &Size, (Type == WIN_DECOMMIT) ? MI_MEM_DECOMMIT : MI_MEM_RELEASE);

    if (NT_SUCCESS(Status))
    {
        *BaseAddress = Base;
        *RegionSize = Size;
    }
    return Status;
}

int
LxWorldProtect(void *Space, uint64_t *BaseAddress, uint64_t *RegionSize, uint32_t Protect, uint32_t *OldProtect)
{
    ULONG64 Base = *BaseAddress, Size = *RegionSize;
    ULONG Protection, Old = 0;
    NTSTATUS Status = MiProtectChangeFromWin32(Protect, &Protection);

    if (!NT_SUCCESS(Status))
        return Status;
    Status = MiProtectVirtualMemoryEx(Space, &Base, &Size, Protection, &Old, FALSE);
    if (NT_SUCCESS(Status))
    {
        *BaseAddress = Base;
        *RegionSize = Size;
    }
    if (NT_SUCCESS(Status) || (Status == STATUS_SECTION_PROTECTION))
        *OldProtect = MiProtectionToWin32(Old);
    return Status;
}

int
LxWorldQuery(void *Context, uint64_t Address, LX_WORLD_REGION *Region)
{
    PMI_ADDRESS_SPACE Space = Context;
    ULONG64 Lowest = Space->LowestVa, Query = (Address < Lowest) ? Lowest : Address;
    ULONG64 Page = Address & ~(ULONG64)(PAGE_SIZE - 1);
    MI_MEMORY_INFORMATION Info;
    NTSTATUS Status = MiQueryVirtualMemory(Space, Query, &Info);

    if (!NT_SUCCESS(Status))
        return Status;
    memset(Region, 0, sizeof(*Region));
    if (Query != Address)
    {
        if (Info.State != MI_MEM_FREE)
        {
            Info.BaseAddress = Lowest;
            Info.RegionSize = 0;
            Info.State = MI_MEM_FREE;
        }
        Info.RegionSize += Info.BaseAddress - Page;
        Info.BaseAddress = Page;
    }
    Region->Base = Info.BaseAddress;
    Region->Size = Info.RegionSize;
    if (Info.State == MI_MEM_FREE)
    {
        Region->State = WIN_FREE;
        Region->Protect = PAGE_NOACCESS;
        return STATUS_SUCCESS;
    }
    Region->AllocationBase = Info.AllocationBase;
    Region->AllocationProtect = MiProtectionToWin32(Info.AllocationProtect);
    Region->State = (Info.State == MI_MEM_COMMIT) ? WIN_COMMIT : WIN_RESERVE;
    Region->Protect = (Info.State == MI_MEM_COMMIT) ? MiProtectionToWin32(Info.Protect) : 0;
    Region->Type = (Info.Type == MI_MEM_PRIVATE) ? WIN_PRIVATE : WIN_MAPPED;
    return STATUS_SUCCESS;
}

int
LxWorldValid(void *Space, uint64_t Address)
{
    MI_WORKING_SET_EX_INFORMATION Information;

    return NT_SUCCESS(MiQueryWorkingSetEx(Space, Address, &Information)) && Information.Valid;
}

int
LxWorldLock(void *Context, uint64_t Start, uint64_t End, uint64_t Limit)
{
    PMI_ADDRESS_SPACE Space = Context;
    NTSTATUS Status = STATUS_WORKING_SET_QUOTA;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    if (Space->LockedPages + ((End - Start) >> PAGE_SHIFT) - MiLockRangePages(Space, Start, End) <= Limit)
        Status = MiLockRangeAdd(Space, Start, End);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Status;
}

int
LxWorldUnlock(void *Context, uint64_t Start, uint64_t End)
{
    PMI_ADDRESS_SPACE Space = Context;
    ULONG64 Locked;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    Locked = MiLockRangePages(Space, Start, End);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    if (Locked != ((End - Start) >> PAGE_SHIFT))
        MiTrimRange(Space, Start, End);
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiLockRangeRemove(Space, Start, End);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Locked == ((End - Start) >> PAGE_SHIFT);
}

uint64_t
LxWorldLocked(void *Space, uint64_t Start, uint64_t End)
{
    return MiLockRangePages(Space, Start, End);
}

void
LxWorldTrim(void *Space)
{
    MiTrimAddressSpace(Space, ~0u, TRUE);
}

void *
LxWorldFileCreate(uint64_t Size, uint8_t **Data)
{
    TEST_FILE *File = calloc(1, sizeof(*File));

    FileCreate(File, Size);
    *Data = File->Data;
    return File;
}

void
LxWorldFileDestroy(void *File)
{
    FileDestroy(File);
    free(File);
}

int
LxWorldSegmentCreate(void *File, uint64_t Size, void **Segment)
{
    return MiSegmentCreate(&World.System, File ? MiSegmentDataFile : MiSegmentPageFileBacked, Size,
                           MI_PROT_EXECUTE_READWRITE, File ? &TestFileOps : NULL, File, NULL, 0, (PMI_SEGMENT *)Segment);
}

void
LxWorldSegmentReference(void *Segment)
{
    MiSegmentReference(Segment);
}

void
LxWorldSegmentDereference(void *Segment)
{
    MiSegmentDereference(Segment);
}

int
LxWorldMap(void *Space, void *Segment, uint64_t *BaseAddress, uint64_t Offset, uint64_t *ViewSize, uint32_t Type,
           uint32_t Protect, uint32_t MaximumProtect, int Inherit)
{
    ULONG64 Base = *BaseAddress, Size = *ViewSize;
    ULONG Protection, Maximum;
    NTSTATUS Status;

    if (!MiProtectionFromWin32(Protect, &Protection) || !MiProtectionFromWin32(MaximumProtect, &Maximum))
        return STATUS_INVALID_PAGE_PROTECTION;
    Status = MiMapViewEx(Space, Segment, &Base, Offset, &Size, Protection, (Type & WIN_TOP_DOWN) ? MI_MEM_TOP_DOWN : 0,
                         LX_WORLD_USER_LIMIT - 1, Maximum, (BOOLEAN)Inherit);
    if (NT_SUCCESS(Status))
    {
        *BaseAddress = Base;
        *ViewSize = Size;
    }
    return Status;
}

int
LxWorldUnmap(void *Space, uint64_t Base)
{
    return MiUnmapView(Space, Base);
}
