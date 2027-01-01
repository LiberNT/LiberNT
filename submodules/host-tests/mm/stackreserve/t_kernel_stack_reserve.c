/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A kernel stack grows inside the reservation its thread really has, on every architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntprocess.c"
#include <hostrt.h>

#define STACK_TOP 0x20000000

MI_SYSTEM MiSystem;
static ULONG Calls, Reserve;
static ULONG64 Limit;

NTSTATUS MiGrowKernelStack(PMI_SYSTEM System, ULONG64 StackTop, ULONG ReservePages, ULONG64 NewLimit)
{
    HOST_CHECK(System == &MiSystem && StackTop == STACK_TOP);
    Calls++;
    Reserve = ReservePages;
    Limit = NewLimit;
    return NewLimit < StackTop - (ULONG64)ReservePages * PAGE_SIZE ? STATUS_STACK_OVERFLOW : STATUS_SUCCESS;
}

/* A stack committed to the size of a normal one, one page left of it, that needs more than a normal one has */
static VOID Grow(BOOLEAN Large, BOOLEAN Callout, NTSTATUS Expected)
{
    ULONG_PTR Committed = STACK_TOP - KERNEL_STACK_SIZE;
    PKTHREAD Thread = KeGetCurrentThread();
    PVOID StackPointer = (PVOID)(Committed + PAGE_SIZE);
    NTSTATUS Status;

    Thread->StackBase = (PVOID)STACK_TOP;
    Thread->StackLimit = Committed;
    Thread->LargeStack = Large;
    Thread->CalloutActive = Callout;
    Calls = 0;

    /* What is committed already needs nothing */
    HOST_CHECK(MmGrowKernelStackEx(StackPointer, PAGE_SIZE) == STATUS_SUCCESS && Calls == 0);
    Status = MmGrowKernelStackEx(StackPointer, 2 * PAGE_SIZE);
    HOST_CHECK_MSG(Status == Expected && Calls == 1, "large %u callout %u: status %x", Large, Callout, Status);
    HOST_CHECK_MSG(Reserve == (Expected ? KERNEL_STACK_SIZE : KERNEL_LARGE_STACK_SIZE) >> PAGE_SHIFT,
                   "large %u callout %u: %u pages reserved", Large, Callout, Reserve);
    HOST_CHECK(Limit == Committed - PAGE_SIZE);
    HOST_CHECK((ULONG_PTR)Thread->StackLimit == Committed - (Expected ? 0 : PAGE_SIZE));
}

int main(void)
{
    Grow(FALSE, FALSE, STATUS_STACK_OVERFLOW);
    Grow(TRUE, FALSE, STATUS_SUCCESS);
    Grow(FALSE, TRUE, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
