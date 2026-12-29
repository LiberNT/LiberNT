/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Maintain LoongArch64 translations on every active processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mienv.h>

VOID
MiArchUnmapFrame(PVOID Mapping)
{
    ASSERT((ULONG_PTR)Mapping >= MI_LA_KERNEL_BASE);
    UNREFERENCED_PARAMETER(Mapping);
}

BOOLEAN
MiArchTranslateWindow(ULONG64 Address, PULONG64 Physical, PMI_PTE Leaf)
{
    ULONG64 Window[4], Index;
    const ULONG64 Mask = (1ULL << MI_ARCH_PA_BITS) - 1;

    ASSERT(Physical != NULL);
    __asm__ volatile ("csrrd %0, 0x180" : "=r"(Window[0]));
    __asm__ volatile ("csrrd %0, 0x181" : "=r"(Window[1]));
    __asm__ volatile ("csrrd %0, 0x182" : "=r"(Window[2]));
    __asm__ volatile ("csrrd %0, 0x183" : "=r"(Window[3]));
    for (Index = 0; Index < RTL_NUMBER_OF(Window); ++Index)
    {
        ULONG Attribute, Flags, Protection;

        if (!(Window[Index] & 1) || (Address >> 60) != (Window[Index] >> 60))
            continue;

        *Physical = Address & Mask;
        if (Leaf)
        {
            Attribute = (ULONG)((Window[Index] >> 4) & 3);
            Flags = Attribute == 0 ? MI_LEAF_DEVICE : Attribute == 2 ? MI_LEAF_WRITECOMBINE : 0;
            Protection = Index < 2 ? MI_PROT_EXECUTE_READWRITE : MI_PROT_READWRITE;
            *Leaf = MiArchPteMakeLeaf(*Physical >> PAGE_SHIFT, Protection, Flags | MI_LEAF_DIRTY);
        }
        return TRUE;
    }
    return FALSE;
}

static
VOID
MiLaFlushLocalTb(VOID)
{
    __asm__ volatile ("dbar 0\n\tinvtlb 0, $zero, $zero\n\tibar 0" ::: "memory");
}

static
BOOLEAN
MiLaShootDown(KAFFINITY Processors, ULONG64 VirtualAddress, ULONG64 PageCount)
{
#ifdef MM_EARLY_BOOT
    UNREFERENCED_PARAMETER(Processors);
    UNREFERENCED_PARAMETER(VirtualAddress);
    UNREFERENCED_PARAMETER(PageCount);
    return FALSE;
#else
    if (KeNumberProcessors <= 1)
        return FALSE;
    KiIpiSendTbFlush(Processors, (PVOID)(ULONG_PTR)VirtualAddress, PageCount > MAXULONG ? 0 : (ULONG)PageCount);
    return TRUE;
#endif
}

static
KAFFINITY
MiLaActiveProcessors(VOID)
{
#ifdef MM_EARLY_BOOT
    return 1;
#else
    return KeActiveProcessors.Bitmap[0];
#endif
}

static
KAFFINITY
MiLaCurrentProcessor(VOID)
{
#ifdef MM_EARLY_BOOT
    return 1;
#else
    return KeGetCurrentPrcb()->SetMember;
#endif
}

VOID
MiArchTlbInvalidateAll(BOOLEAN AllProcessors)
{
    if (!AllProcessors || !MiLaShootDown(MiLaActiveProcessors(), 0, 0))
        MiLaFlushLocalTb();
}

VOID
MiArchTlbInvalidate(ULONG64 VirtualAddress, ULONG64 PageCount, BOOLEAN AllProcessors)
{
    if (!PageCount)
        return;

    ASSERT(!(VirtualAddress & (PAGE_SIZE - 1)));
    if (!AllProcessors || !MiLaShootDown(MiLaActiveProcessors(), VirtualAddress, PageCount))
        MiLaFlushLocalTb();
}

VOID
MiArchTlbInvalidateProcessors(ULONG64 VirtualAddress, ULONG64 PageCount, ULONG64 Processors)
{
    if (!PageCount)
        return;

    ASSERT(!(VirtualAddress & (PAGE_SIZE - 1)));
    if (!MiLaShootDown((KAFFINITY)Processors | MiLaCurrentProcessor(), VirtualAddress, PageCount))
        MiLaFlushLocalTb();
}

VOID
MiArchSyncInstructionCache(PVOID BaseAddress, SIZE_T Length)
{
    ASSERT(BaseAddress != NULL || !Length);
    UNREFERENCED_PARAMETER(BaseAddress);
    if (Length)
        __asm__ volatile ("dbar 0\n\tibar 0" ::: "memory");
}
