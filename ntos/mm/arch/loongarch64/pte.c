/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Encode LoongArch64 leaf permissions and physical directory pointers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mienv.h>
#include "archdef.h"

#define LA_PLV_USER (3ULL << 2)
#define LA_MAT_MASK (3ULL << 4)
#define LA_WEAK_UNCACHED (2ULL << 4)
#define LA_GLOBAL (1ULL << 6)
#define LA_HUGE (1ULL << 6)
#define LA_HUGE_GLOBAL (1ULL << 12)
#define LA_WRITE (1ULL << 7)
#define LA_COPY (1ULL << 8)
#define LA_NOCACHE (1ULL << 9)
#define LA_SAVED_DIRTY (1ULL << 10)
#define LA_FRAME_MASK (((1ULL << MI_ARCH_PA_BITS) - 1) & ~(PAGE_SIZE - 1ULL))

C_ASSERT(MI_SOFT_KIND_SHIFT == 2);
C_ASSERT(sizeof(MI_PTE) == MI_ARCH_PTE_BYTES);

MI_PTE
MiArchPteWithCache(MI_PTE Pte, ULONG Flags)
{
    Pte &= ~(LA_MAT_MASK | LA_NOCACHE);
    if (Flags & MI_LEAF_DEVICE)
        return Pte;
    if (Flags & MI_LEAF_NOCACHE)
        return Pte | LA_NOCACHE;
    if (Flags & MI_LEAF_WRITECOMBINE)
        return Pte | LA_WEAK_UNCACHED;
    return Pte | MI_LA_CACHED;
}

ULONG
MiArchPteLeafFlags(MI_PTE Pte)
{
    switch (Pte & LA_MAT_MASK)
    {
        case 0:
            return (Pte & LA_NOCACHE) ? MI_LEAF_NOCACHE : MI_LEAF_DEVICE;
        case LA_WEAK_UNCACHED:
            return MI_LEAF_WRITECOMBINE;
        default:
            return 0;
    }
}

MI_PTE
MiArchPteMakeLeaf(ULONG64 Frame, ULONG Protection, ULONG Flags)
{
    MI_PTE Pte;

    if (Frame > (LA_FRAME_MASK >> PAGE_SHIFT) || !MI_PROT_IS_ACCESSIBLE(Protection) || MI_PROT_IS_GUARD(Protection))
        return 0;

    Pte = (Frame << PAGE_SHIFT) | MI_LA_VALID;
    if (Flags & MI_LEAF_USER)
        Pte |= LA_PLV_USER;
    else if (Flags & MI_LEAF_GLOBAL)
        Pte |= LA_GLOBAL;

    if (MI_PROT_IS_WRITABLE(Protection))
    {
        Pte |= LA_WRITE;
        if (Flags & MI_LEAF_DIRTY)
            Pte |= MI_LA_DIRTY;
    }
    else if (MI_PROT_IS_COPY(Protection))
    {
        Pte |= LA_COPY;
    }

    if (!MI_PROT_IS_EXECUTE(Protection))
        Pte |= MI_LA_NX;
    return MiArchPteWithCache(Pte, Flags | MI_PROT_LEAF_CACHE(Protection));
}

MI_PTE
MiArchPteMakeBlock(ULONG64 Frame, ULONG Protection, ULONG Flags)
{
    MI_PTE Leaf;

    if (Frame & MI_LA_INDEX_MASK)
        return 0;
    Leaf = MiArchPteMakeLeaf(Frame, Protection, Flags);
    if (!Leaf)
        return 0;
    MI_ASSERT(!(Leaf & LA_HUGE_GLOBAL));
    return Leaf | LA_HUGE | ((Leaf & LA_GLOBAL) ? LA_HUGE_GLOBAL : 0);
}

MI_PTE
MiArchPteBlockToPage(MI_PTE Pte, ULONG64 Frame)
{
    MI_PTE Leaf;

    MI_ASSERT(MiArchPteIsBlock(Pte, MI_ARCH_LARGE_LEVEL));
    MI_ASSERT(Frame <= (LA_FRAME_MASK >> PAGE_SHIFT));
    MI_ASSERT(!((MiArchPteFrame(Pte) ^ Frame) & ~MI_LA_INDEX_MASK));
    Leaf = (Pte & ~(LA_FRAME_MASK | LA_HUGE)) | (Frame << PAGE_SHIFT);
    return Leaf | ((Pte & LA_HUGE_GLOBAL) ? LA_GLOBAL : 0);
}

MI_PTE
MiArchPteMakeTable(ULONG64 Frame, ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    return Frame <= (LA_FRAME_MASK >> PAGE_SHIFT) ? Frame << PAGE_SHIFT : 0;
}

BOOLEAN
MiArchPteIsLeafDescriptor(MI_PTE Pte)
{
    return (Pte & (MI_LA_VALID | MI_LA_DIRTY)) != 0;
}

BOOLEAN
MiArchPteIsValid(MI_PTE Pte)
{
    return MiArchPteIsLeafDescriptor(Pte) || (Pte && !(Pte & ~LA_FRAME_MASK));
}

BOOLEAN
MiArchPteIsBlock(MI_PTE Pte, ULONG Level)
{
    return Level != 0 && (Pte & LA_HUGE) && MiArchPteIsLeafDescriptor(Pte);
}

ULONG64
MiArchPteFrame(MI_PTE Pte)
{
    return (Pte & LA_FRAME_MASK) >> PAGE_SHIFT;
}

BOOLEAN
MiArchPteIsUser(MI_PTE Pte)
{
    return (Pte & LA_PLV_USER) == LA_PLV_USER;
}

BOOLEAN
MiArchPteIsExecutable(MI_PTE Pte, BOOLEAN UserMode)
{
    return MiArchPteIsLeafDescriptor(Pte) && !(Pte & MI_LA_NX) && (!UserMode || MiArchPteIsUser(Pte));
}

MI_PTE
MiArchPteGrantUserExecute(MI_PTE Pte)
{
    return MiArchPteIsExecutable(Pte, TRUE) ? Pte : 0;
}

MI_PTE
MiArchPteRevokeUserExecute(MI_PTE Pte)
{
    return Pte;
}

BOOLEAN
MiArchPteIsHardwareWritable(MI_PTE Pte)
{
    return (Pte & (MI_LA_VALID | MI_LA_DIRTY)) == (MI_LA_VALID | MI_LA_DIRTY);
}

BOOLEAN
MiArchPteIsWritable(MI_PTE Pte)
{
    return (Pte & LA_WRITE) || MiArchPteIsHardwareWritable(Pte);
}

BOOLEAN
MiArchPteIsCopyOnWrite(MI_PTE Pte)
{
    return (Pte & LA_COPY) != 0;
}

BOOLEAN
MiArchPteIsAccessed(MI_PTE Pte)
{
    return (Pte & MI_LA_VALID) != 0;
}

BOOLEAN
MiArchPteIsDirty(MI_PTE Pte)
{
    return (Pte & ((Pte & MI_LA_VALID) ? MI_LA_DIRTY : LA_SAVED_DIRTY)) != 0;
}

MI_PTE
MiArchPteSetDirty(MI_PTE Pte, BOOLEAN Dirty)
{
    MI_PTE Bit = (Pte & MI_LA_VALID) ? MI_LA_DIRTY : LA_SAVED_DIRTY;

    if (!MiArchPteIsWritable(Pte))
        return Pte;
    Pte |= LA_WRITE;
    return Dirty ? Pte | Bit : Pte & ~Bit;
}

MI_PTE
MiArchPteSetAccessed(MI_PTE Pte, BOOLEAN Accessed)
{
    BOOLEAN Dirty;

    MI_ASSERT(MiArchPteIsLeafDescriptor(Pte));
    if (Accessed == MiArchPteIsAccessed(Pte))
        return Pte;
    Dirty = MiArchPteIsDirty(Pte);
    if (MiArchPteIsWritable(Pte))
        Pte |= LA_WRITE;
    Pte &= ~(MI_LA_VALID | MI_LA_DIRTY | LA_SAVED_DIRTY);
    if (Accessed)
        return Pte | MI_LA_VALID | (Dirty ? MI_LA_DIRTY : 0);
    return Pte | MI_LA_DIRTY | (Dirty ? LA_SAVED_DIRTY : 0);
}

BOOLEAN
MiArchIsSelfMapAddress(ULONG64 VirtualAddress)
{
    UNREFERENCED_PARAMETER(VirtualAddress);
    return FALSE;
}

BOOLEAN
MiArchPteMayBeCached(MI_PTE Pte)
{
    UNREFERENCED_PARAMETER(Pte);
    return TRUE;
}

BOOLEAN
MiArchPteNeedsBreak(MI_PTE Old, MI_PTE New)
{
    UNREFERENCED_PARAMETER(Old);
    UNREFERENCED_PARAMETER(New);
    return FALSE;
}
