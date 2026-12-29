/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * PURPOSE:     Extend a user stack after NVS consumes a guard page
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

static inline NTSTATUS
MiGrowUserStack(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Address,
    _In_ ULONG64 StackBase,
    _In_ ULONG64 StackLimit,
    _In_ ULONG64 DeallocationStack,
    _In_ ULONG64 Guaranteed,
    _In_ ULONG64 GuardSize,
    _Out_ PULONG64 NewLimit)
{
    ULONG64 Page = Address & ~((ULONG64)PAGE_SIZE - 1);
    ULONG64 OverflowReserve, Next, Size;
    NTSTATUS Status;

    MI_ASSERT(Space != NULL);
    MI_ASSERT(!Space->IsSystem);
    MI_ASSERT(NewLimit != NULL);
    MI_ASSERT(GuardSize >= PAGE_SIZE);
    MI_ASSERT(!(GuardSize & (PAGE_SIZE - 1)));
    MI_ASSERT(!(Guaranteed & (PAGE_SIZE - 1)));
    *NewLimit = 0;
    if (Address >= StackBase || Page < DeallocationStack)
        return STATUS_GUARD_PAGE_VIOLATION;

    OverflowReserve = GuardSize > 2ULL * PAGE_SIZE ? GuardSize : 2ULL * PAGE_SIZE;
    if (Guaranteed != 0 && Guaranteed < StackBase - DeallocationStack)
    {
        if (GuardSize < Guaranteed + PAGE_SIZE)
            GuardSize = Guaranteed + PAGE_SIZE;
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

        Status = MiAllocateVirtualMemory(Space,
                                         &Next,
                                         &Size,
                                         MI_MEM_COMMIT,
                                         MI_PROT_READWRITE);
        if (NT_SUCCESS(Status))
            *NewLimit = Next;
        return STATUS_STACK_OVERFLOW;
    }

    Next = Page - GuardSize;
    Size = GuardSize;
    Status = MiAllocateVirtualMemory(Space,
                                     &Next,
                                     &Size,
                                     MI_MEM_COMMIT,
                                     MI_PROT_READWRITE | MI_PROT_GUARD);
    if (!NT_SUCCESS(Status))
        return STATUS_STACK_OVERFLOW;

    if (GuardSize > PAGE_SIZE && Page + PAGE_SIZE < StackLimit)
    {
        ULONG64 CommitBase = Page + PAGE_SIZE;
        ULONG64 CommitSize = StackLimit - CommitBase;
        ULONG Old;

        if (CommitSize > GuardSize - PAGE_SIZE)
            CommitSize = GuardSize - PAGE_SIZE;
        Status = MiProtectVirtualMemory(Space,
                                        &CommitBase,
                                        &CommitSize,
                                        MI_PROT_READWRITE,
                                        &Old);
        if (!NT_SUCCESS(Status))
            return STATUS_STACK_OVERFLOW;
    }

    *NewLimit = Page;
    return STATUS_SUCCESS;
}
