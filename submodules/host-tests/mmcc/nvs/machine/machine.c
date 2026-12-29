/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/machine/machine.c
 * PURPOSE:     Host-native memory manager machine model
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "machine.h"
#include <mm/include/mipfndb.h>
#include <sched.h>

PMACHINE MachineCurrent;
_Thread_local ULONG MachineCpu;

#if defined(MACHINE_ARM64)
#define HW_VALID(p)        (((p) & 1) != 0)
#define HW_IS_TABLE(p, l)  ((l) != 0 && ((p) & 3) == 3)
#define HW_IS_LEAF(p, l)   (((l) == 0 && ((p) & 3) == 3) || ((l) != 0 && ((p) & 3) == 1))
#define HW_FRAME(p)        (((p) & 0x0000FFFFFFFFF000ULL) >> 12)
#define HW_USER(p)         (((p) & (1ULL << 6)) != 0)
#define HW_WRITE_OK(p)     (((p) & (1ULL << 7)) == 0)
#define HW_EXEC_OK(p, u)   (((p) & ((u) ? (1ULL << 54) : (1ULL << 53))) == 0)
#define HW_ACCESSED(p)     (((p) & (1ULL << 10)) != 0)
#define HW_SET_ACCESSED(p) ((p) | (1ULL << 10))
#define HW_CAN_AUTO_DIRTY(p) (((p) & (1ULL << 51)) != 0)
#define HW_SET_DIRTY(p)    ((p) & ~(1ULL << 7))
#define HW_TABLE_USER_OK(p) 1
#define HW_TABLE_WRITE_OK(p) 1
#define HW_SPLIT_ROOTS     1
#define HW_BREAK_SENSITIVE (0x0000FFFFFFFFF000ULL | (7ULL << 2) | (3ULL << 8) | (1ULL << 11) | 2ULL)
#elif defined(MACHINE_LOONGARCH64)
#define HW_VALID(p)        (((p) & 1) != 0)
#define HW_IS_TABLE(p, l)  ((l) != 0 && (p) && !((p) & ~0x0000FFFFFFFFF000ULL))
#define HW_PATH_VALID(p,l) (HW_VALID(p) || HW_IS_TABLE(p, l))
#define HW_IS_LEAF(p, l)   ((l) == 0 || ((p) & (1ULL << 6)) != 0)
#define HW_FRAME(p)        (((p) & 0x0000FFFFFFFFF000ULL) >> 12)
#define HW_LEAF_FRAME(p,l) (HW_FRAME(p) & ~((ULONG64)((l) != 0)))
#define HW_USER(p)         (((p) & 12) == 12)
#define HW_READ_OK(p)      (((p) & (1ULL << 61)) == 0)
#define HW_WRITE_OK(p)     (((p) & 2) != 0)
#define HW_EXEC_OK(p, u)   (((p) & (1ULL << 62)) == 0)
#define HW_ACCESSED(p)     HW_VALID(p)
#define HW_SET_ACCESSED(p) (p)
#define HW_CAN_AUTO_DIRTY(p) 0
#define HW_SET_DIRTY(p)    (p)
#define HW_TABLE_USER_OK(p) 1
#define HW_TABLE_WRITE_OK(p) 1
#define HW_SPLIT_ROOTS     1
#define HW_BREAK_SENSITIVE 0ULL

BOOLEAN
MiArchTranslateWindow(ULONG64 Address, PULONG64 Physical, PMI_PTE Leaf)
{
    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Physical);
    UNREFERENCED_PARAMETER(Leaf);
    return FALSE;
}
#elif defined(MACHINE_AMD64)
#define HW_VALID(p)        (((p) & 1) != 0)
#define HW_IS_TABLE(p, l)  ((l) != 0 && ((p) & (1ULL << 7)) == 0)
#define HW_IS_LEAF(p, l)   ((l) == 0 || ((p) & (1ULL << 7)) != 0)
#define HW_FRAME(p)        (((p) & 0x000FFFFFFFFFF000ULL) >> 12)
#define HW_USER(p)         (((p) & (1ULL << 2)) != 0)
#define HW_WRITE_OK(p)     (((p) & (1ULL << 1)) != 0)
#define HW_EXEC_OK(p, u)   (((p) & (1ULL << 63)) == 0)
#define HW_ACCESSED(p)     (((p) & (1ULL << 5)) != 0)
#define HW_SET_ACCESSED(p) ((p) | (1ULL << 5))
#define HW_CAN_AUTO_DIRTY(p) 0
#define HW_SET_DIRTY(p)    ((p) | (1ULL << 6))
#define HW_TABLE_USER_OK(p) (((p) & (1ULL << 2)) != 0)
#define HW_TABLE_WRITE_OK(p) (((p) & (1ULL << 1)) != 0)
#define HW_SPLIT_ROOTS     0
#define HW_BREAK_SENSITIVE 0ULL
#elif defined(MACHINE_I386)
#define HW_VALID(p)        (((p) & 1) != 0)
#define HW_IS_TABLE(p, l)  ((l) != 0 && ((p) & (1u << 7)) == 0)
#define HW_IS_LEAF(p, l)   ((l) == 0 || ((p) & (1u << 7)) != 0)
#define HW_FRAME(p)        (((ULONG64)(p) & 0xFFFFF000ULL) >> 12)
#define HW_USER(p)         (((p) & (1u << 2)) != 0)
#define HW_WRITE_OK(p)     (((p) & (1u << 1)) != 0)
#define HW_EXEC_OK(p, u)   ((void)(p), (void)(u), 1)
#define HW_ACCESSED(p)     (((p) & (1u << 5)) != 0)
#define HW_SET_ACCESSED(p) ((p) | (1u << 5))
#define HW_CAN_AUTO_DIRTY(p) 0
#define HW_SET_DIRTY(p)    ((p) | (1u << 6))
#define HW_TABLE_USER_OK(p) (((p) & (1u << 2)) != 0)
#define HW_TABLE_WRITE_OK(p) (((p) & (1u << 1)) != 0)
#define HW_SPLIT_ROOTS     0
#define HW_BREAK_SENSITIVE 0ULL
#elif defined(MACHINE_ARM)
/* ARMv7 short-descriptor small pages (ARM ARM B3.5.1) with SCTLR.TRE and SCTLR.AFE set. */
#define HW_VALID(p)        (((p) & 3) != 0)
#define HW_FRAME(p)        (((ULONG64)(p) & 0xFFFFF000ULL) >> 12)
#define HW_USER(p)         (((p) & (1u << 5)) != 0)
#define HW_WRITE_OK(p)     (((p) & (1u << 9)) == 0)
#define HW_EXEC_OK(p, u)   ((void)(u), ((p) & 1u) == 0)
#define HW_ACCESSED(p)     (((p) & (1u << 4)) != 0)
#define HW_SET_ACCESSED(p) ((p) | (1u << 4))
#define HW_CAN_AUTO_DIRTY(p) 0
#define HW_SET_DIRTY(p)    ((p) & ~(1u << 9))
#define HW_SPLIT_ROOTS     0
#define HW_BREAK_SENSITIVE (0xFFFFF000ULL | 0x4CULL | (1ULL << 10) | (1ULL << 11) | 2ULL)
#define HW_L1_TABLE        1u
#define HW_L1_TYPE(p)      ((p) & 3u)
#define HW_L1_SLOT_WORDS   4u
#define HW_L2_TABLE_BYTES  0x400u
#else
#error "select a machine personality"
#endif

#ifndef HW_PATH_VALID
#define HW_PATH_VALID(p,l) HW_VALID(p)
#endif
#ifndef HW_LEAF_FRAME
#define HW_LEAF_FRAME(p,l) HW_FRAME(p)
#endif
#ifndef HW_READ_OK
#define HW_READ_OK(p) 1
#endif

void
MachineCreate(PMACHINE Machine, ULONG64 FrameCount, ULONG CpuCount)
{
    memset(Machine, 0, sizeof(*Machine));
    if (posix_memalign((void **)&Machine->Ram, PAGE_SIZE, (size_t)FrameCount * PAGE_SIZE) != 0)
        abort();
    memset(Machine->Ram, 0, (size_t)FrameCount * PAGE_SIZE);
    Machine->FrameBusy = calloc(FrameCount, sizeof(*Machine->FrameBusy));
    Machine->FrameCache = calloc(FrameCount, sizeof(*Machine->FrameCache));
    if (Machine->FrameBusy == NULL || Machine->FrameCache == NULL)
        abort();
    Machine->FrameCount = FrameCount;
    Machine->CpuCount = CpuCount;
    Machine->StrictTlb = TRUE;
    MachineCurrent = Machine;
}

void
MachineDestroy(PMACHINE Machine)
{
    free(Machine->Ram);
    free(Machine->FrameBusy);
    free(Machine->FrameCache);
    free(Machine->WindowShadow);
    free(Machine->WindowOriginal);
    if (MachineCurrent == Machine)
        MachineCurrent = NULL;
}

PUCHAR
MachineFrame(PMACHINE Machine, ULONG64 Frame)
{
    if (Frame >= Machine->FrameCount)
    {
        __sync_fetch_and_add(&Machine->BadFrameAccesses, 1);
        return Machine->Ram;
    }

    return Machine->Ram + Frame * PAGE_SIZE;
}

PVOID
MiArchMapFrame(_In_ ULONG64 Frame)
{
    if (MachineCurrent->DirectFrames != 0 && Frame >= MachineCurrent->DirectFrames)
    {
        __sync_fetch_and_add(&MachineCurrent->DirectViolations, 1);
        return NULL;
    }
    return MachineFrame(MachineCurrent, Frame);
}

PVOID
MiHostWindowPointer(PVOID Context, ULONG Slot)
{
    PMI_PFN_WINDOW Window = Context;
    PMACHINE Machine = MachineCurrent;
    PUCHAR Source = MachineFrame(Machine, MiArchPteFrame(MiArchPteRead(Window->Slot[Slot])));

    if (Machine->WindowShadow == NULL)
    {
        Machine->WindowSlots = Window->SlotCount;
        Machine->WindowShadow = malloc((size_t)Window->SlotCount * PAGE_SIZE);
        Machine->WindowOriginal = malloc((size_t)Window->SlotCount * PAGE_SIZE);
        if (Machine->WindowShadow == NULL || Machine->WindowOriginal == NULL)
            abort();
    }
    memcpy(Machine->WindowShadow + (size_t)Slot * PAGE_SIZE, Source, PAGE_SIZE);
    memcpy(Machine->WindowOriginal + (size_t)Slot * PAGE_SIZE, Source, PAGE_SIZE);
    return Machine->WindowShadow + (size_t)Slot * PAGE_SIZE;
}

ULONG64
MiHostWindowSlot(PVOID Context, PVOID Mapping)
{
    PMACHINE Machine = MachineCurrent;
    ULONG_PTR Offset = (ULONG_PTR)Mapping - (ULONG_PTR)Machine->WindowShadow;

    UNREFERENCED_PARAMETER(Context);
    if (Machine->WindowShadow == NULL || Offset >= (ULONG_PTR)Machine->WindowSlots * PAGE_SIZE)
        return ~0ULL;
    return Offset >> PAGE_SHIFT;
}

VOID
MiHostWindowRelease(PVOID Context, ULONG Slot)
{
    PMI_PFN_WINDOW Window = Context;
    PMACHINE Machine = MachineCurrent;
    PUCHAR Target = MachineFrame(Machine, MiArchPteFrame(MiArchPteRead(Window->Slot[Slot])));
    PUCHAR Shadow = Machine->WindowShadow + (size_t)Slot * PAGE_SIZE;
    PUCHAR Original = Machine->WindowOriginal + (size_t)Slot * PAGE_SIZE;
    ULONG Index;

    for (Index = 0; Index < PAGE_SIZE; Index++)
    {
        if (Shadow[Index] != Original[Index])
            Target[Index] = Shadow[Index];
    }
    memset(Shadow, 0xDB, PAGE_SIZE);
}

VOID
MiArchUnmapFrame(_In_ PVOID Mapping)
{
    UNREFERENCED_PARAMETER(Mapping);
}

NTSTATUS
MiArchSetFrameCache(ULONG Frame, ULONG Count, ULONG Flags)
{
    ULONG Index;

    if (Frame >= MachineCurrent->FrameCount || Count > MachineCurrent->FrameCount - Frame)
        return STATUS_INVALID_PARAMETER;
    if (MachineCurrent->FrameCacheFailureFramePlusOne != 0 &&
        MachineCurrent->FrameCacheFailureFramePlusOne - 1 >= Frame &&
        MachineCurrent->FrameCacheFailureFramePlusOne - 1 - Frame < Count)
        return STATUS_NOT_SUPPORTED;
    for (Index = 0; Index < Count; Index++)
        __atomic_store_n(&MachineCurrent->FrameCache[Frame + Index], Flags, __ATOMIC_RELEASE);
    __atomic_fetch_add(&MachineCurrent->FrameCacheCalls, 1, __ATOMIC_RELAXED);
    return STATUS_SUCCESS;
}

VOID
MiArchSyncInstructionCache(_In_ PVOID BaseAddress, _In_ SIZE_T Length)
{
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(Length);
    if (MachineCurrent != NULL)
        __atomic_fetch_add(&MachineCurrent->IcacheSyncs, 1, __ATOMIC_RELAXED);
}

ULONG64
MiArchBootFrameAlias(ULONG Frame)
{
    UNREFERENCED_PARAMETER(Frame);
    return 0;
}

VOID
MiArchWriteBootPte(PMI_PTE Slot, MI_PTE Value)
{
    MiArchPteWrite(Slot, Value);
    MiArchTlbInvalidateAll(FALSE);
}

_Thread_local ULONG64 MachinePteReads;
_Thread_local PMI_PTE MachineLastPteRead;

MI_PTE
MiArchPteRead(_In_ PMI_PTE Slot)
{
    MachinePteReads++;
    MachineLastPteRead = Slot;
    return __atomic_load_n(Slot, __ATOMIC_SEQ_CST);
}

_Thread_local void (*MachineBeforePteUpdate)(PMI_PTE Slot);
_Thread_local void (*MachineBeforeTlbInvalidate)(ULONG64 VirtualAddress, ULONG64 PageCount);

BOOLEAN
MiArchPteCompareExchange(_Inout_ PMI_PTE Slot, _In_ MI_PTE Expected, _In_ MI_PTE Value)
{
    if (MachineBeforePteUpdate != NULL)
        MachineBeforePteUpdate(Slot);
    return __atomic_compare_exchange_n(Slot, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static
void
MachineAcquire(volatile int *Busy)
{
    unsigned Spins = 0;

    while (__sync_lock_test_and_set(Busy, 1))
    {
        if (++Spins > 64)
        {
            sched_yield();
            Spins = 0;
        }
    }
}

static
void
MachineCpuAcquire(PMACHINE Machine, ULONG Cpu)
{
    MachineAcquire(&Machine->Cpu[Cpu].Busy);
}

static
void
MachineCpuRelease(PMACHINE Machine, ULONG Cpu)
{
    __sync_lock_release(&Machine->Cpu[Cpu].Busy);
}

static
void
MachineCopyRam(PMACHINE Machine, PVOID Buffer, PUCHAR Mapping, SIZE_T Length, BOOLEAN Write)
{
    PUCHAR Cursor = Buffer;
    ULONG_PTR Offset = (ULONG_PTR)Mapping - (ULONG_PTR)Machine->Ram;
    ULONG64 RamSize = Machine->FrameCount * PAGE_SIZE;

    if (MiHostWindowSlot(NULL, Mapping) != ~0ULL)
    {
        if (Write)
            memcpy(Mapping, Cursor, Length);
        else
            memcpy(Cursor, Mapping, Length);
        return;
    }

    MI_ASSERT(Offset <= RamSize && Length <= RamSize - Offset);

    /* CPU accesses and emulated I/O may overlap during page writeback. Give
     * aligned 64-bit transfers defined host-C behavior, but release the frame
     * lock between words so that a page copy is not an atomic snapshot. These
     * locks never cover faults or I/O completion. Direct MM mappings (including
     * page tables and page initialization) still require the core's own locks. */
    while (Length != 0)
    {
        SIZE_T Chunk = sizeof(ULONG64) - (Offset & (sizeof(ULONG64) - 1));
        int *Busy = &Machine->FrameBusy[Offset >> PAGE_SHIFT];

        if (Chunk > Length)
            Chunk = Length;
        MachineAcquire(Busy);
        if (Write)
            memcpy(Mapping, Cursor, Chunk);
        else
            memcpy(Cursor, Mapping, Chunk);
        __sync_lock_release(Busy);
        Cursor += Chunk;
        Mapping += Chunk;
        Offset += Chunk;
        Length -= Chunk;
    }
}

void
MachineCopyFromRam(PMACHINE Machine, PVOID Buffer, const void *Mapping, SIZE_T Length)
{
    MachineCopyRam(Machine, Buffer, (PUCHAR)Mapping, Length, FALSE);
}

void
MachineCopyToRam(PMACHINE Machine, PVOID Mapping, const void *Buffer, SIZE_T Length)
{
    MachineCopyRam(Machine, (PVOID)Buffer, Mapping, Length, TRUE);
}

void
MachineSetUserRoot(PMACHINE Machine, ULONG Cpu, ULONG64 RootFrame)
{
    /* Root switches and remote invalidations share the emulated CPU's TLB. */
    MachineCpuAcquire(Machine, Cpu);
    Machine->Cpu[Cpu].UserRoot = RootFrame;
    memset(Machine->Cpu[Cpu].Tlb, 0, sizeof(Machine->Cpu[Cpu].Tlb));
    MachineCpuRelease(Machine, Cpu);
}

VOID
MiArchTlbInvalidateAll(_In_ BOOLEAN AllProcessors)
{
    PMACHINE Machine = MachineCurrent;
    ULONG Cpu;

    if (Machine->TlbDisabled)
        return;

    for (Cpu = 0; Cpu < Machine->CpuCount; Cpu++)
    {
        ULONG i;

        if (!AllProcessors && Cpu != MachineCpu)
            continue;

        MachineCpuAcquire(Machine, Cpu);
        for (i = 0; i < MACHINE_TLB_ENTRIES; i++)
            Machine->Cpu[Cpu].Tlb[i].Valid = FALSE;
        MachineCpuRelease(Machine, Cpu);
    }

    __sync_fetch_and_add(&Machine->TlbInvalidations, 1);
}

static
VOID
MachineTlbInvalidateCpus(_In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount, _In_ ULONG64 Processors)
{
    PMACHINE Machine = MachineCurrent;
    ULONG64 First = VirtualAddress >> PAGE_SHIFT;
    ULONG Cpu;

    if (MachineBeforeTlbInvalidate != NULL)
        MachineBeforeTlbInvalidate(VirtualAddress, PageCount);

    if (Machine->TlbDisabled)
        return;

    for (Cpu = 0; Cpu < Machine->CpuCount; Cpu++)
    {
        ULONG i;

        if (Cpu != MachineCpu && (Cpu >= 64 || !(Processors & (1ULL << Cpu))))
            continue;

        MachineCpuAcquire(Machine, Cpu);
        for (i = 0; i < MACHINE_TLB_ENTRIES; i++)
        {
            MACHINE_TLB_ENTRY *Entry = &Machine->Cpu[Cpu].Tlb[i];

            if (Entry->Valid && Entry->Vpn >= First && Entry->Vpn < First + PageCount)
                Entry->Valid = FALSE;
        }
        MachineCpuRelease(Machine, Cpu);
    }

    __sync_fetch_and_add(&Machine->TlbInvalidations, 1);
}

VOID
MiArchTlbInvalidate(_In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount, _In_ BOOLEAN AllProcessors)
{
    MachineTlbInvalidateCpus(VirtualAddress, PageCount, AllProcessors ? ~0ULL : 0);
}

VOID
MiArchTlbInvalidateProcessors(_In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount, _In_ ULONG64 Processors)
{
    MachineTlbInvalidateCpus(VirtualAddress, PageCount, Processors);
}

VOID
MiArchPteWrite(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value)
{
    PMACHINE Machine = MachineCurrent;
    MI_PTE Old = __atomic_load_n(Slot, __ATOMIC_SEQ_CST);
    BOOLEAN Broke = FALSE;

    if (MachineBeforePteUpdate != NULL)
        MachineBeforePteUpdate(Slot);

#if defined(MACHINE_ARM)
    /* A root slot is the four first-level entries of the four 1 KB tables in one leaf page. */
    if (HW_L1_TYPE(Value) == HW_L1_TABLE || HW_L1_TYPE(Old) == HW_L1_TABLE)
    {
        ULONG Index;

        MI_ASSERT((((PUCHAR)Slot - Machine->Ram) & (HW_L1_SLOT_WORDS * sizeof(MI_PTE) - 1)) == 0);
        MI_ASSERT(Value == 0 || (Value & 0xFFFu) == HW_L1_TABLE);
        if (Value != 0 && Old != 0 && Value != Old)
        {
            for (Index = 0; Index < HW_L1_SLOT_WORDS; Index++)
                __atomic_store_n(&Slot[Index], 0, __ATOMIC_SEQ_CST);
            MiArchTlbInvalidateAll(TRUE);
        }
        for (Index = HW_L1_SLOT_WORDS; Index-- != 0;)
            __atomic_store_n(&Slot[Index], Value ? Value + Index * HW_L2_TABLE_BYTES : 0, __ATOMIC_SEQ_CST);
        return;
    }
#endif

    if (MiArchPteNeedsBreak(Old, Value))
    {
        __atomic_store_n(Slot, 0, __ATOMIC_SEQ_CST);
        MiArchTlbInvalidateAll(TRUE);
        Broke = TRUE;
    }

    if (HW_VALID(Old) && HW_VALID(Value) && ((Old ^ Value) & HW_BREAK_SENSITIVE) != 0 && !Broke)
        __sync_fetch_and_add(&Machine->BreakBeforeMakeViolations, 1);

    __atomic_store_n(Slot, Value, __ATOMIC_SEQ_CST);
}

VOID
MiArchPteReplaceTable(_Inout_ PMI_PTE Slot, _In_ MI_PTE Value)
{
    MiArchPteWrite(Slot, Value);
}

static
ULONG64
MachineRoot(PMACHINE Machine, ULONG Cpu, ULONG64 VirtualAddress)
{
    if (HW_SPLIT_ROOTS)
        return (VirtualAddress >> 63) ? Machine->SystemRoot : Machine->Cpu[Cpu].UserRoot;

    return Machine->Cpu[Cpu].UserRoot ? Machine->Cpu[Cpu].UserRoot : Machine->SystemRoot;
}

#if defined(MACHINE_ARM)
static
PMI_PTE
MachineWalk(PMACHINE Machine, ULONG64 Root, ULONG64 VirtualAddress, PBOOLEAN TableUser, PBOOLEAN TableWrite,
            PULONG LeafLevel)
{
    PMI_PTE L1;
    MI_PTE Entry;
    ULONG64 Table;

    *TableUser = TRUE;
    *TableWrite = TRUE;

    if (Root == 0)
        return NULL;

    /* TTBCR.N = 0: 4096 first-level entries of 1 MB, each a 256-entry second-level table. */
    if ((Root & 3) != 0 || Root + 3 >= Machine->FrameCount)
    {
        __sync_fetch_and_add(&Machine->BadFrameAccesses, 1);
        return NULL;
    }
    L1 = (PMI_PTE)MachineFrame(Machine, Root);
    Entry = __atomic_load_n(&L1[(VirtualAddress >> 20) & 0xFFF], __ATOMIC_SEQ_CST);
    if (HW_L1_TYPE(Entry) != HW_L1_TABLE)
        return NULL;

    Table = Entry & 0xFFFFFC00u;
    if ((Table >> PAGE_SHIFT) >= Machine->FrameCount)
    {
        __sync_fetch_and_add(&Machine->BadFrameAccesses, 1);
        return NULL;
    }
    *LeafLevel = 0;
    return (PMI_PTE)(Machine->Ram + Table) + ((VirtualAddress >> PAGE_SHIFT) & 0xFF);
}
#else
static
PMI_PTE
MachineWalk(PMACHINE Machine, ULONG64 Root, ULONG64 VirtualAddress, PBOOLEAN TableUser, PBOOLEAN TableWrite,
            PULONG LeafLevel)
{
    const MI_ARCH_DESCRIPTOR *Arch = MiArchDescribe();
    ULONG64 Frame = Root;
    LONG Level;

    *TableUser = TRUE;
    *TableWrite = TRUE;

    if (Root == 0)
        return NULL;

    for (Level = Arch->PagingLevels - 1; Level >= 0; Level--)
    {
        ULONG Index = (ULONG)((VirtualAddress >> Arch->Level[Level].Shift) & Arch->Level[Level].IndexMask);
        PMI_PTE Slot = (PMI_PTE)MachineFrame(Machine, Frame) + Index;
        MI_PTE Entry = __atomic_load_n(Slot, __ATOMIC_SEQ_CST);

        if (!HW_PATH_VALID(Entry, Level))
            return (Level == 0) ? Slot : NULL;

        if (HW_IS_LEAF(Entry, Level))
        {
            *LeafLevel = (ULONG)Level;
            return Slot;
        }

        if (!HW_IS_TABLE(Entry, Level))
            return NULL;

        *TableUser = *TableUser && HW_TABLE_USER_OK(Entry);
        *TableWrite = *TableWrite && HW_TABLE_WRITE_OK(Entry);
        Frame = HW_FRAME(Entry);
    }

    return NULL;
}
#endif

BOOLEAN
MachineProbe(PMACHINE Machine, ULONG Cpu, ULONG64 VirtualAddress, PULONG64 Frame, PULONG64 LeafPte)
{
    BOOLEAN TableUser, TableWrite;
    ULONG LeafLevel = 0;
    PMI_PTE Slot = MachineWalk(Machine, MachineRoot(Machine, Cpu, VirtualAddress), VirtualAddress,
                               &TableUser, &TableWrite, &LeafLevel);
    MI_PTE Entry = Slot ? __atomic_load_n(Slot, __ATOMIC_SEQ_CST) : 0;

    if (LeafPte != NULL)
        *LeafPte = Entry;
    if (Frame != NULL)
        *Frame = HW_VALID(Entry) ? HW_LEAF_FRAME(Entry, LeafLevel) + (LeafLevel ? ((VirtualAddress >> PAGE_SHIFT) &
            ((1ULL << (MiArchDescribe()->Level[LeafLevel].Shift - PAGE_SHIFT)) - 1)) : 0) : 0;

    return Slot != NULL && HW_VALID(Entry);
}

static
BOOLEAN
MachineTranslate(PMACHINE Machine, ULONG Cpu, ULONG64 VirtualAddress, MACHINE_ACCESS Access, BOOLEAN UserMode,
                 PULONG64 Frame)
{
    const MI_ARCH_DESCRIPTOR *Arch = MiArchDescribe();
    ULONG64 Root = MachineRoot(Machine, Cpu, VirtualAddress);
    ULONG64 Vpn = VirtualAddress >> PAGE_SHIFT;
    MACHINE_TLB_ENTRY *Tlb = &Machine->Cpu[Cpu].Tlb[Vpn % MACHINE_TLB_ENTRIES];
    BOOLEAN TableUser, TableWrite;
    ULONG LeafLevel = 0;
    PMI_PTE Slot;
    MI_PTE Entry;

    if (!Machine->TlbDisabled && Tlb->Valid && Tlb->Vpn == Vpn && Tlb->Root == Root &&
        (!UserMode || Tlb->User) && (Access != MachineRead || Tlb->Readable) &&
        (Access != MachineWrite || Tlb->Writable) &&
        (Access != MachineExecute || Tlb->Executable))
    {
        __sync_fetch_and_add(&Machine->TlbHits, 1);

        if (Machine->StrictTlb)
        {
            Slot = MachineWalk(Machine, Root, VirtualAddress, &TableUser, &TableWrite, &LeafLevel);
            Entry = Slot ? __atomic_load_n(Slot, __ATOMIC_SEQ_CST) : 0;

            ULONG64 CurrentFrame = HW_LEAF_FRAME(Entry, LeafLevel) + (LeafLevel ? (Vpn &
                ((1ULL << (Arch->Level[LeafLevel].Shift - PAGE_SHIFT)) - 1)) : 0);

            if (!HW_VALID(Entry) || CurrentFrame != Tlb->Frame ||
                (Access == MachineRead && !HW_READ_OK(Entry)) || (Access == MachineWrite && !HW_WRITE_OK(Entry)))
            {
                __sync_fetch_and_add(&Machine->StaleTlbUses, 1);
            }
        }

        *Frame = Tlb->Frame;
        return TRUE;
    }

    __sync_fetch_and_add(&Machine->TlbMisses, 1);

    for (;;)
    {
        MI_PTE Updated;

        Slot = MachineWalk(Machine, Root, VirtualAddress, &TableUser, &TableWrite, &LeafLevel);
        if (Slot == NULL)
            return FALSE;

        Entry = __atomic_load_n(Slot, __ATOMIC_SEQ_CST);
        if (!HW_VALID(Entry))
            return FALSE;

        if (UserMode && (!HW_USER(Entry) || !TableUser))
            return FALSE;
        if (Access == MachineRead && !HW_READ_OK(Entry))
            return FALSE;
        if (Access == MachineExecute && !HW_EXEC_OK(Entry, UserMode))
            return FALSE;

        Updated = Entry;

        if (!HW_ACCESSED(Entry))
        {
            if (!Machine->HardwareAccessDirty)
                return FALSE;
            Updated = HW_SET_ACCESSED(Updated);
        }

        if (Access == MachineWrite)
        {
            if (!TableWrite)
                return FALSE;

            if (!HW_WRITE_OK(Entry))
            {
                if (!Machine->HardwareAccessDirty || !HW_CAN_AUTO_DIRTY(Entry))
                    return FALSE;
                Updated = HW_SET_DIRTY(Updated);
            }
#if defined(MACHINE_AMD64) || defined(MACHINE_I386)
            Updated = HW_SET_DIRTY(Updated);
#endif
        }

#if defined(MACHINE_AMD64) || defined(MACHINE_I386)
        Updated = HW_SET_ACCESSED(Updated);
#endif

        if (Updated == Entry ||
            __atomic_compare_exchange_n(Slot, &Entry, Updated, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        {
            Entry = Updated;
            break;
        }
    }

    *Frame = HW_LEAF_FRAME(Entry, LeafLevel) + (LeafLevel ? ((VirtualAddress >> PAGE_SHIFT) &
                                             ((1ULL << (Arch->Level[LeafLevel].Shift - PAGE_SHIFT)) - 1)) : 0);

    Tlb->Valid = FALSE;
    Tlb->Root = Root;
    Tlb->Vpn = Vpn;
    Tlb->Frame = *Frame;
    Tlb->User = HW_USER(Entry) && TableUser;
    Tlb->Readable = HW_READ_OK(Entry);
    Tlb->Writable = HW_WRITE_OK(Entry) && TableWrite;
    Tlb->Executable = HW_EXEC_OK(Entry, UserMode);
    Tlb->Valid = TRUE;
    return TRUE;
}

NTSTATUS
MachineAccessMemory(PMACHINE Machine, ULONG Cpu, ULONG64 VirtualAddress, PVOID Buffer, SIZE_T Length,
                    MACHINE_ACCESS Access, BOOLEAN UserMode)
{
    PUCHAR Cursor = Buffer;

    MachineCpu = Cpu;

    while (Length != 0)
    {
        SIZE_T Chunk = PAGE_SIZE - (SIZE_T)(VirtualAddress & (PAGE_SIZE - 1));
        ULONG64 Frame = 0;
        ULONG Attempts = 0;

        if (Chunk > Length)
            Chunk = Length;

        MachineCpuAcquire(Machine, Cpu);

        while (!MachineTranslate(Machine, Cpu, VirtualAddress, Access, UserMode, &Frame))
        {
            NTSTATUS Status;

            MachineCpuRelease(Machine, Cpu);
            __sync_fetch_and_add(&Machine->Faults, 1);
            if (Machine->Fault == NULL || ++Attempts > 16)
                return STATUS_ACCESS_VIOLATION;

            Status = Machine->Fault(Machine->FaultContext, Cpu, VirtualAddress, Access, UserMode);
            if (!NT_SUCCESS(Status) || Status == STATUS_GUARD_PAGE_VIOLATION)
                return Status;

            MachineCpuAcquire(Machine, Cpu);
        }

        if (Cursor != NULL)
        {
            PUCHAR Physical = MachineFrame(Machine, Frame) + (VirtualAddress & (PAGE_SIZE - 1));

            if (Access == MachineWrite)
                MachineCopyToRam(Machine, Physical, Cursor, Chunk);
            else
                MachineCopyFromRam(Machine, Cursor, Physical, Chunk);

            Cursor += Chunk;
        }

        MachineCpuRelease(Machine, Cpu);
        VirtualAddress += Chunk;
        Length -= Chunk;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
MachineTouch(PMACHINE Machine, ULONG Cpu, ULONG64 VirtualAddress, MACHINE_ACCESS Access, BOOLEAN UserMode)
{
    return MachineAccessMemory(Machine, Cpu, VirtualAddress, NULL, 1, Access, UserMode);
}
