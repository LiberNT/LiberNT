/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create and free the stack of a thread or fiber
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define RTLP_STACK_RESERVE_UNIT 0x100000

VOID
NTAPI
RtlFreeUserStack(
    _In_ PVOID AllocationBase)
{
    SIZE_T Size = 0;

    NtFreeVirtualMemory(NtCurrentProcess(), &AllocationBase, &Size, MEM_RELEASE);
}

NTSTATUS
NTAPI
RtlCreateUserStack(
    _In_opt_ SIZE_T CommittedStackSize,
    _In_opt_ SIZE_T MaximumStackSize,
    _In_opt_ ULONG_PTR ZeroBits,
    _In_ SIZE_T CommitAlignment,
    _In_ SIZE_T ReserveAlignment,
    _Out_ PINITIAL_TEB InitialTeb)
{
    PROCESS_STACK_ALLOCATION_INFORMATION Allocation;
    SIZE_T Reserve = MaximumStackSize;
    SIZE_T Commit = CommittedStackSize;
    PIMAGE_NT_HEADERS Headers;
    PVOID GuardBase;
    SIZE_T Guard;
    NTSTATUS Status;

    if (CommitAlignment == 0 || ReserveAlignment == 0 || CommitAlignment > ReserveAlignment)
        return STATUS_INVALID_PARAMETER;

    if (Reserve == 0 || Commit == 0)
    {
        Headers = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
        if (Headers == NULL)
            return STATUS_INVALID_IMAGE_FORMAT;

        if (Reserve == 0)
            Reserve = Headers->OptionalHeader.SizeOfStackReserve;
        if (Commit == 0)
            Commit = Headers->OptionalHeader.SizeOfStackCommit;
    }

    if (Commit >= Reserve)
        Reserve = ALIGN_UP_BY(Commit, RTLP_STACK_RESERVE_UNIT);

    Commit = ALIGN_UP_BY(Commit, CommitAlignment);
    Reserve = ALIGN_UP_BY(Reserve, ReserveAlignment);

    Allocation.ReserveSize = Reserve;
    Allocation.ZeroBits = ZeroBits;
    Allocation.StackBase = NULL;
    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessThreadStackAllocation, &Allocation, sizeof(Allocation));
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Allocation.StackBase != NULL);

    InitialTeb->PreviousStackBase = NULL;
    InitialTeb->PreviousStackLimit = NULL;
    InitialTeb->AllocatedStackBase = Allocation.StackBase;
    InitialTeb->StackBase = (PUCHAR)Allocation.StackBase + Reserve;

    /* The guard takes three units, and a stack without room for it is left without one */
    Guard = 3 * CommitAlignment;
    if (Reserve - Commit < Guard)
        Guard = 0;

    GuardBase = (PUCHAR)InitialTeb->StackBase - Commit;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &GuardBase, 0, &Commit, MEM_COMMIT, PAGE_READWRITE);
    if (NT_SUCCESS(Status))
    {
        InitialTeb->StackLimit = GuardBase;

        if (Guard > (SIZE_T)((PUCHAR)GuardBase - (PUCHAR)Allocation.StackBase))
        {
            Status = STATUS_CONFLICTING_ADDRESSES;
        }
        else if (Guard != 0)
        {
            GuardBase = (PUCHAR)GuardBase - Guard;
            Status = NtAllocateVirtualMemory(NtCurrentProcess(), &GuardBase, 0, &Guard, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
        }
    }

    if (!NT_SUCCESS(Status))
        RtlFreeUserStack(Allocation.StackBase);

    return Status;
}
