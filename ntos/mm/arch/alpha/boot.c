/* SPDX-License-Identifier: GPL-3.0-only */
#include "hardware.h"
#include "shared.h"

_Static_assert(sizeof(KUSER_SHARED_DATA) <= 8192, "native shared data fits one Alpha page");

MI_ALPHA_PLATFORM MiAlphaPlatform;
ULONG64 MiAlphaActiveProcessors;
UCHAR MiAlphaPhysicalBits = 41;
static AlphaMemoryRange MiAlphaRanges[ALPHA_MAX_MEMORY_RANGES];
static ULONG MiAlphaRangeCount;
static ULONG64 MiAlphaRoot;
static BOOLEAN MiAlphaReady;
static BOOLEAN MiAlphaBootAdopted;

VOID MiAlphaPanic(PCSTR Reason)
{
    if (MiAlphaPlatform.Panic) MiAlphaPlatform.Panic(Reason);
    /* A platform panic callback must not return. */
    for (;;) { }
}

BOOLEAN MiAlphaPfnEncodable(ULONG64 Frame)
{
    UCHAR Bits = MiAlphaPhysicalBits < 44 ? 44 : MiAlphaPhysicalBits;
    return Frame < (1ULL << (Bits - 13));
}

BOOLEAN MiAlphaCanonical(ULONG64 Address)
{
    ULONG64 High = Address >> 42;
    return High == 0 || High == ((1ULL << 22) - 1);
}

BOOLEAN MiAlphaFrameIsRam(ULONG64 Frame)
{
    ULONG i;
    if (!MiAlphaReady || Frame >= (MI_ALPHA_DIRECT_RAM_BYTES >> 13) || !MiAlphaPfnEncodable(Frame))
        return FALSE;
    for (i = 0; i < MiAlphaRangeCount; ++i)
        if (Frame >= MiAlphaRanges[i].BasePage && Frame - MiAlphaRanges[i].BasePage < MiAlphaRanges[i].PageCount)
            return TRUE;
    return FALSE;
}

static BOOLEAN MiAlphaOwned(ULONG64 Frame)
{
    ULONG i;
    for (i = 0; i < MiAlphaRangeCount; ++i)
        if (Frame >= MiAlphaRanges[i].BasePage && Frame - MiAlphaRanges[i].BasePage < MiAlphaRanges[i].PageCount)
            return MiAlphaRanges[i].Kind == AlphaMemoryBootstrap || MiAlphaRanges[i].Kind == AlphaMemoryKernel;
    return FALSE;
}

NTSTATUS MiAlphaInitialize(const AlphaBootInfo *Info, UCHAR PhysicalBits,
                           ULONG64 ActiveProcessors, const MI_ALPHA_PLATFORM *Platform)
{
    const AlphaMemoryRange *Ranges;
    ULONG i, Count = 0;
    ULONG64 End = 0, Mask;
    MiAlphaReady = FALSE;
    MiAlphaBootAdopted = FALSE;
    if (!Info || !Platform || Info->Size != sizeof(*Info) || Info->Version != ALPHA_BOOT_VERSION ||
        Info->Magic != ALPHA_BOOT_MAGIC || Info->PalInterface != ALPHA_PAL_OSF || Info->PageShift != 13 ||
        Info->VptbVa != MI_ALPHA_VPTB || PhysicalBits < 32 || PhysicalBits > 44 ||
        !Info->ProcessorCount || Info->ProcessorCount > 64 || !ActiveProcessors ||
        !Info->MemoryRangesVa || !Info->MemoryRangeCount || Info->MemoryRangeCount > ALPHA_MAX_MEMORY_RANGES ||
        Info->MemoryRangeStride != sizeof(AlphaMemoryRange) ||
        !Platform->MapRamFrame || !Platform->CurrentRootFrame || !Platform->CurrentProcessorMask ||
        !Platform->LocalInvalidate || !Platform->LocalImb || !Platform->Panic)
        return STATUS_INVALID_PARAMETER;
    for (Mask = ActiveProcessors; Mask; Mask &= Mask - 1) ++Count;
    Mask = Platform->CurrentProcessorMask();
    if (Count > Info->ProcessorCount || !Mask || (Mask & (Mask - 1)) || !(Mask & ActiveProcessors) ||
        (Count > 1 && !Platform->RemoteInvalidate)) return STATUS_INVALID_PARAMETER;
    Ranges = (const AlphaMemoryRange *)(ULONG_PTR)Info->MemoryRangesVa;
    for (i = 0; i < Info->MemoryRangeCount; ++i)
    {
        ULONG64 Limit = 1ULL << ((PhysicalBits < 40 ? PhysicalBits : 40) - 13);
        if (!Ranges[i].PageCount || Ranges[i].BasePage < End || Ranges[i].BasePage >= Limit ||
            Ranges[i].PageCount > Limit - Ranges[i].BasePage || Ranges[i].Flags ||
            Ranges[i].Kind < AlphaMemoryUsable || Ranges[i].Kind > AlphaMemoryKernel)
            return STATUS_INVALID_PARAMETER;
        End = Ranges[i].BasePage + Ranges[i].PageCount;
    }
    MiAlphaPhysicalBits = PhysicalBits;
    MiAlphaRangeCount = Info->MemoryRangeCount;
    for (i = 0; i < MiAlphaRangeCount; ++i) MiAlphaRanges[i] = Ranges[i];
    if (!MiAlphaOwned(Info->RootPfn) || Platform->CurrentRootFrame() != Info->RootPfn)
        return STATUS_INVALID_PARAMETER;
    MiAlphaPlatform = *Platform;
    MiAlphaActiveProcessors = ActiveProcessors;
    MiAlphaRoot = Info->RootPfn;
    MiAlphaDescriptor.PhysicalAddressBits = PhysicalBits;
    MiAlphaReady = TRUE;
    return STATUS_SUCCESS;
}

PVOID MiArchMapFrame(ULONG64 Frame)
{
    return MiAlphaFrameIsRam(Frame) ? MiAlphaPlatform.MapRamFrame(Frame) : NULL;
}
PVOID MiArchDebugMapFrame(ULONG64 Frame) { return MiArchMapFrame(Frame); }
VOID MiArchUnmapFrame(PVOID Mapping) { UNREFERENCED_PARAMETER(Mapping); /* Stable RAM alias. */ }
ULONG64 MiArchBootFrameAlias(ULONG Frame) { return (ULONG_PTR)MiArchMapFrame(Frame); }
ULONG64 MiArchBootRootFrame(VOID) { return MiAlphaReady ? MiAlphaRoot : 0; }
ULONG64 MiArchDebugRootFrame(ULONG64 Address)
{
    UNREFERENCED_PARAMETER(Address);
    return MiAlphaReady ? MiAlphaPlatform.CurrentRootFrame() : 0;
}
NTSTATUS MiArchSetFrameCache(ULONG Frame, ULONG Count, ULONG Flags)
{
    ULONG64 i;
    if (Flags) return STATUS_NOT_SUPPORTED;
    for (i = Frame; i < (ULONG64)Frame + Count; ++i)
        if (!MiAlphaFrameIsRam(i)) return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}
BOOLEAN MiArchIsSelfMapAddress(ULONG64 Address) { return Address >= MI_ALPHA_VPTB; }
BOOLEAN MiArchTranslateWindow(ULONG64 Address, PULONG64 Physical, PMI_PTE Leaf)
{
    ULONG64 Pa;
    if (!Physical || Address < MI_ALPHA_KSEG || Address >= MI_ALPHA_SEG1) return FALSE;
    Pa = Address - MI_ALPHA_KSEG;
    if (!MiAlphaFrameIsRam(Pa >> 13)) return FALSE;
    *Physical = Pa;
    if (Leaf) *Leaf = MiArchPteMakeLeaf(Pa >> 13, MI_PROT_EXECUTE_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DIRTY);
    return TRUE;
}

PMI_PTE MiAlphaLookupPte(ULONG64 RootFrame, ULONG64 Address)
{
    int Level;
    PMI_PTE Table;
    if (!MiAlphaCanonical(Address) || (Address >= MI_ALPHA_KSEG && Address < MI_ALPHA_SEG1) ||
        MiArchIsSelfMapAddress(Address)) return NULL;
    for (Level = 2; Level >= 0; --Level)
    {
        MI_PTE Pte;
        Table = MiArchMapFrame(RootFrame);
        if (!Table) return NULL;
        Table += (Address >> (13 + 10 * Level)) & 1023;
        Pte = MiArchPteRead(Table);
        if (!Level) return Table;
        if ((Pte & (MI_ALPHA_V | MI_ALPHA_TABLE | MI_ALPHA_LEAF)) != (MI_ALPHA_V | MI_ALPHA_TABLE))
            return NULL;
        RootFrame = MiArchPteFrame(Pte);
    }
    return NULL;
}

/* Bounded, two-phase import: no live entry changes until the entire graph has
 * passed validation. The boot CPU must serialize this with all mapping edits. */
NTSTATUS MiAlphaAdoptBoot(VOID)
{
    ULONG64 Frames[MI_ALPHA_MAX_BOOT_TABLES];
    UCHAR Levels[MI_ALPHA_MAX_BOOT_TABLES];
    ULONG Head, Count = 1, i, j;
    MiAlphaBootAdopted = FALSE;
    if (!MiAlphaReady) return STATUS_INVALID_PARAMETER;
    Frames[0] = MiAlphaRoot; Levels[0] = 2;
    for (Head = 0; Head < Count; ++Head)
    {
        PMI_PTE Table = MiArchMapFrame(Frames[Head]);
        if (!Table || !MiAlphaOwned(Frames[Head])) return STATUS_INVALID_PARAMETER;
        for (i = 0; i < 1024; ++i)
        {
            MI_PTE Pte = MiArchPteRead(Table + i);
            ULONG64 Sw = Pte & MI_ALPHA_SOFTWARE;
            if (!(Pte & MI_ALPHA_V)) continue; /* Preserve software PTEs verbatim. */
            if (Pte & ~(MI_ALPHA_PFN_MASK | MI_ALPHA_SOFTWARE | MI_ALPHA_V | MI_ALPHA_FOR | MI_ALPHA_FOW |
                        MI_ALPHA_FOE | MI_ALPHA_ASM | MI_ALPHA_KRE | MI_ALPHA_URE | MI_ALPHA_KWE | MI_ALPHA_UWE))
                return STATUS_NOT_SUPPORTED;
            if (!MiAlphaFrameIsRam(Pte >> 32)) return STATUS_INVALID_PARAMETER;
            if (Levels[Head])
            {
                if (Sw && Sw != MI_ALPHA_TABLE) return STATUS_INVALID_PARAMETER;
                if ((Pte & (MI_ALPHA_KRE | MI_ALPHA_KWE)) != (MI_ALPHA_KRE | MI_ALPHA_KWE) ||
                    (Pte & (MI_ALPHA_URE | MI_ALPHA_UWE | MI_ALPHA_ASM | MI_ALPHA_FOR | MI_ALPHA_FOW)))
                    return STATUS_INVALID_PARAMETER;
                if (Head == 0 && i >= 512 && i < MI_ALPHA_ROOT_KERNEL) return STATUS_INVALID_PARAMETER;
                if (Head == 0 && i == MI_ALPHA_ROOT_SELF)
                {
                    if ((Pte >> 32) != MiAlphaRoot) return STATUS_INVALID_PARAMETER;
                    continue;
                }
                for (j = 0; j < Count && Frames[j] != (Pte >> 32); ++j) { }
                if (j < Count)
                {
                    if (Levels[j] != Levels[Head] - 1) return STATUS_INVALID_PARAMETER;
                    continue;
                }
                if (Count == MI_ALPHA_MAX_BOOT_TABLES) return STATUS_INSUFFICIENT_RESOURCES;
                Frames[Count] = Pte >> 32; Levels[Count++] = Levels[Head] - 1;
            }
            else if (!Sw)
            {
                if (!(Pte & MI_ALPHA_KRE) || (Pte & MI_ALPHA_FOR) ||
                    ((Pte & MI_ALPHA_UWE) && !(Pte & MI_ALPHA_URE))) return STATUS_NOT_SUPPORTED;
            }
            else if (!MiAlphaLeaf(Pte) || MiAlphaFaultBits(Pte) != Pte) return STATUS_INVALID_PARAMETER;
        }
    }
    {
        PMI_PTE Root = MiArchMapFrame(MiAlphaRoot);
        if (!(Root[MI_ALPHA_ROOT_SELF] & MI_ALPHA_V)) return STATUS_INVALID_PARAMETER;
    }
    for (Head = 0; Head < Count; ++Head)
    {
        PMI_PTE Table = MiArchMapFrame(Frames[Head]);
        for (i = 0; i < 1024; ++i)
        {
            MI_PTE Pte = MiArchPteRead(Table + i);
            if (!(Pte & MI_ALPHA_V) || (Pte & MI_ALPHA_SOFTWARE)) continue;
            if (Levels[Head]) Pte |= MI_ALPHA_TABLE;
            else
            {
                BOOLEAN Write = (Pte & (Pte & MI_ALPHA_URE ? MI_ALPHA_UWE : MI_ALPHA_KWE)) != 0;
                Pte |= MI_ALPHA_LEAF | MI_ALPHA_ACCESS;
                if (Write) Pte |= MI_ALPHA_WRITE;
                if (Write && !(Pte & MI_ALPHA_FOW)) Pte |= MI_ALPHA_DIRTY;
                if (!(Pte & MI_ALPHA_FOE)) Pte |= MI_ALPHA_EXEC;
            }
            MiArchPteWrite(Table + i, Pte);
        }
    }
    MiAlphaBootAdopted = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS MiAlphaSharedData(ULONG64 MiddleFrame, ULONG64 LeafFrame, ULONG64 DataFrame,
                                BOOLEAN Initialize)
{
    ULONG64 Wanted[3] = {MiddleFrame, LeafFrame, DataFrame};
    ULONG64 Frames[MI_ALPHA_MAX_BOOT_TABLES];
    ULONG64 Current;
    ULONG Head, Count = 1, Index, Other;
    AlphaSharedDataPlan Plan;
    if (!MiAlphaReady || !MiAlphaBootAdopted || MiAlphaPlatform.CurrentRootFrame() != MiAlphaRoot)
        return STATUS_INVALID_PARAMETER;
    Current = MiAlphaPlatform.CurrentProcessorMask();
    if (!Current || (Current & (Current - 1)) || Current != MiAlphaActiveProcessors)
        return STATUS_NOT_SUPPORTED;
    for (Index = 0; Index < 3; ++Index)
    {
        if (!MiAlphaFrameIsRam(Wanted[Index]) || !MiAlphaOwned(Wanted[Index]) || Wanted[Index] == MiAlphaRoot)
            return STATUS_INVALID_PARAMETER;
        for (Other = 0; Other < Index; ++Other)
            if (Wanted[Index] == Wanted[Other]) return STATUS_INVALID_PARAMETER;
    }
    Frames[0] = MiAlphaRoot;
    for (Head = 0; Head < Count; ++Head)
    {
        PMI_PTE Table = MiArchMapFrame(Frames[Head]);
        if (!Table) return STATUS_INVALID_PARAMETER;
        for (Index = 0; Index < 1024; ++Index)
        {
            MI_PTE Pte = MiArchPteRead(Table + Index);
            ULONG64 Frame;
            if (!(Pte & MI_ALPHA_V)) continue;
            Frame = MiArchPteFrame(Pte);
            for (Other = 0; Other < 3; ++Other)
                if (Wanted[Other] == Frame) return STATUS_CONFLICTING_ADDRESSES;
            if (!(Pte & MI_ALPHA_TABLE)) continue;
            for (Other = 0; Other < Count && Frames[Other] != Frame; ++Other) { }
            if (Other < Count) continue;
            if (Count == MI_ALPHA_MAX_BOOT_TABLES) return STATUS_INSUFFICIENT_RESOURCES;
            Frames[Count++] = Frame;
        }
    }
    Plan.Root = MiArchMapFrame(MiAlphaRoot);
    Plan.Middle = MiArchMapFrame(MiddleFrame);
    Plan.Leaf = MiArchMapFrame(LeafFrame);
    Plan.Data = MiArchMapFrame(DataFrame);
    Plan.MiddleEntry = MiArchPteMakeTable(MiddleFrame, 0);
    Plan.LeafEntry = MiArchPteMakeTable(LeafFrame, 0);
    Plan.DataEntry = MiArchPteMakeLeaf(DataFrame, MI_PROT_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DIRTY);
    if (!(Initialize ? AlphaSharedDataInitialize(&Plan) : AlphaSharedDataPublish(&Plan)))
        return STATUS_INVALID_PARAMETER;
    MiArchTlbInvalidate(ALPHA_SHARED_DATA_VA, 1, TRUE);
    return STATUS_SUCCESS;
}

NTSTATUS MiAlphaMapSharedData(ULONG64 MiddleFrame, ULONG64 LeafFrame, ULONG64 DataFrame)
{
    return MiAlphaSharedData(MiddleFrame, LeafFrame, DataFrame, FALSE);
}

NTSTATUS MiAlphaInitializeSharedData(ULONG64 MiddleFrame, ULONG64 LeafFrame, ULONG64 DataFrame)
{
    return MiAlphaSharedData(MiddleFrame, LeafFrame, DataFrame, TRUE);
}

VOID MiArchInitializeProcessRoot(ULONG64 SystemRootFrame, ULONG64 ProcessRootFrame)
{
    PMI_PTE Source = MiArchMapFrame(SystemRootFrame), Target = MiArchMapFrame(ProcessRootFrame);
    ULONG i;
    if (!Source || !Target || Source == Target) MiAlphaPanic("invalid process root");
    for (i = 0; i < 1024; ++i)
        MiArchPteWrite(Target + i, i >= MI_ALPHA_ROOT_KERNEL && i < MI_ALPHA_ROOT_SELF ? MiArchPteRead(Source + i) : 0);
    MiArchPteWrite(Target + MI_ALPHA_ROOT_SELF, MiArchPteMakeTable(ProcessRootFrame, 0));
}
VOID MiArchBootClearUserHalf(ULONG64 RootFrame)
{
    PMI_PTE Root = MiArchMapFrame(RootFrame);
    ULONG i;
    if (!Root || RootFrame != MiAlphaRoot) MiAlphaPanic("invalid boot root");
    for (i = 0; i < 512; ++i) MiArchPteWrite(Root + i, 0);
    MiArchTlbInvalidateAll(TRUE); /* Acknowledge before the caller reclaims tables. */
}
