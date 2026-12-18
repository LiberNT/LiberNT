/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARMv7 short-descriptor page table entry encoding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mienv.h>
#include <mm/arch/arm/hardware.h>

static ULONG Checks, Failures;
static MI_PTE Ram[2 * MI_ARM_ROOT_WORDS];

#define CHECK(e) do { Checks++; if (!(e)) { if (Failures++ < 20) fprintf(stderr, "%d: %s\n", __LINE__, #e); } } while (0)

PVOID MiArchMapFrame(ULONG64 Frame) { MI_ASSERT(Frame < 8); return &Ram[Frame * (PAGE_SIZE / sizeof(MI_PTE))]; }
VOID MiArchUnmapFrame(PVOID Mapping) { UNREFERENCED_PARAMETER(Mapping); }
MI_PTE MiArchPteRead(PMI_PTE Slot) { return *Slot; }
VOID MiArchPteWrite(PMI_PTE Slot, MI_PTE Value) { *Slot = Value; }

static
VOID
CheckLeaf(ULONG64 Frame, ULONG Protection, ULONG Flags)
{
    MI_PTE Pte = MiArchPteMakeLeaf(Frame, Protection, Flags);
    ULONG Cache = (Flags | MI_PROT_LEAF_CACHE(Protection)) & MI_LEAF_CACHE_MASK;
    MI_PTE Updated;

    /* Small page: bit 1 set, so bits 1:0 are never the first-level page table type 01. */
    CHECK((Pte & MI_ARM_PTE_SMALL) != 0);
    CHECK(MiArchPteIsValid(Pte));
    CHECK(MiArchPteIsLeafDescriptor(Pte));
    CHECK(!MiArchPteIsBlock(Pte, 0));
    CHECK(MiArchPteFrame(Pte) == Frame);
    CHECK((Pte & MI_ARM_PTE_AF) != 0);
    CHECK((Pte & MI_ARM_PTE_S) != 0);
    CHECK(MiArchPteIsUser(Pte) == !!(Flags & MI_LEAF_USER));
    CHECK(!!(Pte & MI_ARM_PTE_NG) == !!((Flags & MI_LEAF_USER) || !(Flags & MI_LEAF_GLOBAL)));
    CHECK(!!(Pte & MI_ARM_PTE_XN) == !MI_PROT_IS_EXECUTE(Protection));
    CHECK(MiArchPteIsExecutable(Pte, TRUE) == !!MI_PROT_IS_EXECUTE(Protection));
    CHECK(MiArchPteIsExecutable(Pte, FALSE) == (MI_PROT_IS_EXECUTE(Protection) && !(Flags & MI_LEAF_USER)));
    CHECK(MiArchPteIsWritable(Pte) == !!MI_PROT_IS_WRITABLE(Protection));
    CHECK(MiArchPteIsCopyOnWrite(Pte) == (!MI_PROT_IS_WRITABLE(Protection) && MI_PROT_IS_COPY(Protection)));
    CHECK(MiArchPteIsHardwareWritable(Pte) == (MI_PROT_IS_WRITABLE(Protection) && (Flags & MI_LEAF_DIRTY)));
    CHECK(MiArchPteIsDirty(Pte) == (MI_PROT_IS_WRITABLE(Protection) && (Flags & MI_LEAF_DIRTY)));
    if (Cache & MI_LEAF_DEVICE)
        CHECK(MiArchPteLeafFlags(Pte) == MI_LEAF_DEVICE);
    else if (Cache & MI_LEAF_NOCACHE)
        CHECK(MiArchPteLeafFlags(Pte) == MI_LEAF_NOCACHE);
    else if (Cache & MI_LEAF_WRITECOMBINE)
        CHECK(MiArchPteLeafFlags(Pte) == MI_LEAF_WRITECOMBINE);
    else
        CHECK(MiArchPteLeafFlags(Pte) == 0);

    Updated = MiArchPteSetDirty(Pte, TRUE);
    CHECK(MiArchPteFrame(Updated) == Frame);
    CHECK(MiArchPteIsDirty(Updated) == !!MI_PROT_IS_WRITABLE(Protection));
    CHECK(MiArchPteIsHardwareWritable(Updated) == !!MI_PROT_IS_WRITABLE(Protection));
    Updated = MiArchPteSetDirty(Updated, FALSE);
    CHECK(!MiArchPteIsHardwareWritable(Updated));
    CHECK(MiArchPteIsWritable(Updated) == !!MI_PROT_IS_WRITABLE(Protection));
    CHECK(!MiArchPteIsAccessed(MiArchPteSetAccessed(Pte, FALSE)));
    CHECK(MiArchPteIsAccessed(MiArchPteSetAccessed(MiArchPteSetAccessed(Pte, FALSE), TRUE)));
    CHECK(MiArchPteLeafFlags(MiArchPteWithCache(Pte, MI_LEAF_NOCACHE)) == MI_LEAF_NOCACHE);
    CHECK(MiArchPteFrame(MiArchPteWithCache(Pte, MI_LEAF_DEVICE)) == Frame);
    CHECK(!MiArchPteNeedsBreak(Pte, MiArchPteSetDirty(Pte, TRUE)));
    CHECK(MiArchPteNeedsBreak(Pte, MiArchPteMakeLeaf(Frame ^ 1, Protection, Flags)));
}

static
VOID
CheckSoft(MI_SOFT_KIND Kind, ULONG Protection, ULONG64 Value)
{
    MI_PTE Pte = MiSoftMake(Kind, Protection, Value);

    /* A fault entry has bits 1:0 clear at both levels (ARM ARM B3.5.1). */
    CHECK((Pte & 3) == 0);
    CHECK(!MiArchPteIsValid(Pte));
    CHECK(MiSoftKind(Pte) == Kind);
    CHECK(MiSoftProtection(Pte) == Protection);
    CHECK(MiSoftValue(Pte) == Value);
    CHECK(MiSoftFile(Pte) == 0);
}

int main(void)
{
    static const ULONG CacheFlags[] = { 0, MI_LEAF_NOCACHE, MI_LEAF_WRITECOMBINE, MI_LEAF_DEVICE };
    static const ULONG64 Frames[] = { 0, 1, 0x80000, 0xABCDE, 0xFFFFF };
    ULONG Protection, Flags, Index, Kind;
    MI_PTE Pte;

    CHECK(sizeof(MI_PTE) == 4);
    for (Index = 0; Index < sizeof(Frames) / sizeof(Frames[0]); Index++)
    {
        for (Protection = 0; Protection <= MI_PROT_MASK; Protection++)
        {
            if (!MI_PROT_IS_ACCESSIBLE(Protection) || MI_PROT_IS_GUARD(Protection))
                continue;
            for (Flags = 0; Flags < 128; Flags++)
                CheckLeaf(Frames[Index], Protection, Flags & ~MI_LEAF_HARDWARE_DIRTY);
        }
    }
    CHECK(MiArchPteMakeLeaf(0x100000, MI_PROT_READWRITE, 0) == 0);
    CHECK(MiArchPteMakeBlock(0x400, MI_PROT_READWRITE, MI_LEAF_DIRTY) == 0);

    for (Kind = MiSoftDemandZero; Kind <= MiSoftResident; Kind++)
    {
        for (Protection = 0; Protection <= MI_PROT_MASK; Protection++)
        {
            for (Index = 0; Index < sizeof(Frames) / sizeof(Frames[0]); Index++)
                CheckSoft((MI_SOFT_KIND)Kind, Protection, Frames[Index]);
        }
    }
    for (Index = 0; Index < sizeof(CacheFlags) / sizeof(CacheFlags[0]); Index++)
    {
        Pte = MiSoftWithLeafCache(MiSoftMake(MiSoftResident, MI_PROT_NOACCESS, 0xFFFFF), CacheFlags[Index]);
        CHECK((Pte & 3) == 0);
        CHECK(MiSoftKind(Pte) == MiSoftResident);
        CHECK(MiSoftProtection(Pte) == MI_PROT_NOACCESS);
        CHECK(MiSoftValue(Pte) == 0xFFFFF);
        CHECK(MiSoftLeafCache(Pte) == CacheFlags[Index]);
    }

    Pte = MiArchPteMakeTable(0xABCDE, MI_LEAF_USER);
    CHECK((Pte & MI_ARM_PDE_TYPE_MASK) == MI_ARM_PDE_TABLE);
    CHECK((Pte & ~MI_ARM_PTE_FRAME) == MI_ARM_PDE_TABLE);
    CHECK(MiArchPteIsValid(Pte));
    CHECK(!MiArchPteIsLeafDescriptor(Pte));
    CHECK(!MiArchPteIsBlock(Pte, 1));
    CHECK(MiArchPteFrame(Pte) == 0xABCDE);
    CHECK(MiArchPteMakeTable(0x100000, 0) == 0);

    /* Two 16 KB roots: frames 0-3 for system space, 4-7 for a process. */
    for (Index = 0; Index < MI_ARM_ROOT_WORDS; Index++)
    {
        Ram[Index] = (Index & 1) ? MiArchPteMakeTable(Index + 16, 0) + MI_ARM_L2_TABLE_BYTES : 0;
        Ram[MI_ARM_ROOT_WORDS + Index] = 0;
    }
    MiArchInitializeProcessRoot(0, 4);
    for (Index = 0; Index < MI_ARM_ROOT_WORDS; Index++)
    {
        if (Index < MI_ARM_ROOT_KERNEL_INDEX * MI_ARCH_L1_SLOT_PTES)
            CHECK(Ram[MI_ARM_ROOT_WORDS + Index] == 0);
        else
            CHECK(Ram[MI_ARM_ROOT_WORDS + Index] == Ram[Index]);
    }

    printf("arm PTE: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
