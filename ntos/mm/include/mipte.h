/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/include/mipte.h
 * PURPOSE:     Page-table structures and interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#define MI_PROT_NONE              0x00
#define MI_PROT_READONLY          0x01
#define MI_PROT_EXECUTE           0x02
#define MI_PROT_EXECUTE_READ      0x03
#define MI_PROT_READWRITE         0x04
#define MI_PROT_WRITECOPY         0x05
#define MI_PROT_EXECUTE_READWRITE 0x06
#define MI_PROT_EXECUTE_WRITECOPY 0x07
#define MI_PROT_ACCESS_MASK       0x07
#define MI_PROT_NOCACHE           0x08
#define MI_PROT_GUARD             0x10
#define MI_PROT_NOACCESS          0x18
#define MI_PROT_WRITECOMBINE      0x18
#define MI_PROT_CACHE_MASK        0x18
#define MI_PROT_MASK              0x1F

#define MI_PROT_IS_WRITABLE(p)    (((p) & MI_PROT_ACCESS_MASK) == MI_PROT_READWRITE || \
                                   ((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE_READWRITE)
#define MI_PROT_IS_COPY(p)        (((p) & MI_PROT_ACCESS_MASK) == MI_PROT_WRITECOPY || \
                                   ((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE_WRITECOPY)
#define MI_PROT_IS_EXECUTE(p)     (((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE || \
                                   ((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE_READ || \
                                   ((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE_READWRITE || \
                                   ((p) & MI_PROT_ACCESS_MASK) == MI_PROT_EXECUTE_WRITECOPY)
#define MI_PROT_IS_ACCESSIBLE(p)  (((p) & MI_PROT_ACCESS_MASK) != MI_PROT_NONE)
#define MI_PROT_IS_NOACCESS(p)    (((p) & MI_PROT_MASK) == MI_PROT_NOACCESS)
#define MI_PROT_IS_GUARD(p)       (((p) & MI_PROT_CACHE_MASK) == MI_PROT_GUARD)
#define MI_PROT_IS_NOCACHE(p)     (((p) & MI_PROT_CACHE_MASK) == MI_PROT_NOCACHE)
#define MI_PROT_IS_WRITECOMBINE(p) (MI_PROT_IS_ACCESSIBLE(p) && \
                                    ((p) & MI_PROT_CACHE_MASK) == MI_PROT_WRITECOMBINE)
#define MI_PROT_CACHE(p)          ((MI_PROT_IS_NOCACHE(p) || MI_PROT_IS_WRITECOMBINE(p)) ? \
                                   ((p) & MI_PROT_CACHE_MASK) : 0)
#define MI_PROT_WITHOUT_CACHE(p)  ((p) & ~(ULONG)MI_PROT_CACHE(p))
#define MI_PROT_LEAF_CACHE(p)     (MI_PROT_IS_NOCACHE(p) ? MI_LEAF_NOCACHE : \
                                   (MI_PROT_IS_WRITECOMBINE(p) ? MI_LEAF_WRITECOMBINE : 0))
#define MI_PROT_FROM_LEAF_CACHE(f) (((f) & MI_LEAF_NOCACHE) ? MI_PROT_NOCACHE : \
                                    (((f) & MI_LEAF_WRITECOMBINE) ? MI_PROT_WRITECOMBINE : 0))
#define MI_PROT_IS_READABLE(p)    (MI_PROT_IS_ACCESSIBLE(p) && \
                                   ((p) & MI_PROT_ACCESS_MASK) != MI_PROT_EXECUTE)

#define MI_LEAF_USER              0x01
#define MI_LEAF_GLOBAL            0x02
#define MI_LEAF_DIRTY             0x04
#define MI_LEAF_NOCACHE           0x08
#define MI_LEAF_WRITECOMBINE      0x10
#define MI_LEAF_DEVICE            0x20
#define MI_LEAF_HARDWARE_DIRTY    0x40
#define MI_LEAF_PFN_CACHE         0x80 /* Resolve MDL cache attributes per physical page. */
#define MI_LEAF_CACHE_MASK        (MI_LEAF_NOCACHE | MI_LEAF_WRITECOMBINE | MI_LEAF_DEVICE)

/* Entries are as wide as the architecture's descriptors, not its pointers: a
 * 32-bit address space may still use 64-bit entries. */
#if defined(MI_ARCH_PTE_BYTES) && MI_ARCH_PTE_BYTES == 4
typedef ULONG MI_PTE, *PMI_PTE;
#else
typedef ULONG64 MI_PTE, *PMI_PTE;
#endif

#if defined(MI_ARCH_SOFT_RESERVED_BITS) && MI_ARCH_SOFT_RESERVED_BITS == 2
#define MI_SOFT_KIND_SHIFT        2
#define MI_SOFT_PROT_SHIFT        5
#define MI_SOFT_FILE_SHIFT        10
#else
#define MI_SOFT_KIND_SHIFT        1
#define MI_SOFT_PROT_SHIFT        4
#define MI_SOFT_FILE_SHIFT        9
#endif
#define MI_SOFT_KIND_MASK         0x7ULL
#define MI_SOFT_PROT_MASK         0x1FULL
#define MI_SOFT_FILE_MASK         0x3ULL
#define MI_SOFT_VALUE_SHIFT       12

typedef enum _MI_SOFT_KIND
{
    MiSoftNone = 0,
    MiSoftDemandZero,
    MiSoftTransition,
    MiSoftPageFile,
    MiSoftPrototype,
    MiSoftSubsection,
    MiSoftDecommitted,
    MiSoftResident
} MI_SOFT_KIND;

FORCEINLINE
MI_PTE
MiSoftMake(_In_ MI_SOFT_KIND Kind, _In_ ULONG Protection, _In_ ULONG64 Value)
{
    return ((ULONG64)Kind << MI_SOFT_KIND_SHIFT) |
           (((ULONG64)Protection & MI_SOFT_PROT_MASK) << MI_SOFT_PROT_SHIFT) |
           (Value << MI_SOFT_VALUE_SHIFT);
}

FORCEINLINE
MI_SOFT_KIND
MiSoftKind(_In_ MI_PTE Pte)
{
    return (MI_SOFT_KIND)((Pte >> MI_SOFT_KIND_SHIFT) & MI_SOFT_KIND_MASK);
}

FORCEINLINE
BOOLEAN
MiSoftIsUnbacked(_In_ MI_PTE Pte)
{
    MI_PTE Unprotected = Pte & ~(MI_SOFT_PROT_MASK << MI_SOFT_PROT_SHIFT);

    return Pte == 0 || Unprotected == ((MI_PTE)MiSoftDemandZero << MI_SOFT_KIND_SHIFT) ||
           Unprotected == ((MI_PTE)MiSoftDecommitted << MI_SOFT_KIND_SHIFT);
}

FORCEINLINE
ULONG
MiSoftProtection(_In_ MI_PTE Pte)
{
    return (ULONG)((Pte >> MI_SOFT_PROT_SHIFT) & MI_SOFT_PROT_MASK);
}

FORCEINLINE
ULONG64
MiSoftValue(_In_ MI_PTE Pte)
{
    return Pte >> MI_SOFT_VALUE_SHIFT;
}

FORCEINLINE
ULONG
MiSoftFile(_In_ MI_PTE Pte)
{
    return (ULONG)((Pte >> MI_SOFT_FILE_SHIFT) & MI_SOFT_FILE_MASK);
}

FORCEINLINE
MI_PTE
MiSoftWithLeafCache(_In_ MI_PTE Pte, _In_ ULONG LeafFlags)
{
    ULONG File;

    switch (LeafFlags & MI_LEAF_CACHE_MASK)
    {
        case 0:
            File = 0;
            break;
        case MI_LEAF_NOCACHE:
            File = 1;
            break;
        case MI_LEAF_WRITECOMBINE:
            File = 2;
            break;
        default:
            MI_ASSERT((LeafFlags & MI_LEAF_CACHE_MASK) == MI_LEAF_DEVICE);
            File = 3;
            break;
    }
    MI_ASSERT(MiSoftFile(Pte) == 0);
    return Pte | ((MI_PTE)File << MI_SOFT_FILE_SHIFT);
}

FORCEINLINE
ULONG
MiSoftLeafCache(_In_ MI_PTE Pte)
{
    static const ULONG LeafFlags[4] = { 0, MI_LEAF_NOCACHE, MI_LEAF_WRITECOMBINE, MI_LEAF_DEVICE };

    return LeafFlags[MiSoftFile(Pte)];
}

FORCEINLINE
MI_PTE
MiSoftWithProtection(_In_ MI_PTE Pte, _In_ ULONG Protection)
{
    return (Pte & ~(MI_SOFT_PROT_MASK << MI_SOFT_PROT_SHIFT)) |
           (((ULONG64)Protection & MI_SOFT_PROT_MASK) << MI_SOFT_PROT_SHIFT);
}

FORCEINLINE
BOOLEAN
MiProtApplyCache(
    _Inout_ PULONG Protection,
    _In_ ULONG Cache)
{
    if (Cache != 0 && MI_PROT_IS_GUARD(*Protection))
        return FALSE;
    *Protection = MI_PROT_WITHOUT_CACHE(*Protection) | Cache;
    return TRUE;
}

MI_PTE MiArchPteMakeLeaf(_In_ ULONG64 Frame, _In_ ULONG Protection, _In_ ULONG Flags);
MI_PTE MiArchPteMakeTable(_In_ ULONG64 Frame, _In_ ULONG Flags);
BOOLEAN MiArchPteIsValid(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsBlock(_In_ MI_PTE Pte, _In_ ULONG Level);
MI_PTE MiArchPteMakeBlock(_In_ ULONG64 Frame, _In_ ULONG Protection, _In_ ULONG Flags);
MI_PTE MiArchPteBlockToPage(_In_ MI_PTE Pte, _In_ ULONG64 Frame);
MI_PTE MiArchPteWithCache(_In_ MI_PTE Pte, _In_ ULONG Flags);
ULONG64 MiArchPteFrame(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsWritable(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsHardwareWritable(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsCopyOnWrite(_In_ MI_PTE Pte);
ULONG MiArchPteLeafFlags(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsDirty(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsAccessed(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsUser(_In_ MI_PTE Pte);
BOOLEAN MiArchPteIsLeafDescriptor(_In_ MI_PTE Pte);
BOOLEAN MiArchIsSelfMapAddress(_In_ ULONG64 VirtualAddress);
/* Resolve an address in a window the processor maps without page tables. */
BOOLEAN MiArchTranslateWindow(_In_ ULONG64 VirtualAddress, _Out_ PULONG64 PhysicalAddress, _Out_opt_ PMI_PTE LeafPte);
BOOLEAN MiArchPteIsExecutable(_In_ MI_PTE Pte, _In_ BOOLEAN UserMode);
MI_PTE MiArchPteGrantUserExecute(_In_ MI_PTE Pte);
MI_PTE MiArchPteRevokeUserExecute(_In_ MI_PTE Pte);
MI_PTE MiArchPteSetDirty(_In_ MI_PTE Pte, _In_ BOOLEAN Dirty);
MI_PTE MiArchPteSetAccessed(_In_ MI_PTE Pte, _In_ BOOLEAN Accessed);
BOOLEAN MiArchPteNeedsBreak(_In_ MI_PTE Old, _In_ MI_PTE New);
BOOLEAN MiArchPteMayBeCached(_In_ MI_PTE Pte);
VOID MiArchInitializeProcessRoot(_In_ ULONG64 SystemRootFrame, _In_ ULONG64 ProcessRootFrame);

ULONG64 MiArchBootRootFrame(VOID);
ULONG64 MiArchDebugRootFrame(_In_ ULONG64 VirtualAddress);
VOID MiArchBootClearUserHalf(_In_ ULONG64 RootFrame);
PVOID MiArchMapFrame(_In_ ULONG64 Frame);
PVOID MiArchDebugMapFrame(_In_ ULONG64 Frame);
VOID MiArchUnmapFrame(_In_ PVOID Mapping);
#define MI_FRAME_CACHE_BATCH 64

NTSTATUS MiArchSetFrameCache(_In_ ULONG Frame, _In_ ULONG Count, _In_ ULONG Flags);
ULONG64 MiArchBootFrameAlias(_In_ ULONG Frame);
VOID MiArchWriteBootPte(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value);
MI_PTE MiArchPteRead(_In_ PMI_PTE Slot);
VOID MiArchPteWrite(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value);
VOID MiArchPteReplaceTable(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value);
BOOLEAN MiArchPteCompareExchange(_Inout_ PMI_PTE Slot, _In_ MI_PTE Expected, _In_ MI_PTE Value);
VOID MiArchTlbInvalidate(_In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount, _In_ BOOLEAN AllProcessors);
VOID MiArchTlbInvalidateProcessors(_In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount, _In_ ULONG64 Processors);
VOID MiArchTlbInvalidateAll(_In_ BOOLEAN AllProcessors);
