/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntfault.c
 * PURPOSE:     NT page-fault dispatch and memory manager integration
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <internal/etw.h>
#include "../../kdbg/kdbbreak.h"

#ifndef MM_USER_STACK_GUARD_PAGES
#define MM_USER_STACK_GUARD_PAGES 1
#endif

VOID
MiShrinkUserStackToGuard(
    _In_ PEPROCESS Process,
    _In_ ULONG64 Base,
    _In_ ULONG64 Size)
{
    PTEB Teb = PsGetCurrentThread()->Tcb.Teb;
    ULONG64 End = Base + Size;

    if (Process != PsGetCurrentProcess() || Teb == NULL || KeIsAttachedProcess())
        return;

    _SEH2_TRY
    {
        if (Base >= (ULONG64)(ULONG_PTR)Teb->NtTib.StackLimit && End <= (ULONG64)(ULONG_PTR)Teb->NtTib.StackBase)
            Teb->NtTib.StackLimit = (PVOID)(ULONG_PTR)End;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
}

static
NTSTATUS
MiCheckForUserStackOverflow(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PVOID Address)
{
    PETHREAD Thread = PsGetCurrentThread();
    PTEB Teb = Thread->Tcb.Teb;
    ULONG64 StackBase, StackLimit, DeallocationStack, Guaranteed, Page, Next, Size;
    ULONG64 GuardSize = MM_USER_STACK_GUARD_PAGES * PAGE_SIZE;
    ULONG64 OverflowReserve;
    NTSTATUS Status = STATUS_GUARD_PAGE_VIOLATION;
#ifdef _WIN64
    PTEB32 Wow64Teb = NULL;
#endif

    if (Teb == NULL || KeIsAttachedProcess() || Thread->AddressSpaceOwner)
        return STATUS_GUARD_PAGE_VIOLATION;

    _SEH2_TRY
    {
        StackBase = (ULONG64)(ULONG_PTR)Teb->NtTib.StackBase;
        StackLimit = (ULONG64)(ULONG_PTR)Teb->NtTib.StackLimit;
        DeallocationStack = (ULONG64)(ULONG_PTR)Teb->DeallocationStack;
        Guaranteed = Teb->GuaranteedStackBytes;

#ifdef _WIN64
        if (Teb->WowTebOffset != 0)
        {
            Wow64Teb = (PTEB32)((PUCHAR)Teb + Teb->WowTebOffset);

            if ((ULONG64)(ULONG_PTR)Address < Wow64Teb->NtTib.StackBase &&
                (ULONG64)(ULONG_PTR)Address >= Wow64Teb->DeallocationStack)
            {
                StackBase = Wow64Teb->NtTib.StackBase;
                StackLimit = Wow64Teb->NtTib.StackLimit;
                DeallocationStack = Wow64Teb->DeallocationStack;
                Guaranteed = Wow64Teb->GuaranteedStackBytes;
                GuardSize = MM_WOW64_STACK_GUARD_PAGES * PAGE_SIZE;
            }
            else
            {
                Wow64Teb = NULL;
            }
        }
#endif

        Page = (ULONG64)(ULONG_PTR)PAGE_ALIGN(Address);

        if ((ULONG64)(ULONG_PTR)Address >= StackBase || (ULONG64)(ULONG_PTR)Address < DeallocationStack)
            _SEH2_YIELD(return STATUS_GUARD_PAGE_VIOLATION);

        Guaranteed = ROUND_TO_PAGES(Guaranteed);
        OverflowReserve = max(GuardSize, 2 * PAGE_SIZE);
        if (Guaranteed != 0 && Guaranteed < StackBase - DeallocationStack)
        {
            GuardSize = max(GuardSize, Guaranteed + PAGE_SIZE);
            OverflowReserve = GuardSize;
        }
        else
        {
            Guaranteed = PAGE_SIZE;
        }

        if (Page - DeallocationStack <= OverflowReserve)
        {
            Next = (DeallocationStack & ~((ULONG64)PAGE_SIZE - 1)) + PAGE_SIZE;
            Size = Guaranteed;

            if (StackLimit > Next && StackLimit <= StackBase && StackLimit - Next > Size)
                Size = StackLimit - Next;

            if (NT_SUCCESS(MiAllocateVirtualMemory(Space, &Next, &Size, MI_MEM_COMMIT, MI_PROT_READWRITE)))
            {
#ifdef _WIN64
                if (Wow64Teb != NULL)
                    Wow64Teb->NtTib.StackLimit = (ULONG)Next;
                else
#endif
                    Teb->NtTib.StackLimit = (PVOID)(ULONG_PTR)Next;
            }

            _SEH2_YIELD(return STATUS_STACK_OVERFLOW);
        }

        Next = Page - GuardSize;
        Size = GuardSize;
        Status = MiAllocateVirtualMemory(Space, &Next, &Size, MI_MEM_COMMIT, MI_PROT_READWRITE | MI_PROT_GUARD);

        if (NT_SUCCESS(Status))
        {
            ULONG64 CommitBase = Page + PAGE_SIZE;

            if (GuardSize > PAGE_SIZE && CommitBase < StackLimit)
            {
                ULONG64 CommitSize = min(StackLimit - CommitBase, GuardSize - PAGE_SIZE);
                ULONG Old;

                if (!NT_SUCCESS(MiProtectVirtualMemory(Space, &CommitBase, &CommitSize, MI_PROT_READWRITE, &Old)))
                    _SEH2_YIELD(return STATUS_STACK_OVERFLOW);
            }

#ifdef _WIN64
            if (Wow64Teb != NULL)
                Wow64Teb->NtTib.StackLimit = (ULONG)Page;
            else
#endif
                Teb->NtTib.StackLimit = (PVOID)(ULONG_PTR)Page;

            Status = STATUS_PAGE_FAULT_GUARD_PAGE;
        }
        else
        {
            Status = STATUS_STACK_OVERFLOW;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_GUARD_PAGE_VIOLATION;
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
MmAccessFaultEx(
    _In_ ULONG FaultCode,
    _In_ PVOID Address,
    _In_ KPROCESSOR_MODE Mode,
    _In_ PVOID TrapInformation,
    _In_ BOOLEAN AddressSpaceLocked)
{
    MI_FAULT_ACCESS Access = MI_IS_INSTRUCTION_FETCH(FaultCode) ? MiFaultExecute
                                                                : (MI_IS_WRITE_ACCESS(FaultCode) ? MiFaultWrite
                                                                                                 : MiFaultRead);
    PMI_ADDRESS_SPACE Space;
    ULONG Attempts = 0;
    PEPROCESS Process;
    NTSTATUS Status;
    BOOLEAN AllowExecutableWrite = (PsGetCurrentThread()->ExecutableWriteAllowed != 0);
    BOOLEAN ExecuteData = FALSE;
    ETWP_KERNEL_TIMING Timing;
    MI_FAULT_TRACE Trace;
    BOOLEAN Tracing, Watched, KeepGuard;

    UNREFERENCED_PARAMETER(AddressSpaceLocked);

    if (MiArchIsSelfMapAddress((ULONG64)(ULONG_PTR)Address))
        return STATUS_ACCESS_VIOLATION;

    if (KeGetCurrentIrql() > APC_LEVEL)
    {
        ULONG64 Physical;
        MI_PTE Leaf;

        if (MI_IS_SYSTEM_VA(Address) &&
            MiPtTranslate(&MiSystem.SystemSpace, (ULONG64)(ULONG_PTR)Address, &Physical, &Leaf) &&
            (Access != MiFaultWrite || (MiArchPteIsWritable(Leaf) && MiArchPteIsDirty(Leaf))) &&
            (Access != MiFaultExecute || MiArchPteIsExecutable(Leaf, FALSE)))
        {
            return STATUS_SUCCESS;
        }

        return STATUS_IN_PAGE_ERROR;
    }

    if (MI_IS_SYSTEM_VA(Address))
    {
        if (Mode != KernelMode)
            return STATUS_ACCESS_VIOLATION;

        Space = &MiSystem.SystemSpace;
        Process = NULL;

        if (MmIsSessionAddress(Address))
        {
            Space = MiSessionSpaceOfProcess(PsGetCurrentProcess());
            if (Space == NULL)
                return STATUS_ACCESS_VIOLATION;
            ASSERT(Space->IsSession && Space->IsSystem);
            ASSERT((ULONG64)(ULONG_PTR)Address >= Space->LowestVa && (ULONG64)(ULONG_PTR)Address <= Space->HighestVa);
        }
    }
    else
    {
        Process = PsGetCurrentProcess();
        if (MI_PROCESS_OF(Process) == NULL)
            return STATUS_ACCESS_VIOLATION;

        Space = MiSpaceOfProcess(Process);
        if (Access == MiFaultExecute && Mode != KernelMode && Space->ExecuteData)
        {
            Access = MiFaultRead;
            ExecuteData = TRUE;
        }
    }

    Tracing = ReadAcquire(&EtwpKernelLoggerId) && EtwpBeginKernelEvent(&Timing);
    Watched = Process != NULL && TrapInformation != NULL && ReadPointerAcquire((PVOID *)&Process->WorkingSetWatch) != NULL;
    KeepGuard = Access == MiFaultRead && KiArchIsEntryPopFault((PKTRAP_FRAME)TrapInformation);
    for (;;)
    {
        if (KeepGuard)
            Status = MiFaultForCopy(Space, (ULONG64)(ULONG_PTR)Address, Mode != KernelMode, FALSE,
                                    (Tracing || Watched) ? &Trace : NULL);
        else
            Status = MiTraceFault(Space, (ULONG64)(ULONG_PTR)Address, Access, Mode != KernelMode,
                                  AllowExecutableWrite, (Tracing || Watched) ? &Trace : NULL);
        if (Status != STATUS_NO_MEMORY)
            break;

        if (MiPfnAvailablePages(&MiSystem.Pfn) < MiProcessManager.AvailableLow)
            Attempts = 0;
        if (!NT_SUCCESS(MiWaitForMemory(Status, &Attempts)))
            break;
    }

    if (NT_SUCCESS(Status) && ExecuteData)
        Status = MiGrantUserExecute(Space, (ULONG64)(ULONG_PTR)Address);

    if (Tracing)
    {
        NTSTATUS Kind = Status;
        if (NT_SUCCESS(Status))
        {
            if (Trace.Bytes)
            {
                EtwpHardFault(&Timing, Address, Trace.File, Trace.Offset, Trace.Bytes);
                Kind = STATUS_PAGE_FAULT_PAGING_FILE;
            }
            else if (Trace.CopyOnWrite)
                Kind = STATUS_PAGE_FAULT_COPY_ON_WRITE;
            else if (Trace.Kind == MiSoftDemandZero)
                Kind = STATUS_PAGE_FAULT_DEMAND_ZERO;
            else if (Trace.Kind == MiSoftTransition)
                Kind = STATUS_PAGE_FAULT_TRANSITION;
        }
        EtwpEndFault(&Timing, Kind, Address, TrapInformation ? (PVOID)KeGetTrapFramePc((PKTRAP_FRAME)TrapInformation) : NULL);
    }

    MI_COUNT_EVENT(MmPageFaultCount, 1);
    if (Process != NULL)
    {
        Process->Vm.Instance.PageFaultCount++;
        Process->Vm.Instance.WorkingSetSize = (ULONG)MI_ATOMIC_READ64(&Space->ResidentPages);
        Process->Vm.Instance.WorkingSetPrivateSize = (SIZE_T)MI_ATOMIC_READ64(&Space->ResidentPrivatePages);
        Process->NumberOfPrivatePages = (SIZE_T)MI_ATOMIC_READ64(&Space->PrivatePages);

        if (Process->Vm.Instance.WorkingSetSize > Process->Vm.Instance.PeakWorkingSetSize)
            Process->Vm.Instance.PeakWorkingSetSize = Process->Vm.Instance.WorkingSetSize;
    }

    if (NT_SUCCESS(Status) && Watched)
        PsWatchWorkingSet(Process, (PVOID)KeGetTrapFramePc((PKTRAP_FRAME)TrapInformation), Address, Trace.Bytes == 0);

    if (Status == STATUS_GUARD_PAGE_VIOLATION && KeepGuard)
        Status = STATUS_ACCESS_VIOLATION;

    if (Status == STATUS_GUARD_PAGE_VIOLATION && Process != NULL)
        Status = MiCheckForUserStackOverflow(Space, Address);

    if (Status == STATUS_NO_MEMORY)
        Status = STATUS_IN_PAGE_ERROR;

    if (!NT_SUCCESS(Status) && Process == NULL)
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "Kernel page fault at %p, access %u, not resolved: %08lx\n", Address, (ULONG)Access, Status);

    return Status;
}

NTSTATUS
NTAPI
MmAccessFault(
    _In_ ULONG FaultCode,
    _In_ PVOID Address,
    _In_ KPROCESSOR_MODE Mode,
    _In_ PVOID TrapInformation)
{
    return MmAccessFaultEx(FaultCode, Address, Mode, TrapInformation, FALSE);
}

BOOLEAN
NTAPI
MmIsRecursiveIoFault(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();

    return (BOOLEAN)(Thread->DisablePageFaultClustering | Thread->ForwardClusterOnly);
}

BOOLEAN
NTAPI
MmSetAddressRangeModified(
    _In_ PVOID Address,
    _In_ SIZE_T Length)
{
    return (BOOLEAN)NT_SUCCESS(MiSetRangeModified(MiSpaceForAddress(Address), (ULONG64)(ULONG_PTR)Address, Length));
}

static ULONG64 MiDbgVa;
static PMI_PTE MiDbgPte;

VOID
MiDbgInitializeMapping(VOID)
{
    ULONG64 Va = MiReserveSystemPtes(&MiSystem, 1);
    PMI_PTE Pte;

    ASSERT(MiDbgPte == NULL);
    if (Va == 0)
        return;
    Pte = MiPtLookup(&MiSystem.SystemSpace, Va, NULL);
    if (Pte == NULL)
    {
        MiReleaseSystemPtes(&MiSystem, Va, 1);
        return;
    }
    ASSERT(MiArchPteRead(Pte) == 0);
    MiDbgVa = Va;
    MiDbgPte = Pte;
}

static
NTSTATUS
MiDbgCopyVolatile(
    _In_ PVOID Source,
    _In_ ULONG64 Address,
    _Inout_ PVOID Buffer,
    _In_ ULONG Size,
    _In_ ULONG Flags)
{
    union
    {
        UCHAR Byte;
        USHORT Word;
        ULONG Long;
        ULONG64 Quad;
    } Value;

    if (Address & (Size - 1))
        return STATUS_INVALID_PARAMETER_3;

    if (Flags & MMDBG_COPY_WRITE)
        RtlCopyMemory(&Value, Buffer, Size);

    KeMemoryBarrier();
    if (Flags & MMDBG_COPY_WRITE)
    {
        switch (Size)
        {
            case 1: *(volatile UCHAR *)Source = Value.Byte; break;
            case 2: *(volatile USHORT *)Source = Value.Word; break;
            case 4: *(volatile ULONG *)Source = Value.Long; break;
            case 8: *(volatile ULONG64 *)Source = Value.Quad; break;
        }
    }
    else
    {
        switch (Size)
        {
            case 1: Value.Byte = *(volatile UCHAR *)Source; break;
            case 2: Value.Word = *(volatile USHORT *)Source; break;
            case 4: Value.Long = *(volatile ULONG *)Source; break;
            case 8: Value.Quad = *(volatile ULONG64 *)Source; break;
        }
    }
    KeMemoryBarrier();

    if (!(Flags & MMDBG_COPY_WRITE))
        RtlCopyMemory(Buffer, &Value, Size);
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiDbgCopyPhysicalUncached(
    _In_ ULONG64 Physical,
    _Inout_ PVOID Buffer,
    _In_ ULONG Size,
    _In_ ULONG Flags,
    _In_ ULONG RequestedCache)
{
    ULONG LeafFlags = (RequestedCache == MMDBG_COPY_UNCACHED) ? (MI_LEAF_DEVICE | MI_LEAF_NOCACHE) : MI_LEAF_WRITECOMBINE;
    ULONG Protection = (Flags & MMDBG_COPY_WRITE) ? MI_PROT_READWRITE : MI_PROT_READONLY;
    NTSTATUS Status;

    ASSERT(RequestedCache == MMDBG_COPY_UNCACHED || RequestedCache == MMDBG_COPY_WRITE_COMBINED);
    if (MiDbgPte == NULL)
        return STATUS_UNSUCCESSFUL;

    MiArchPteWrite(MiDbgPte, MiArchPteMakeLeaf(Physical >> PAGE_SHIFT, Protection, LeafFlags));
    MiArchTlbInvalidate(MiDbgVa, 1, FALSE);
    Status = MiDbgCopyVolatile((PUCHAR)(ULONG_PTR)MiDbgVa + (Physical & (PAGE_SIZE - 1)), Physical, Buffer, Size, Flags);
    MiArchPteWrite(MiDbgPte, 0);
    MiArchTlbInvalidate(MiDbgVa, 1, FALSE);
    return Status;
}

#ifdef KDBG
BOOLEAN
MmDbgTranslateUserAddress(
    _In_ PEPROCESS Process,
    _In_ ULONG_PTR Address,
    _Out_ PULONG64 Physical,
    _In_ BOOLEAN Pin)
{
    PMI_PFN_DATABASE Db = &MiSystem.Pfn;
    PMI_PFN Entry;
    ULONG64 Root, Frame;
    MI_PTE Leaf;
    BOOLEAN Taken = FALSE;

    ASSERT(Physical != NULL);
    if (!Process || Address > (ULONG_PTR)MmHighestUserAddress || !MI_PROCESS_OF(Process))
        return FALSE;

    Root = MiSpaceOfProcess(Process)->RootFrame;
    if (!Root || !MiPtTranslateRoot(MiArchDescribe(), Root, Address, Physical, &Leaf))
        return FALSE;
    if (!Pin)
        return TRUE;

    Frame = *Physical >> PAGE_SHIFT;
    if (!MiPfnTracked(Db, Frame) || (MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK))
        return FALSE;

    Entry = &Db->Pfn[Frame];
    /* A stopped processor may hold the PFN lock. */
    if (MI_ATOMIC_OR8(&Entry->Flags, MI_PFN_FLAG_LOCK) & MI_PFN_FLAG_LOCK)
        return FALSE;

    if (Entry->State == MiPageActive && Entry->ShareCount > 0 &&
        Entry->ReferenceCount && Entry->ReferenceCount < MAXUSHORT - 1 &&
        !(MI_PFN_FLAGS(Entry) & (MI_PFN_FLAG_PAGE_TABLE | MI_PFN_FLAG_DELETED)))
    {
        MiPfnReferenceLocked(Db, (ULONG)Frame);
        Taken = TRUE;
    }
    MiPfnUnlockAtDispatch(Db, (ULONG)Frame);
    return Taken;
}

VOID
MmDbgReleasePage(
    _In_ ULONG Frame)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(MiPfnTracked(&MiSystem.Pfn, Frame));
    MiPfnDereference(&MiSystem.Pfn, Frame);
}
#endif

/* A user address of another process is translated through that process's own tables and read through the alias */
NTSTATUS
NTAPI
MmDbgCopyProcessMemory(
    _In_opt_ PEPROCESS Process,
    _In_ ULONG64 Address,
    _In_ PVOID Buffer,
    _In_ ULONG Size,
    _In_ ULONG Flags)
{
    const MI_ARCH_DESCRIPTOR *Arch = MiArchDescribe();
    PVOID Source = NULL;
    ULONG64 Physical, AliasPhysical, AliasAddress, RootFrame;
    BOOLEAN Foreign = FALSE;
    MI_PTE Leaf;
    ULONG CacheFlags = 0;
    ULONG RequestedCache = Flags & (MMDBG_COPY_CACHED | MMDBG_COPY_UNCACHED |
                                     MMDBG_COPY_WRITE_COMBINED);

    if (Size != 1 && Size != 2 && Size != 4 && Size != 8)
        return STATUS_INVALID_PARAMETER_3;

    if ((Address & (PAGE_SIZE - 1)) + Size > PAGE_SIZE)
        return STATUS_INVALID_PARAMETER_3;

    if (RequestedCache && (RequestedCache & (RequestedCache - 1)))
        return STATUS_INVALID_PARAMETER_4;

    if (Flags & MMDBG_COPY_PHYSICAL)
    {
        Physical = Address;
        if (RequestedCache == MMDBG_COPY_UNCACHED || RequestedCache == MMDBG_COPY_WRITE_COMBINED)
            return MiDbgCopyPhysicalUncached(Physical, Buffer, Size, Flags, RequestedCache);
    }
    else
    {
        if (Arch->VirtualAddressBits < sizeof(ULONG_PTR) * 8 &&
            ((Address + (1ULL << (Arch->VirtualAddressBits - 1))) >> Arch->VirtualAddressBits))
            return STATUS_UNSUCCESSFUL;

        RootFrame = MiArchDebugRootFrame(Address);
        if (Process != NULL && Address <= (ULONG64)(ULONG_PTR)MmHighestUserAddress)
        {
            if (MI_PROCESS_OF(Process) == NULL || MiSpaceOfProcess(Process)->RootFrame == 0)
                return STATUS_UNSUCCESSFUL;
            RootFrame = MiSpaceOfProcess(Process)->RootFrame;
            Foreign = TRUE;
        }
        else if (Process != NULL && MmIsSessionAddress((PVOID)(ULONG_PTR)Address))
        {
            RootFrame = MiDbgSessionRootFrame(Process);
            if (RootFrame == 0)
                return STATUS_UNSUCCESSFUL;
            Foreign = TRUE;
        }

        if (!MiPtTranslateRoot(Arch, RootFrame, Address, &Physical, &Leaf))
            return STATUS_UNSUCCESSFUL;

        CacheFlags = MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK;
        if (CacheFlags != 0 && !Foreign)
        {
            Source = (PVOID)(ULONG_PTR)Address;
        }
    }

    if (Source == NULL)
    {
        Source = MiArchDebugMapFrame(Physical >> PAGE_SHIFT);
        if (Source == NULL)
            return STATUS_UNSUCCESSFUL;

        Source = (PUCHAR)Source + (Physical & (PAGE_SIZE - 1));
        AliasAddress = (ULONG64)(ULONG_PTR)Source;
        if (!MiPtTranslateRoot(Arch, MiArchDebugRootFrame(AliasAddress),
                               AliasAddress, &AliasPhysical, &Leaf) ||
            AliasPhysical != Physical)
            return STATUS_UNSUCCESSFUL;

        if (!(Flags & MMDBG_COPY_PHYSICAL) &&
            (MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) != CacheFlags)
            return STATUS_UNSUCCESSFUL;
        CacheFlags = MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK;
    }

    if ((Flags & MMDBG_COPY_WRITE) && !MiArchPteIsHardwareWritable(Leaf))
        return STATUS_UNSUCCESSFUL;

    if ((RequestedCache == MMDBG_COPY_CACHED && CacheFlags != 0) ||
        (RequestedCache == MMDBG_COPY_UNCACHED &&
         !(CacheFlags & (MI_LEAF_NOCACHE | MI_LEAF_DEVICE))) ||
        (RequestedCache == MMDBG_COPY_WRITE_COMBINED && CacheFlags != MI_LEAF_WRITECOMBINE))
        return STATUS_UNSUCCESSFUL;

    if (CacheFlags != 0)
        return MiDbgCopyVolatile(Source, Address, Buffer, Size, Flags);

    if (Flags & MMDBG_COPY_WRITE)
        RtlCopyMemory(Source, Buffer, Size);
    else
        RtlCopyMemory(Buffer, Source, Size);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmDbgCopyMemory(
    _In_ ULONG64 Address,
    _In_ PVOID Buffer,
    _In_ ULONG Size,
    _In_ ULONG Flags)
{
    return MmDbgCopyProcessMemory(NULL, Address, Buffer, Size, Flags);
}

NTSTATUS
NTAPI
MmCopyMemory(
    _Out_ PVOID TargetAddress,
    _In_ MM_COPY_ADDRESS SourceAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Flags,
    _Out_ PSIZE_T NumberOfBytesTransferred)
{
    ULONG64 Source;
    ULONG64 Limit;
    ULONG64 Page;
    ULONG64 Physical;
    SIZE_T Done = 0;

    *NumberOfBytesTransferred = 0;

    if (Flags != MM_COPY_MEMORY_PHYSICAL && Flags != MM_COPY_MEMORY_VIRTUAL)
        return STATUS_INVALID_PARAMETER_4;

    if (Flags == MM_COPY_MEMORY_PHYSICAL)
    {
        Source = (ULONG64)SourceAddress.PhysicalAddress.QuadPart;
        Limit = MAXULONG64;
    }
    else
    {
        Source = (ULONG_PTR)SourceAddress.VirtualAddress;
        Limit = MAXULONG_PTR;
    }

    if (NumberOfBytes == 0 || NumberOfBytes - 1 > Limit - Source)
        return STATUS_CONFLICTING_ADDRESSES;

    if (Flags == MM_COPY_MEMORY_VIRTUAL)
    {
        for (Page = Source & ~(ULONG64)(PAGE_SIZE - 1); ; Page += PAGE_SIZE)
        {
            if (!MiTranslateCurrentAddress(Page, &Physical, NULL) || !MiFrameIsRam(Physical >> PAGE_SHIFT))
                return STATUS_PARTIAL_COPY;
            if (Page == ((Source + NumberOfBytes - 1) & ~(ULONG64)(PAGE_SIZE - 1)))
                break;
        }
    }

    while (Done < NumberOfBytes)
    {
        SIZE_T Chunk;
        PVOID Mapping;
        BOOLEAN Tracked;

        if (Flags == MM_COPY_MEMORY_PHYSICAL)
            Physical = Source + Done;
        else if (!MiTranslateCurrentAddress(Source + Done, &Physical, NULL))
            break;

        if (!MiFrameIsRam(Physical >> PAGE_SHIFT))
            break;

        Chunk = PAGE_SIZE - (SIZE_T)(Physical & (PAGE_SIZE - 1));
        if (Chunk > NumberOfBytes - Done)
            Chunk = NumberOfBytes - Done;

        Tracked = MiPfnTracked(&MiSystem.Pfn, Physical >> PAGE_SHIFT);
        Mapping = Tracked ? MiPfnMapFrame(&MiSystem.Pfn, (ULONG)(Physical >> PAGE_SHIFT))
                          : MiArchMapFrame(Physical >> PAGE_SHIFT);
        if (Mapping == NULL)
            break;
        RtlCopyMemory((PUCHAR)TargetAddress + Done,
                      (PUCHAR)Mapping + (Physical & (PAGE_SIZE - 1)), Chunk);
        if (Tracked)
            MiPfnUnmapFrame(&MiSystem.Pfn, Mapping);
        else
            MiArchUnmapFrame(Mapping);
        Done += Chunk;
    }

    *NumberOfBytesTransferred = Done;
    if (Done == NumberOfBytes)
        return STATUS_SUCCESS;
    return (Flags == MM_COPY_MEMORY_PHYSICAL) ? STATUS_INVALID_ADDRESS : STATUS_PARTIAL_COPY;
}

NTSTATUS
NTAPI
MmMapUserAddressesToPage(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ PVOID PageAddress)
{
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    UNREFERENCED_PARAMETER(PageAddress);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
MmPrefetchVirtualAddresses(
    _In_ PPREFETCH_VIRTUAL_ADDRESS_LIST ParameterBlock)
{
    UNREFERENCED_PARAMETER(ParameterBlock);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmPrefetchPages(
    _In_ ULONG NumberOfLists,
    _In_ PREAD_LIST *ReadLists)
{
    ULONG i, j;

    for (i = 0; i < NumberOfLists; i++)
    {
        PREAD_LIST List = ReadLists[i];
        PMI_CONTROL_AREA Control;

        if (List->IsImage || List->FileObject->SectionObjectPointer == NULL)
            continue;

        Control = MiReferenceDataControlArea(List->FileObject->SectionObjectPointer);
        if (Control == NULL)
            continue;

        for (j = 0; j < List->NumberOfEntries; j++)
            MiSegmentMakeResident(Control->Segment, (ULONG64)List->List[j].Alignment & ~((ULONG64)PAGE_SIZE - 1),
                                  PAGE_SIZE);

        MiDereferenceControlArea(Control);
    }

    return STATUS_SUCCESS;
}

static EX_PUSH_LOCK MiRotateLock;

static
NTSTATUS
MiRotateCopy(
    _In_ PMDL Destination,
    _In_ PMDL Source,
    _In_ SIZE_T Bytes,
    _In_opt_ PMM_ROTATE_COPY_CALLBACK_FUNCTION CopyFunction,
    _In_opt_ PVOID Context)
{
    PVOID To, From;

    if (CopyFunction != NULL)
        return CopyFunction(Destination, Source, Context);

    To = MmMapLockedPagesSpecifyCache(Destination, KernelMode, MmCached, NULL, FALSE, NormalPagePriority);
    if (To == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    From = MmMapLockedPagesSpecifyCache(Source, KernelMode, MmCached, NULL, FALSE, NormalPagePriority);
    if (From == NULL)
    {
        MmUnmapLockedPages(To, Destination);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(To, From, Bytes);
    MmUnmapLockedPages(From, Source);
    MmUnmapLockedPages(To, Destination);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmRotatePhysicalView(
    _In_ PVOID VirtualAddress,
    _Inout_ PSIZE_T NumberOfBytes,
    _In_opt_ PMDLX NewMdl,
    _In_ MM_ROTATE_DIRECTION Direction,
    _In_ PMM_ROTATE_COPY_CALLBACK_FUNCTION CopyFunction,
    _In_opt_ PVOID Context)
{
    ULONG64 Va = (ULONG64)(ULONG_PTR)VirtualAddress;
    PMI_FRAME_NUMBER Mapped = NULL, Regular;
    PMDL Source = NULL, Destination = NULL;
    SIZE_T Bytes = *NumberOfBytes;
    const MI_FRAME_NUMBER *Target = NULL;
    BOOLEAN ToFrameBuffer, Copy;
    PMI_ADDRESS_SPACE Space;
    ULONG LeafFlags = 0;
    NTSTATUS Status;
    ULONG64 Pages;

    *NumberOfBytes = 0;

    if (Va & (PAGE_SIZE - 1))
        return STATUS_INVALID_PARAMETER_1;

    if (Bytes == 0 || (Bytes & (PAGE_SIZE - 1)))
        return STATUS_INVALID_PARAMETER_2;

    if ((LONG)Direction >= (LONG)MmMaximumRotateDirection)
        return STATUS_INVALID_PARAMETER_3;

    if (MI_IS_SYSTEM_VA(VirtualAddress) || MI_PROCESS_OF(PsGetCurrentProcess()) == NULL)
        return STATUS_ACCESS_VIOLATION;

    Space = MiSpaceOfProcess(PsGetCurrentProcess());
    Pages = Bytes >> PAGE_SHIFT;
    Mapped = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)Pages * 2 * sizeof(*Mapped), 'oRmM');
    if (Mapped == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Regular = Mapped + Pages;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&MiRotateLock);

    Status = MiRotateQuery(Space, Va, Bytes, Mapped, Regular);
    if (NT_SUCCESS(Status) && (LONG)Direction < 0)
        Status = STATUS_INVALID_PARAMETER_3;

    ToFrameBuffer = (BOOLEAN)(Direction == MmToFrameBuffer || Direction == MmToFrameBufferNoCopy);
    Copy = (BOOLEAN)(Direction == MmToFrameBuffer || Direction == MmToRegularMemory);

    if (NT_SUCCESS(Status) && ToFrameBuffer)
    {
        if (NewMdl == NULL || MmGetMdlByteOffset(NewMdl) != 0 || MmGetMdlByteCount(NewMdl) < Bytes)
        {
            Status = STATUS_INVALID_PARAMETER_3;
        }
        else
        {
            Target = (const MI_FRAME_NUMBER *)MmGetMdlPfnArray(NewMdl);
            LeafFlags = MiFrameIsRam(Target[0]) ? 0 : MI_LEAF_WRITECOMBINE;
        }
    }

    if (NT_SUCCESS(Status) && Copy)
    {
        Source = IoAllocateMdl(NULL, (ULONG)Bytes, FALSE, FALSE, NULL);
        Destination = ToFrameBuffer ? NewMdl : IoAllocateMdl(NULL, (ULONG)Bytes, FALSE, FALSE, NULL);

        if (Source == NULL || Destination == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlCopyMemory(MmGetMdlPfnArray(Source), Mapped, (SIZE_T)Pages * sizeof(*Mapped));
            Source->MdlFlags |= MDL_PAGES_LOCKED;

            if (!ToFrameBuffer)
            {
                RtlCopyMemory(MmGetMdlPfnArray(Destination), Regular, (SIZE_T)Pages * sizeof(*Regular));
                Destination->MdlFlags |= MDL_PAGES_LOCKED;
            }

            Status = MiRotateCopy(Destination, Source, Bytes, CopyFunction, Context);
        }
    }

    if (NT_SUCCESS(Status))
        Status = MiRotateApply(Space, Va, Bytes, Target, LeafFlags);

    ExReleasePushLockExclusive(&MiRotateLock);
    KeLeaveCriticalRegion();

    if (Source != NULL)
        IoFreeMdl(Source);

    if (Destination != NULL && Destination != NewMdl)
        IoFreeMdl(Destination);

    ExFreePoolWithTag(Mapped, 'oRmM');

    if (NT_SUCCESS(Status))
        *NumberOfBytes = Bytes;

    return Status;
}

ULONG
NTAPI
MmDoesFileHaveUserWritableReferences(
    _In_ PSECTION_OBJECT_POINTERS SectionPointer)
{
    PMI_CONTROL_AREA Control = MiReferenceDataControlArea(SectionPointer);
    ULONG Count;

    if (Control == NULL)
        return 0;

    Count = (ULONG)MI_ATOMIC_READ32(&Control->Segment->WritableUserViews);
    MiDereferenceControlArea(Control);
    return Count;
}

MM_SYSTEMSIZE
NTAPI
MmQuerySystemSize(VOID)
{
    if (MmNumberOfPhysicalPages < ((128 * _1MB) >> PAGE_SHIFT))
        return MmSmallSystem;

    if (MmNumberOfPhysicalPages < ((512 * _1MB) >> PAGE_SHIFT))
        return MmMediumSystem;

    return MmLargeSystem;
}

NTSTATUS
NTAPI
MmCreateMirror(VOID)
{
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
MmSetBankedSection(
    _In_ HANDLE ProcessHandle,
    _In_ PVOID VirtualAddress,
    _In_ ULONG BankLength,
    _In_ BOOLEAN ReadWriteBank,
    _In_ PVOID BankRoutine,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(ProcessHandle);
    UNREFERENCED_PARAMETER(VirtualAddress);
    UNREFERENCED_PARAMETER(BankLength);
    UNREFERENCED_PARAMETER(ReadWriteBank);
    UNREFERENCED_PARAMETER(BankRoutine);
    UNREFERENCED_PARAMETER(Context);
    return STATUS_NOT_IMPLEMENTED;
}
