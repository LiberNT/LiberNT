/*
 * PROJECT:     LiberNT memory manager tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Check LoongArch64 boot mappings and table allocation boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include "image_constants.h"
#include "probe.h"
#include "bootdisk.h"
#include <mm/nt/image.h>
#include <mm/arch/loongarch64/archdef.h>
#include <mm/arch/loongarch64/bootva.h>
#include <ke/loongarch64/boot/clock.h>

#define KeGetCurrentIrql() MiHostIrql
#define APC_LEVEL 1
#include <mm/env/km/bootlock.h>

static _Alignas(PAGE_SIZE) ULONG64 Tables[9][512];
static ULONG Mappings[9];
_Thread_local KIRQL MiHostIrql;
_Thread_local ULONG MiHostCpu;

KIRQL
MiHostRaiseIrql(KIRQL NewIrql)
{
    KIRQL OldIrql = MiHostIrql;

    ASSERT(NewIrql >= OldIrql);
    ASSERT(NewIrql <= 2);
    MiHostIrql = NewIrql;
    return OldIrql;
}

VOID
MiHostLowerIrql(KIRQL NewIrql)
{
    ASSERT(NewIrql <= MiHostIrql);
    MiHostIrql = NewIrql;
}

static PMI_PTE CachedPair;
static MI_PTE CachedLeaf[2];
static ULONG PairRefills;

VOID
MiArchTlbInvalidateAll(BOOLEAN AllProcessors)
{
    if (CachedPair)
    {
        ASSERT(AllProcessors);
        CachedPair = NULL;
    }
}

static MI_PTE
TranslatePair(PMI_PTE Pair, ULONG Index)
{
    ASSERT(Index < 2);
    if (CachedPair != Pair)
    {
        CachedPair = Pair;
        CachedLeaf[0] = MiArchPteRead(Pair);
        CachedLeaf[1] = MiArchPteRead(Pair + 1);
        ++PairRefills;
    }
    return CachedLeaf[Index];
}

static void
TestKernelPair(void)
{
    MI_PTE Pair[2];
    MI_PTE First = MiArchPteMakeLeaf(41, MI_PROT_READONLY, MI_LEAF_GLOBAL);
    MI_PTE Second = MiArchPteMakeLeaf(42, MI_PROT_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DEVICE | MI_LEAF_DIRTY);
    ULONG Index;

    for (Index = 0; Index < 2; ++Index)
    {
        BOOLEAN Changed;
        Pair[Index] = First;
        Pair[Index ^ 1] = 0;
        PairRefills = 0;
        ASSERT(TranslatePair(Pair, Index) == First);
        ASSERT(!CachedLeaf[Index ^ 1]);
        Changed = MiArchPteCompareExchange(&Pair[Index ^ 1], First, Second);
        ASSERT(!Changed);
        ASSERT(TranslatePair(Pair, Index) == First);
        ASSERT(PairRefills == 1);
        MiArchPteWrite(&Pair[Index ^ 1], Second);
        ASSERT(TranslatePair(Pair, Index ^ 1) == Second);
        ASSERT(TranslatePair(Pair, Index) == First);
        ASSERT(PairRefills == 2);
        CachedPair = NULL;
        Pair[Index] = MiArchPteSetAccessed(First, FALSE);
        ASSERT(TranslatePair(Pair, Index ^ 1) == Second);
        Changed = MiArchPteCompareExchange(&Pair[Index], Pair[Index], First);
        ASSERT(Changed);
        ASSERT(TranslatePair(Pair, Index) == First);
        ASSERT(PairRefills == 4);
        CachedPair = NULL;
    }
}

static void
TestBootDiskBounds(void)
{
    ULONG Length = 0;
    ULONG64 Limit = 1ULL << 48;
    ASSERT(KiBootBarLength(0x80000000, ~0xfffULL, Limit, &Length));
    ASSERT(Length == 4096);
    ASSERT(KiBootBarLength(Limit - 16384, ~0x3fffULL, Limit, &Length));
    ASSERT(Length == 16384);
    ASSERT(!KiBootBarLength(0, ~0xfffULL, Limit, &Length));
    ASSERT(!KiBootBarLength(0x80000000, 0, Limit, &Length));
    ASSERT(!KiBootBarLength(0x80000000, ~0x2fffULL, Limit, &Length));
    ASSERT(!KiBootBarLength(0x80001000, ~0x3fffULL, Limit, &Length));
    ASSERT(!KiBootBarLength(1ULL << 32, ~0xffffffffULL, Limit, &Length));
    ASSERT(!KiBootBarLength(Limit, ~0xfffULL, Limit, &Length));
    ASSERT(!KiBootBarLength(Limit - 4096, ~0xfffULL, Limit - 1, &Length));
    ASSERT(!KiBootDiskRange(0, 0, 1));
    ASSERT(!KiBootDiskRange(1, 0, 0));
    ASSERT(KiBootDiskRange(1, 0, 1));
    ASSERT(KiBootDiskRange(~0ULL, ~0ULL - 1, 1));
    ASSERT(!KiBootDiskRange(~0ULL, ~0ULL - 1, 2));
    ASSERT(!KiBootDiskRange(~0ULL, ~0ULL, 1));
}

static void
TestImageFetch(void)
{
    KI_PROBE_RESULT Result = {0};

    Result.LibraryBase = 0x180000000;
    Result.LibrarySize = 3 * PAGE_SIZE;
    KiRecordProbeFetch(&Result, 0x140001000);
    KiRecordProbeFetch(&Result, 0x140002440);
    ASSERT(Result.Fetch[0] == 0x140001000);
    ASSERT(Result.Fetch[1] == 0);
    KiRecordProbeFetch(&Result, Result.LibraryBase - 4);
    KiRecordProbeFetch(&Result, Result.LibraryBase + Result.LibrarySize);
    ASSERT(Result.Fetch[1] == 0);
    KiRecordProbeFetch(&Result, Result.LibraryBase + PAGE_SIZE);
    KiRecordProbeFetch(&Result, Result.LibraryBase + 2 * PAGE_SIZE);
    ASSERT(Result.Fetch[0] == 0x140001000);
    ASSERT(Result.Fetch[1] == Result.LibraryBase + PAGE_SIZE);
}

static void
TestImageMachine(void)
{
    ULONG Types = MiImageFixupTypes(IMAGE_FILE_MACHINE_LOONGARCH64);

    ASSERT(IMAGE_FILE_MACHINE_LOONGARCH64 == 0x6264);
    ASSERT(MiIsImageMachine64Bit(IMAGE_FILE_MACHINE_LOONGARCH64));
    ASSERT(!MiIsImageMachine32Bit(IMAGE_FILE_MACHINE_LOONGARCH64));
    ASSERT(MiIsImageMachine64Bit(IMAGE_FILE_MACHINE_AMD64));
    ASSERT(MiIsImageMachine64Bit(IMAGE_FILE_MACHINE_ARM64));
    ASSERT(MiIsImageMachine32Bit(IMAGE_FILE_MACHINE_I386));
    ASSERT(!MiIsImageMachine64Bit(IMAGE_FILE_MACHINE_I386));
    ASSERT(!MiIsImageMachine32Bit(0));
    ASSERT(!MiIsImageMachine64Bit(0));
    ASSERT(Types & (1U << MI_FIXUP_DIR64));
    ASSERT(!(Types & (1U << MI_FIXUP_THUMB_MOV32)));
    ASSERT(MiImageSectionProtection(IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE) == MI_PROT_EXECUTE_READ);
    ASSERT(MiImageSectionProtection(IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE) == MI_PROT_READWRITE);
    ASSERT(MiImageSectionProtection(IMAGE_SCN_MEM_READ) == MI_PROT_READONLY);
    ASSERT(MiImageSectionProtection(0) == MI_PROT_NOACCESS);
}

static void
TestBootPagingIrql(void)
{
    MI_BOOT_LOCK AddressSpace, Segment;
    MI_SPINLOCK Pfn;
    KIRQL OldIrql;

    MiHostIrql = 0;
    MiBootLockInitialize(&AddressSpace);
    MiBootLockInitialize(&Segment);
    MI_SPIN_INIT(&Pfn);
    MiBootLockAcquire(&AddressSpace);
    MI_SPIN_ACQUIRE(&Pfn, &OldIrql);
    ASSERT(MiHostIrql == 2);
    MI_SPIN_RELEASE(&Pfn, OldIrql);
    MiBootLockRelease(&AddressSpace);
    ASSERT(MiHostIrql == 0);
    MiBootLockAcquire(&Segment);
    ASSERT(MiHostIrql == 0);
    MI_SPIN_ACQUIRE(&Pfn, &OldIrql);
    ASSERT(MiHostIrql == 2);
    MI_SPIN_RELEASE(&Pfn, OldIrql);
    ASSERT(MiHostIrql == 0);
    MiBootLockRelease(&Segment);
    ASSERT(MiHostIrql == 0);
}

static void
TestBootLocks(void)
{
    MI_BOOT_LOCK Outer, Inner;
    KIRQL Initial;
    BOOLEAN Acquired;

    MiBootLockInitialize(&Outer);
    MiBootLockInitialize(&Inner);
    for (Initial = 0; Initial <= APC_LEVEL; ++Initial)
    {
        MiHostIrql = Initial;
        MiBootLockAcquire(&Outer);
        ASSERT(MiHostIrql == Initial);
        ASSERT(Outer.Owner == 1);
        MiBootLockAcquire(&Inner);
        ASSERT(Inner.Owner == 1);
        MiBootLockRelease(&Inner);
        ASSERT(!Inner.Owner);
        ASSERT(Outer.Owner == 1);
        Acquired = MiBootLockTryAcquire(&Outer);
        ASSERT(!Acquired);
        ASSERT(MiHostIrql == Initial);
        MiHostCpu = 1;
        Acquired = MiBootLockTryAcquire(&Outer);
        ASSERT(!Acquired);
        ASSERT(Outer.Owner == 1);
        MiHostCpu = 0;
        MiBootLockRelease(&Outer);
        ASSERT(!Outer.Owner);
        ASSERT(MiHostIrql == Initial);
        Acquired = MiBootLockTryAcquire(&Outer);
        ASSERT(Acquired);
        ASSERT(MiHostIrql == Initial);
        ASSERT(Outer.Owner == 1);
        MiBootLockRelease(&Outer);
        ASSERT(MiHostIrql == Initial);
    }
    MiHostLowerIrql(0);
}

PVOID
MiArchMapFrame(ULONG64 Frame)
{
    ASSERT(Frame && Frame < 9);
    ++Mappings[Frame];
    return Tables[Frame];
}

VOID
MiArchUnmapFrame(PVOID Address)
{
    ULONG Frame = (ULONG)(((ULONG_PTR)Address - (ULONG_PTR)Tables) >> PAGE_SHIFT);

    ASSERT(Frame && Frame < 9);
    ASSERT(Address == Tables[Frame]);
    ASSERT(Mappings[Frame] == 1);
    --Mappings[Frame];
}

static void
TestClock(void)
{
    ULONG64 Time = 42;
    ULONG64 Ticks = 0;
    ULONG Increment = 0;

    ASSERT(!KiLaClockPeriod(0, &Ticks, &Increment));
    ASSERT(!KiLaClockPeriod(255, &Ticks, &Increment));
    ASSERT(!KiLaClockPeriod(~0ULL, &Ticks, &Increment));
    ASSERT(!Ticks && !Increment);
    ASSERT(KiLaClockPeriod(100000000, &Ticks, &Increment));
    ASSERT(Ticks == 1562500 && Increment == 156250);
    ASSERT(KiLaClockPeriod(100000001, &Ticks, &Increment));
    ASSERT(Ticks == 1562500 && Increment == 156249);
    ASSERT(KiLaClockPeriod(256, &Ticks, &Increment));
    ASSERT(Ticks == 4 && Increment == 156250);
    ASSERT(!KiLaElapsedTime(0, 0, &Time));
    ASSERT(Time == 42);
    ASSERT(KiLaElapsedTime(0, 100000000, &Time));
    ASSERT(!Time);
    ASSERT(KiLaElapsedTime(9, 100000000, &Time));
    ASSERT(!Time);
    ASSERT(KiLaElapsedTime(10, 100000000, &Time));
    ASSERT(Time == 1);
    ASSERT(KiLaElapsedTime(150000009, 100000000, &Time));
    ASSERT(Time == 15000000);
    ASSERT(KiLaElapsedTime(4, 3, &Time));
    ASSERT(Time == 13333333);
    ASSERT(KiLaElapsedTime(~0ULL, 10000000, &Time));
    ASSERT(Time == ~0ULL);
    ASSERT(!KiLaElapsedTime(~0ULL, 9999999, &Time));
    ASSERT(Time == ~0ULL);
}

static void
TestProcessRoot(void)
{
    const MI_ARCH_DESCRIPTOR *Arch = MiArchDescribe();
    ULONG Index;

    ASSERT((Arch->SystemAddressStart >> 39 & 511) == 256);
    Tables[1][0] = MiArchPteMakeTable(4, MI_LEAF_USER);
    Tables[1][255] = MiArchPteMakeTable(5, MI_LEAF_USER);
    Tables[1][256] = MiArchPteMakeTable(6, 0);
    Tables[1][511] = MiArchPteMakeTable(7, 0);
    MiArchInitializeProcessRoot(1, 2);
    MiArchInitializeProcessRoot(1, 3);
    for (Index = 0; Index < 512; ++Index)
    {
        MI_PTE Expected = Index < 256 ? 0 : Tables[1][Index];

        ASSERT(Tables[2][Index] == Expected);
        ASSERT(Tables[3][Index] == Expected);
    }

    MiArchPteReplaceTable(&Tables[2][257], MiArchPteMakeTable(8, 0));
    ASSERT(Tables[2][257] == 8 * PAGE_SIZE);
    MiArchPteReplaceTable(&Tables[2][257], MiArchPteMakeTable(7, 0));
    ASSERT(Tables[2][257] == 7 * PAGE_SIZE);
    MiArchPteReplaceTable(&Tables[2][257], 0);
    ASSERT(!Tables[2][257]);
    ASSERT(!Tables[1][257]);
    ASSERT(!Tables[3][257]);
    ASSERT(Tables[1][0] == 4 * PAGE_SIZE);
    ASSERT(Tables[1][255] == 5 * PAGE_SIZE);
    for (Index = 0; Index < 9; ++Index)
        ASSERT(!Mappings[Index]);
}

static void
TestUserReservations(void)
{
    MI_VAD_ROOT Tree;
    MI_VAD_NODE Shared, Image, Stack, Clash;
    ULONG64 First = 0x10000, Last = 0x7ffffffeffffULL;

    MiVadRootInitialize(&Tree, First >> PAGE_SHIFT, Last >> PAGE_SHIFT);
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, First - PAGE_SIZE, PAGE_SIZE));
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, First + 1, PAGE_SIZE));
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, Last + 1, PAGE_SIZE));
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, First, 0));
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, First, ~0ULL));
    ASSERT(!MiLaPlanBootRange(&Tree, &Image, First, PAGE_SIZE + 1));
    ASSERT(MiLaPlanBootRange(&Tree, &Shared, 0x7FFE0000, PAGE_SIZE));
    ASSERT(MiVadInsert(&Tree, &Shared));
    ASSERT(!MiLaPlanBootRange(&Tree, &Clash, 0x7FFDF000, 2 * PAGE_SIZE));
    ASSERT(MiLaPlanBootRange(&Tree, &Image, 0x140000000ULL, 3 * PAGE_SIZE));
    ASSERT(MiVadInsert(&Tree, &Image));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, 0, PAGE_SIZE, First));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, 0x100000, 0, First));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, PAGE_SIZE, PAGE_SIZE + 1, First));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, ~0ULL, PAGE_SIZE, First));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, First, PAGE_SIZE, 0));
    ASSERT(!MiLaPlanBootStack(&Tree, &Stack, First, PAGE_SIZE, First * 3));
    ASSERT(MiLaPlanBootStack(&Tree, &Stack, 0x100000, PAGE_SIZE, First));
    ASSERT(MiVadInsert(&Tree, &Stack));
    ASSERT(Stack.StartingVpn == (Last + 1 - 0x100000) >> PAGE_SHIFT);
    ASSERT(Stack.EndingVpn == Last >> PAGE_SHIFT);
    ASSERT(MiVadFind(&Tree, Stack.EndingVpn) == &Stack);
    ASSERT(!MiLaPlanBootRange(&Tree, &Clash, Last + 1 - PAGE_SIZE, PAGE_SIZE));
    ASSERT(Tree.NodeCount == 3 && !MiVadCheck(&Tree));
    MiVadRemove(&Tree, &Image);
    MiVadRemove(&Tree, &Stack);
    ASSERT(Tree.NodeCount == 1 && MiVadFind(&Tree, 0x7FFE0) == &Shared);
    MiVadRemove(&Tree, &Shared);
    ASSERT(!Tree.NodeCount && !MiVadCheck(&Tree));
}

static void
TestFirstImageStore(void)
{
    MI_PTE Shared = MiArchPteMakeLeaf(1, MI_PROT_WRITECOPY, MI_LEAF_USER);
    MI_PTE Private = MiArchPteMakeLeaf(2, MI_PROT_READWRITE, MI_LEAF_USER | MI_LEAF_DIRTY);
    MI_PTE ReadOnly = MiArchPteMakeLeaf(3, MI_PROT_READONLY, MI_LEAF_USER);
    MI_PTE Supervisor = MiArchPteMakeLeaf(4, MI_PROT_WRITECOPY, 0);

    ASSERT(MiArchPteIsCopyOnWrite(Shared));
    ASSERT(!MiArchPteIsHardwareWritable(Shared));
    ASSERT(MiLaCanRetryUserFault(2, Shared));
    ASSERT(!MiLaCanRetryUserFault(4, Shared));
    ASSERT(MiLaCanRetryUserFault(4, Private));
    ASSERT(MiLaCanRetryUserFault(2, Private));
    ASSERT(!MiLaCanRetryUserFault(2, ReadOnly));
    ASSERT(!MiLaCanRetryUserFault(4, ReadOnly));
    ASSERT(!MiLaCanRetryUserFault(2, Supervisor));
    ASSERT(!MiLaCanRetryUserFault(2, MiArchPteSetAccessed(Shared, FALSE)));
    ASSERT(!MiLaCanRetryUserFault(3, Shared));
    ASSERT(!MiLaCanRetryUserFault(0, Private));
    ASSERT(MiLaCanRetryUserFault(1, Shared));
}

static void
TestPermissions(void)
{
    const MI_ARCH_DESCRIPTOR *Arch = MiArchDescribe();
    MI_PTE Pte, Slot, Cleared;
    ULONG Access, Flags, Index;
    const ULONG Cache[] = {0, MI_LEAF_DEVICE, MI_LEAF_NOCACHE, MI_LEAF_WRITECOMBINE};

    ASSERT(Arch->PagingLevels == 4 && Arch->PteBytes == 8);
    ASSERT(Arch->PageSize == PAGE_SIZE && Arch->SystemAddressStart == MI_LA_KERNEL_BASE);
    for (Index = 0; Index < 4; ++Index)
    {
        ASSERT(Arch->Level[Index].Shift == 12 + Index * 9);
        ASSERT(Arch->Level[Index].IndexMask == 511);
        ASSERT(Arch->Level[Index].EntryCount == 512);
    }
    ASSERT(Arch->LargePageSize == 2ULL * 1024 * 1024);
    ASSERT(Arch->LargePageLevel == 1);
    MiLaConfigurePageSizes(PAGE_SIZE | (1ULL << 21));
    ASSERT(!Arch->SupportsLargePages);
    MiLaConfigurePageSizes(PAGE_SIZE | (1ULL << 20));
    ASSERT(Arch->SupportsLargePages);
    ASSERT(!MiArchPteMakeBlock(511, MI_PROT_READWRITE, MI_LEAF_USER));
    ASSERT(!MiArchPteMakeBlock(512, MI_PROT_NOACCESS, MI_LEAF_USER));
    ASSERT(!MiArchPteMakeBlock(512, MI_PROT_READWRITE | MI_PROT_GUARD, MI_LEAF_USER));
    Pte = MiArchPteMakeBlock(512, MI_PROT_READWRITE, MI_LEAF_USER | MI_LEAF_DIRTY);
    ASSERT(Pte == 0x40000000002000DFULL);
    ASSERT(MiArchPteBlockToPage(Pte, 512) == 0x400000000020009FULL);
    ASSERT(MiArchPteBlockToPage(Pte, 1023) == 0x40000000003FF09FULL);
    ASSERT(!MiArchPteGrantUserExecute(Pte));
    ASSERT(MiArchPteRevokeUserExecute(Pte) == Pte);
    ASSERT(MiArchPteIsBlock(Pte, 1));
    ASSERT(!MiArchPteIsBlock(Pte, 0));
    ASSERT(!MiArchPteIsBlock(MiSoftMake(MiSoftDemandZero, MI_PROT_EXECUTE, 0), 1));
    Pte = MiArchPteMakeBlock(512, MI_PROT_EXECUTE_READ, MI_LEAF_GLOBAL);
    ASSERT(Pte == 0x201051);
    ASSERT(MiArchPteBlockToPage(Pte, 512) == 0x200051);
    ASSERT(MiArchPteBlockToPage(Pte, 513) == 0x201051);
    ASSERT(!MiArchPteGrantUserExecute(Pte));
    ASSERT(MiArchPteIsBlock(Pte, 1));
    ASSERT(!Arch->HasRecursiveMap);
    ASSERT(!MiArchIsSelfMapAddress(0));
    ASSERT(!MiArchIsSelfMapAddress(MI_LA_KERNEL_BASE));
    ASSERT(!MiArchIsSelfMapAddress(MI_LA_BOOT_SHARED_DATA));
    Pte = MiArchPteMakeLeaf(1, MI_PROT_EXECUTE_READ, MI_LEAF_USER);
    ASSERT(MiArchPteGrantUserExecute(Pte) == Pte);
    ASSERT(MiArchPteRevokeUserExecute(Pte) == Pte);
    Slot = MiArchPteMakeLeaf(1, MI_PROT_EXECUTE, MI_LEAF_USER);
    ASSERT(MiArchPteIsExecutable(Slot, TRUE) && !(Slot & (1ULL << 61)));
    ASSERT(!MiArchPteNeedsBreak(Pte, Slot));
    ASSERT(!MiArchPteNeedsBreak(Slot, Pte));
    ASSERT(!MiArchPteNeedsBreak(Pte, Pte));
    ASSERT(MiArchPteMakeTable(0, 0) == 0);
    Pte = MiArchPteMakeTable(42, MI_LEAF_USER);
    ASSERT(Pte == 42 * PAGE_SIZE && MiArchPteIsValid(Pte));
    ASSERT(!MiArchPteIsLeafDescriptor(Pte) && !MiArchPteIsBlock(Pte, 1));
    ASSERT(!MiArchPteIsValid(0));
    ASSERT(!MiArchPteMakeLeaf(1ULL << 36, MI_PROT_READWRITE, 0));
    ASSERT(!MiArchPteMakeLeaf(1, MI_PROT_NOACCESS, 0));
    for (Access = MiSoftDemandZero; Access <= MiSoftResident; ++Access)
        ASSERT(!MiArchPteIsValid(MiSoftMake((MI_SOFT_KIND)Access, MI_PROT_READWRITE, 1)));

    for (Access = 1; Access <= MI_PROT_ACCESS_MASK; ++Access)
    for (Flags = 0; Flags < 8; ++Flags)
    for (Index = 0; Index < 4; ++Index)
    {
        BOOLEAN User = (Flags & MI_LEAF_USER) != 0;
        BOOLEAN Write = MI_PROT_IS_WRITABLE(Access);
        BOOLEAN Dirty = Write && (Flags & MI_LEAF_DIRTY);

        Pte = MiArchPteMakeLeaf(0xFFFFFFFFFULL, Access, Flags | Cache[Index]);
        ASSERT(MiArchPteIsValid(Pte) && MiArchPteIsLeafDescriptor(Pte));
        ASSERT(MiArchPteFrame(Pte) == 0xFFFFFFFFFULL);
        ASSERT(MiArchPteIsAccessed(Pte));
        ASSERT(MiArchPteIsUser(Pte) == User);
        ASSERT(((Pte >> 2) & 3) == (User ? 3 : 0));
        ASSERT(!!(Pte & 64) == (!User && (Flags & MI_LEAF_GLOBAL)));
        ASSERT(((Pte >> 4) & 3) == (Index == 0 ? 1 : Index == 3 ? 2 : 0));
        ASSERT(MiArchPteLeafFlags(Pte) == Cache[Index]);
        ASSERT(MiArchPteIsWritable(Pte) == Write);
        ASSERT(MiArchPteIsHardwareWritable(Pte) == Dirty);
        ASSERT(MiArchPteIsCopyOnWrite(Pte) == !!MI_PROT_IS_COPY(Access));
        ASSERT(MiArchPteIsDirty(Pte) == Dirty);
        ASSERT(MiArchPteIsExecutable(Pte, User) == !!MI_PROT_IS_EXECUTE(Access));
        ASSERT(MiArchPteIsExecutable(Pte, TRUE) == (User && MI_PROT_IS_EXECUTE(Access)));
        ASSERT(!(Pte & (1ULL << 61)));
        ASSERT(!!(Pte & (1ULL << 62)) == !MI_PROT_IS_EXECUTE(Access));
        ASSERT(MiArchPteIsDirty(MiArchPteSetDirty(Pte, TRUE)) == Write);
        ASSERT(!MiArchPteIsDirty(MiArchPteSetDirty(Pte, FALSE)));
        Cleared = MiArchPteSetAccessed(Pte, FALSE);
        ASSERT(!(Cleared & 1) && MiArchPteIsValid(Cleared));
        ASSERT(!MiArchPteIsAccessed(Cleared));
        ASSERT(MiArchPteMayBeCached(Pte));
        ASSERT(MiArchPteMayBeCached(Cleared));
        ASSERT(!MiArchPteIsHardwareWritable(Cleared));
        ASSERT(MiArchPteIsDirty(Cleared) == Dirty);
        ASSERT(MiArchPteSetAccessed(Cleared, TRUE) == Pte);
        ASSERT(MiArchPteIsDirty(MiArchPteSetAccessed(MiArchPteSetDirty(Cleared, TRUE), TRUE)) == Write);
        MiArchPteWrite(&Slot, Pte);
        ASSERT(!MiArchPteCompareExchange(&Slot, 0, Cleared));
        ASSERT(MiArchPteRead(&Slot) == Pte);
        ASSERT(MiArchPteCompareExchange(&Slot, Pte, Cleared));
        ASSERT(MiArchPteRead(&Slot) == Cleared);
    }
}

static void
TestMemoryPlan(void)
{
    MI_LA_MEMORY_PLAN Plan = {0};
    ULONG Start, Pages, BitmapPages;

    ASSERT(!MiLaPlanStorage(&Plan, 40, &Start, &Pages, &BitmapPages));
    ASSERT(!MiLaIncludeRun(&Plan, 1, 0, TRUE));
    ASSERT(!MiLaIncludeRun(&Plan, 0xFFFFFFFF, 1, TRUE));
    ASSERT(!MiLaIncludeRun(&Plan, 16, ~0ULL, TRUE));
    ASSERT(Plan.End == 0);
    ASSERT(MiLaIncludeRun(&Plan, 0, 1, TRUE));
    ASSERT(Plan.FreePages == 0);
    ASSERT(MiLaIncludeRun(&Plan, 1, 1, TRUE));
    ASSERT(!MiLaPlanStorage(&Plan, 40, &Start, &Pages, &BitmapPages));
    ASSERT(MiLaIncludeRun(&Plan, 2, 1, FALSE));
    ASSERT(!MiLaIncludeRun(&Plan, 2, 100, TRUE));
    ASSERT(Plan.End == 3 && Plan.FreePages == 1);
    ASSERT(MiLaIncludeRun(&Plan, 4, 1024, TRUE));
    ASSERT(MiLaIncludeRun(&Plan, 2048, 1024, TRUE));
    ASSERT(MiLaIncludeRun(&Plan, 32767, 2, FALSE));
    ASSERT(MiLaPlanStorage(&Plan, 40, &Start, &Pages, &BitmapPages));
    ASSERT(Plan.First == 0 && Plan.End == 32769);
    ASSERT(Plan.FreePages == 2049);
    ASSERT(Pages == 321 && BitmapPages == 2);
    ASSERT(Start + Pages + BitmapPages == 1028);
    memset(&Plan, 0, sizeof(Plan));
    ASSERT(MiLaIncludeRun(&Plan, 0xF0000000, 1024, TRUE));
    ASSERT(MiLaPlanStorage(&Plan, 40, &Start, &Pages, &BitmapPages));
    ASSERT(Plan.First == 0xF0000000 && Plan.End == 0xF0000400);
    ASSERT(Start == 0xF00003F5 && Pages == 10 && BitmapPages == 1);
    ASSERT(MiLaIncludeRun(&Plan, 0xFFFFFFFE, 1, FALSE));
    ASSERT(!MiLaPlanStorage(&Plan, 40, &Start, &Pages, &BitmapPages));
}

static void
TestImportPages(void)
{
    ULONG64 Image[4 * PAGE_SIZE / sizeof(ULONG64)];
    const ULONG Slots = PAGE_SIZE / sizeof(ULONG64);
    const ULONG Start = 2 * Slots - 1;
    const ULONG Count = Slots + 3;
    ULONG64 Targets[PAGE_SIZE / sizeof(ULONG64) + 3];
    ULONG Index;

    for (Index = 0; Index < 4 * Slots; ++Index)
        Image[Index] = MI_LA_KERNEL_BASE + Index * 4;
    for (Index = 0; Index < Count; ++Index)
        Targets[Index] = 0x180000000ULL + 4 * (Count - Index);
    Image[Start + Count] = 0;
    /* Fault the middle and last pages before the first thunk. */
    const ULONG Order[] = {2, 3, 0, 1};
    for (Index = 0; Index < 4; ++Index)
    {
        ULONG Page = Order[Index];
        ASSERT(KiApplyProbeImports(Start * sizeof(ULONG64), Count, Targets, Page * PAGE_SIZE, PAGE_SIZE,
                                   &Image[Page * Slots]) == STATUS_SUCCESS);
    }
    for (Index = 0; Index < 4 * Slots; ++Index)
    {
        ULONG64 Expected = MI_LA_KERNEL_BASE + Index * 4;
        if (Index >= Start && Index < Start + Count) Expected = Targets[Index - Start];
        if (Index == Start + Count) Expected = 0;
        ASSERT(Image[Index] == Expected);
    }
    ASSERT(KiApplyProbeImports(8, 2, Targets, 0, 10, Image) == STATUS_INVALID_IMAGE_FORMAT);
    ASSERT(KiApplyProbeImports(8, 2, Targets, 12, 12, Image) == STATUS_INVALID_IMAGE_FORMAT);
    ASSERT(KiApplyProbeImports(8, 2, Targets, 0, 8, Image) == STATUS_SUCCESS);
    ASSERT(KiApplyProbeImports(8, 2, NULL, 0, 24, Image) == STATUS_INVALID_IMAGE_FORMAT);
    ASSERT(Image[0] == MI_LA_KERNEL_BASE);
}

int
main(void)
{
    MI_LA_BOOT_MAP Map;
    ULONG64 *Slot;
    ULONG64 Flags = MI_LA_VALID | MI_LA_CACHED | MI_LA_DIRTY | MI_LA_NX;

    TestBootDiskBounds();
    TestKernelPair();
    TestMemoryPlan();
    TestUserReservations();
    TestPermissions();
    TestFirstImageStore();
    TestClock();
    TestProcessRoot();
    TestImageMachine();
    TestImageFetch();
    TestImportPages();
    TestBootPagingIrql();
    TestBootLocks();
    ASSERT(MI_LA_KERNEL_BASE == 0xFFFF800000000000ULL);
    ASSERT(MI_LA_PWCL == 0x13E4D52C);
    ASSERT(MI_LA_PWCH == 0x267);
    ASSERT(!MiLaBootInitialize(&Map, Tables, 0));
    ASSERT(!MiLaBootInitialize(&Map, &Tables[0][1], 9));
    memset(Tables, 0x5A, sizeof(Tables));
    ASSERT(MiLaBootInitialize(&Map, Tables, 3));
    ASSERT(!MiLaBootMapPage(&Map, 1, Flags));
    ASSERT(Map.Used == 1);
    ASSERT(Tables[0][256] == 0);
    ASSERT(Tables[1][0] == 0x5A5A5A5A5A5A5A5AULL);
    ASSERT(MiLaBootInitialize(&Map, Tables, 9));
    ASSERT(!MiLaBootMapPage(&Map, 1ULL << 35, Flags));
    ASSERT(!MiLaBootMapPage(&Map, 1, 0));
    ASSERT(!MiLaBootMapPage(&Map, 1, Flags | PAGE_SIZE));
    ASSERT(Map.Used == 1);
    ASSERT(MiLaBootMapPage(&Map, 511, Flags));
    ASSERT(Map.Used == 4);
    ASSERT(Tables[0][256] == (ULONG_PTR)Tables[1]);
    ASSERT(Tables[1][0] == (ULONG_PTR)Tables[2]);
    ASSERT(Tables[2][0] == (ULONG_PTR)Tables[3]);
    ASSERT(Tables[3][511] == 0x40000000001FF013ULL);
    ASSERT(!Tables[3][510]);
    ASSERT(MiLaBootMapPage(&Map, 511, Flags));
    ASSERT(!MiLaBootMapPage(&Map, 511, MI_LA_VALID));
    ASSERT(Map.Used == 4);
    ASSERT(!MiLaBootSlot(&Map, 512));
    ASSERT(MiLaBootMapPage(&Map, 512, MI_LA_VALID | MI_LA_CACHED));
    ASSERT(Map.Used == 5);
    Slot = MiLaBootSlot(&Map, 512);
    ASSERT(Slot == &Tables[4][0]);
    ASSERT(*Slot == 0x200011);
    ASSERT(MiLaBootMapPage(&Map, (1ULL << 35) - 1, Flags));
    ASSERT(Map.Used == 8);
    ASSERT(Tables[7][511] == 0x40007FFFFFFFF013ULL);
    ASSERT(!MiLaBootMapPage(&Map, 1ULL << 27, Flags));
    ASSERT(Map.Used == 8);
    ASSERT(!Tables[0][257]);
    ASSERT(MiLaBootMapPage(&Map, 1024, MI_LA_VALID | MI_LA_DIRTY | MI_LA_NX));
    ASSERT(Map.Used == 9);
    ASSERT(*MiLaBootSlot(&Map, 1024) == 0x4000000000400003ULL);
    ASSERT(*Slot == 0x200011);
    ASSERT(!MiLaBootSlot(&Map, 1ULL << 35));
    ASSERT(MiLaBootInitialize(&Map, Tables, 6));
    ASSERT(MiLaBootMapPage(&Map, 511, Flags));
    ULONG64 Alias = (0xFFFFF78000000000ULL & ~MI_LA_KERNEL_BASE) >> PAGE_SHIFT;
    ULONG64 ReadOnly = Flags & ~MI_LA_DIRTY;
    ASSERT(!MiLaBootMapAlias(&Map, Alias, 511, ReadOnly));
    ASSERT(Map.Used == 4 && !MiLaBootSlot(&Map, Alias));
    Map.Capacity = 7;
    ASSERT(!MiLaBootMapAlias(&Map, Alias, MI_LA_PAGE_LIMIT, ReadOnly));
    ASSERT(!MiLaBootMapAlias(&Map, MI_LA_PAGE_LIMIT, 511, ReadOnly));
    ASSERT(Map.Used == 4);
    ASSERT(MiLaBootMapAlias(&Map, Alias, 511, ReadOnly));
    ASSERT(MiLaBootMapAlias(&Map, Alias, 511, ReadOnly));
    ASSERT(!MiLaBootMapAlias(&Map, Alias, 511, Flags));
    ASSERT(!MiLaBootMapAlias(&Map, Alias, 512, ReadOnly));
    ASSERT(Map.Used == 7);
    ASSERT(*MiLaBootSlot(&Map, 511) == 0x40000000001FF013ULL);
    ASSERT(*MiLaBootSlot(&Map, Alias) == 0x40000000001FF011ULL);
    return 0;
}
