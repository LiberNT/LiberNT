/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locking large untouched private buffers in contiguous runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mmharness.h"
#include <mm/include/misys.h>

#define LOCKRUN_FRAMES 8192

static MI_FRAME_NUMBER LockFrames[4 * 1024 + 8];
static ULONG LockHeld[LOCKRUN_FRAMES];

static ULONG64
LockRunCommit(PMI_ADDRESS_SPACE Space, ULONG64 Pages, ULONG Type, ULONG Protection)
{
    ULONG64 Base = 0, Size = Pages << PAGE_SHIFT;

    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(Space, &Base, &Size, Type, Protection)));
    return Base;
}

static void
LockRunRelease(PMI_ADDRESS_SPACE Space, ULONG64 Base)
{
    ULONG64 Length = 0;

    CHECK(NT_SUCCESS(MiFreeVirtualMemory(Space, &Base, &Length, MI_MEM_RELEASE)));
    CHECK(Space->PrivatePages == 0 && Space->ResidentPages == 0 && Space->CommittedPages == 0);
}

/* Every single page comes from the far end, one frame apart from the last one */
static void
LockRunScatter(TEST_WORLD *World)
{
    ULONG Count = 0, Frame, i;

    while ((Frame = MiPfnAllocatePage(&World->System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
    {
        memset(MachineFrame(&World->Machine, Frame), 0xD3, PAGE_SIZE);
        LockHeld[Count++] = Frame;
    }
    for (i = 0; i < Count; i += 2)
        MiPfnShareDecrement(&World->System.Pfn, LockHeld[i], TRUE);
    for (i = 1; i < Count; i += 2)
        MiPfnShareDecrement(&World->System.Pfn, LockHeld[i], TRUE);
}

static ULONG
LockRunLength(const MI_FRAME_NUMBER *Frames, ULONG Count)
{
    ULONG i;

    for (i = 1; i < Count && Frames[i] == Frames[0] + i; i++)
        ;
    return i;
}

static void
LockRunWhole(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG Block)
{
    ULONG Pages = 2 * Block + 3, i;
    ULONG64 Base = LockRunCommit(Space, Pages + 5, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    ULONG64 Start = Base + 5 * PAGE_SIZE;
    LONG64 Faults = Space->Faults, Zero = Space->DemandZeroFaults;
    NTSTATUS Status;

    LockRunScatter(World);
    CHECK(NT_SUCCESS(MiLockPages(Space, Start, Pages, TRUE, TRUE, LockFrames)));
    CHECK(LockRunLength(LockFrames, Block) == Block);
    CHECK(LockRunLength(LockFrames + Block, Block) == Block);
    CHECK(LockFrames[0] % Block == 0 && LockFrames[Block] % Block == 0);
    CHECK(Space->PrivatePages == Pages && Space->ResidentPages == Pages && Space->ResidentPrivatePages == Pages);
    CHECK(Space->Faults - Faults == Pages && Space->DemandZeroFaults - Zero == Pages);
    CHECK(MiPtCheck(Space) == 0);
    for (i = 0; i < Pages; i++)
    {
        PMI_PFN Entry = &World->PfnArray[LockFrames[i]];

        CHECK(Entry->ShareCount == 1 && Entry->ReferenceCount == 2);
        CHECK(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_MODIFIED);
        CHECK(UserRead64(World, 0, Start + (ULONG64)i * PAGE_SIZE + 8, &Status) == 0 && NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(UserWrite64(World, 1, Start + (ULONG64)i * PAGE_SIZE, i + 1)));
        CHECK(*(ULONG64 *)MachineFrame(&World->Machine, LockFrames[i]) == i + 1);
    }
    MiUnlockFrames(&World->System, LockFrames, Pages, TRUE);
    LockRunRelease(Space, Base);
}

/* What the program wrote stays, and only whole untouched blocks come in one piece */
static void
LockRunTouched(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG Block)
{
    ULONG64 Base = LockRunCommit(Space, 3 * Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    ULONG64 Protected = Base + (ULONG64)(2 * Block + 7) * PAGE_SIZE, Length = PAGE_SIZE;
    ULONG Old, i;
    NTSTATUS Status;

    LockRunScatter(World);
    CHECK(NT_SUCCESS(UserWrite64(World, 0, Base + (ULONG64)(Block - 1) * PAGE_SIZE, 0x1234)));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(Space, &Protected, &Length, MI_PROT_READONLY, &Old)));
    CHECK(NT_SUCCESS(MiLockPages(Space, Base, 2 * Block, TRUE, TRUE, LockFrames)));
    CHECK(LockRunLength(LockFrames, Block) < Block);
    CHECK(LockRunLength(LockFrames + Block, Block) == Block);
    CHECK(UserRead64(World, 1, Base + (ULONG64)(Block - 1) * PAGE_SIZE, &Status) == 0x1234 && NT_SUCCESS(Status));
    MiUnlockFrames(&World->System, LockFrames, 2 * Block, TRUE);

    CHECK(MiLockPages(Space, Base + (ULONG64)(2 * Block) * PAGE_SIZE, Block, TRUE, TRUE, LockFrames) ==
          STATUS_ACCESS_VIOLATION);
    for (i = 0; i < 2 * Block; i++)
    {
        CHECK(MiPtTranslate(Space, Base + (ULONG64)i * PAGE_SIZE, &Length, NULL));
        CHECK(World->PfnArray[Length >> PAGE_SHIFT].ReferenceCount == 1);
    }
    CHECK(MiPtCheck(Space) == 0);
    LockRunRelease(Space, Base);
}

static void
LockRunRefused(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG Block)
{
    ULONG64 Base = LockRunCommit(Space, Block, MI_MEM_RESERVE, MI_PROT_READWRITE);
    ULONG64 Available = MiPfnAvailablePages(&World->System.Pfn);

    CHECK(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames) == STATUS_ACCESS_VIOLATION);
    CHECK(MiPfnAvailablePages(&World->System.Pfn) == Available && Space->PrivatePages == 0);
    LockRunRelease(Space, Base);

    Base = LockRunCommit(Space, Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READONLY);
    CHECK(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames) == STATUS_ACCESS_VIOLATION);
    CHECK(MiPfnAvailablePages(&World->System.Pfn) == Available && Space->PrivatePages == 0);
    LockRunRelease(Space, Base);

    /* One page short of a block */
    Base = LockRunCommit(Space, Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    LockRunScatter(World);
    CHECK(NT_SUCCESS(MiLockPages(Space, Base, Block - 1, TRUE, TRUE, LockFrames)));
    CHECK(LockRunLength(LockFrames, Block - 1) < Block - 1);
    CHECK(Space->PrivatePages == Block - 1);
    MiUnlockFrames(&World->System, LockFrames, Block - 1, TRUE);
    LockRunRelease(Space, Base);
}

static ULONG
LockRunFloor(PMI_PFN_DATABASE Db)
{
    (void)Db;
    return LOCKRUN_FRAMES;
}

/* Memory in pieces still gets locked, page by page, and the search is not repeated for every block */
static void
LockRunFragmented(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG Block)
{
    PMI_PFN_DATABASE Db = &World->System.Pfn;
    ULONG64 Base = LockRunCommit(Space, 2 * Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    ULONG Count = 0, Kept = 0, Frame, i;

    while ((Frame = MiPfnAllocatePage(Db, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        LockHeld[Count++] = Frame;
    for (i = 0; i < Count; i++)
    {
        if (LockHeld[i] % (Block / 2) == 0)
            LockHeld[Kept++] = LockHeld[i];
        else
            MiPfnShareDecrement(Db, LockHeld[i], TRUE);
    }
    CHECK(Db->RunBackoff == 0);
    CHECK(NT_SUCCESS(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames)));
    CHECK(LockRunLength(LockFrames, Block) < Block);
    CHECK(Db->RunBackoff == MI_RUN_BACKOFF);
    MiUnlockFrames(&World->System, LockFrames, Block, TRUE);
    CHECK(NT_SUCCESS(MiLockPages(Space, Base + (ULONG64)Block * PAGE_SIZE, Block, TRUE, TRUE, LockFrames)));
    CHECK(Db->RunBackoff == MI_RUN_BACKOFF - 1);
    MiUnlockFrames(&World->System, LockFrames, Block, TRUE);
    LockRunRelease(Space, Base);
    while (Kept != 0)
        MiPfnShareDecrement(Db, LockHeld[--Kept], TRUE);

    /* The pages kept back for emergencies are not for this */
    Db->RunBackoff = 0;
    Db->ReserveFloor = LockRunFloor;
    Base = LockRunCommit(Space, Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    CHECK(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames) == STATUS_NO_MEMORY);
    CHECK(Space->PrivatePages == 0 && Db->RunBackoff == 0);
    Db->ReserveFloor = NULL;
    CHECK(NT_SUCCESS(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames)));
    CHECK(LockRunLength(LockFrames, Block) == Block);
    MiUnlockFrames(&World->System, LockFrames, Block, TRUE);
    LockRunRelease(Space, Base);
}

static TEST_WORLD *RaceWorld;
static ULONG64 RaceVa;
static ULONG RaceCalls;

static ULONG
LockRunRaceFloor(PMI_PFN_DATABASE Db)
{
    (void)Db;
    if (RaceCalls++ == 0)
        CHECK(NT_SUCCESS(UserWrite64(RaceWorld, 1, RaceVa, 0x5678)));
    return 0;
}

/* The program writes into the block between the first look at it and the insertion of the run */
static void
LockRunRace(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG Block)
{
    PMI_PFN_DATABASE Db = &World->System.Pfn;
    ULONG64 Base = LockRunCommit(Space, Block, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
    NTSTATUS Status;

    RaceWorld = World;
    RaceVa = Base + (ULONG64)(Block / 2) * PAGE_SIZE;
    RaceCalls = 0;
    LockRunScatter(World);
    Db->ReserveFloor = LockRunRaceFloor;
    CHECK(NT_SUCCESS(MiLockPages(Space, Base, Block, TRUE, TRUE, LockFrames)));
    Db->ReserveFloor = NULL;
    CHECK(RaceCalls != 0);
    CHECK(LockRunLength(LockFrames, Block) < Block);
    CHECK(UserRead64(World, 0, RaceVa, &Status) == 0x5678 && NT_SUCCESS(Status));
    CHECK(*(ULONG64 *)MachineFrame(&World->Machine, LockFrames[Block / 2]) == 0x5678);
    CHECK(Space->PrivatePages == Block && Space->ResidentPages == Block && MiPtCheck(Space) == 0);
    MiUnlockFrames(&World->System, LockFrames, Block, TRUE);
    LockRunRelease(Space, Base);
}

void
TestLockRun(void)
{
    ULONG Block = (ULONG)(MiArchDescribe()->LargePageSize >> PAGE_SHIFT);
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;

    CHECK(Block != 0 && Block <= 1024);
    WorldCreate(&World, LOCKRUN_FRAMES, 4, LOCKRUN_FRAMES);
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);
    WorldAttach(&World, 1, &Space);
    LockRunWhole(&World, &Space, Block);
    LockRunTouched(&World, &Space, Block);
    LockRunRefused(&World, &Space, Block);
    LockRunFragmented(&World, &Space, Block);
    LockRunRace(&World, &Space, Block);
    CHECK(World.Machine.StaleTlbUses == 0 && World.Machine.BreakBeforeMakeViolations == 0);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, LOCKRUN_FRAMES);
    WorldDestroy(&World);
}
