/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 frame access and loader root adoption for the executive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/nt/mint.h>
#include <mm/include/mienv.h>
#include <mm/include/mipte.h>
#include "archdef.h"

VOID
NTAPI
MiInitializeKernelVaLayout(_In_ const LOADER_PARAMETER_BLOCK *LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);
    MmSystemRangeStart = (PVOID)(ULONG_PTR)MiArchDescribe()->SystemAddressStart;
}

PVOID
MiArchMapFrame(_In_ ULONG64 Frame)
{
    MI_ASSERT(Frame < MI_LA_PAGE_LIMIT);
    return (PVOID)(MI_LA_KERNEL_BASE | (Frame << PAGE_SHIFT));
}

PVOID
MiArchDebugMapFrame(_In_ ULONG64 Frame)
{
    if (Frame >= MI_LA_PAGE_LIMIT)
        return NULL;
    return MiArchMapFrame(Frame);
}

ULONG64
MiArchBootRootFrame(VOID)
{
    ULONG64 Root;

    __asm__ __volatile__("csrrd %0, 0x1A" : "=r"(Root));
    return Root >> PAGE_SHIFT;
}

ULONG64
MiArchDebugRootFrame(_In_ ULONG64 VirtualAddress)
{
    ULONG64 Root;

    if (VirtualAddress & MI_LA_KERNEL_BASE)
        __asm__ __volatile__("csrrd %0, 0x1A" : "=r"(Root));
    else
        __asm__ __volatile__("csrrd %0, 0x19" : "=r"(Root));
    return Root >> PAGE_SHIFT;
}

VOID
MiArchBootClearUserHalf(_In_ ULONG64 RootFrame)
{
    const ULONG First = (MI_LA_KERNEL_BASE >> MI_ARCH_L3_SHIFT) & MI_LA_INDEX_MASK;
    PMI_PTE Root = MiArchMapFrame(RootFrame);
    ULONG64 Base = RootFrame << PAGE_SHIFT;
    ULONG Index;

    for (Index = 0; Index < First; ++Index)
        __atomic_store_n(&Root[Index], 0ULL, __ATOMIC_RELEASE);
    __asm__ __volatile__("dbar 0\n\t"
                         "csrwr %0, 0x19"
                         : "+r"(Base)
                         :
                         : "memory");
    MiArchTlbInvalidateAll(TRUE);
    MiArchUnmapFrame(Root);
}

ULONG64
MiArchBootFrameAlias(_In_ ULONG Frame)
{
    UNREFERENCED_PARAMETER(Frame);
    return 0;
}

NTSTATUS
MiArchSetFrameCache(_In_ ULONG Frame, _In_ ULONG Count, _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Frame);
    UNREFERENCED_PARAMETER(Count);
    /* TODO: change direct-map cache attributes with synchronized TLB invalidation */
    return Flags ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
}

VOID
MiArchWriteBootPte(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value)
{
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    MiArchPteWrite(Slot, Value);
    MiArchTlbInvalidateAll(FALSE);
    KeLowerIrql(OldIrql);
}
