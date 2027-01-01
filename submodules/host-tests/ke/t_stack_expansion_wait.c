/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stack expansion told not to wait never waits for memory to allocate its stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/kernmain.c"
#include "ntos/mm/nt/ntprocess.c"
#include <hostrt.h>
#include <ucontext.h>

MI_SYSTEM MiSystem;
static KTHREAD Thread;
static ULONG Shortage, Creates, Waits, Callouts;
static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR NewStack[KERNEL_LARGE_STACK_SIZE];

NTSTATUS MiCreateKernelStack(PMI_SYSTEM System, ULONG Reserve, ULONG Commit, PULONG64 Top)
{
    HOST_CHECK(System == &MiSystem);
    HOST_CHECK(Reserve == KERNEL_LARGE_STACK_SIZE >> PAGE_SHIFT);
    HOST_CHECK(Commit == KERNEL_LARGE_STACK_COMMIT >> PAGE_SHIFT);
    Creates++;
    *Top = 0;
    if (Shortage > 0)
    {
        Shortage--;
        return STATUS_NO_MEMORY;
    }
    *Top = (ULONG64)(ULONG_PTR)(NewStack + sizeof(NewStack));
    return STATUS_SUCCESS;
}

NTSTATUS MiGrowKernelStack(PMI_SYSTEM System, ULONG64 Top, ULONG Reserve, ULONG64 NewLimit)
{
    HOST_CHECK(Top == (ULONG64)(ULONG_PTR)(NewStack + sizeof(NewStack)));
    HOST_CHECK(NewLimit >= (ULONG64)(ULONG_PTR)NewStack);
    return STATUS_SUCCESS;
}

/* The memory manager's wait: it waits for the balance set manager below DISPATCH_LEVEL and gives up after 64 attempts */
NTSTATUS MiWaitForMemory(NTSTATUS Status, PULONG Attempts)
{
    if (Status != STATUS_NO_MEMORY)
        return STATUS_SUCCESS;
    if (++*Attempts > 64 || KeGetCurrentIrql() > APC_LEVEL)
        return STATUS_NO_MEMORY;
    Waits++;
    return STATUS_SUCCESS;
}

/* The switch to the new stack, which the processor's assembly does */
static PVOID SwitchContext;
static VOID OnNewStack(VOID) { KiRunStackCallout(SwitchContext); }
VOID NTAPI KiCallOnKernelStack(PVOID Context, PVOID StackTop)
{
    ucontext_t Old, New;

    HOST_CHECK(StackTop == (PKSTACK_CONTROL)(NewStack + sizeof(NewStack)) - 1);
    HOST_CHECK(Thread.StackBase == NewStack + sizeof(NewStack));
    getcontext(&New);
    New.uc_stack.ss_sp = NewStack;
    New.uc_stack.ss_size = (PUCHAR)StackTop - NewStack;
    New.uc_link = &Old;
    SwitchContext = Context;
    makecontext(&New, OnNewStack, 0);
    swapcontext(&Old, &New);
}

static VOID NTAPI Callout(PVOID Parameter)
{
    UCHAR Here;

    HOST_CHECK(Parameter == &Thread && &Here >= NewStack && &Here < NewStack + sizeof(NewStack));
    Callouts++;
}

static NTSTATUS
Expand(KIRQL Level, BOOLEAN Wait, ULONG Failures)
{
    UCHAR Here;
    NTSTATUS Status;

    HostIrql = Level;
    Shortage = Failures;
    Creates = Waits = Callouts = 0;
    MiStackCacheCount[0] = MiStackCacheCount[1] = 0;
    Thread.StackBase = &Here + 0x100;
    Thread.StackLimit = (ULONG_PTR)&Here - 0x800;
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, MAXIMUM_EXPANSION_SIZE, Wait, NULL);
    HOST_CHECK(KeGetCurrentIrql() == Level);
    HOST_CHECK(Thread.StackBase == &Here + 0x100);
    return Status;
}

int
main(void)
{
    KI_CALLOUT_STACK Context = { .Signature = KI_CALLOUT_STACK_SIGNATURE, .Single = TRUE };
    NTSTATUS Status;

    KeGetCurrentPrcb()->CurrentThread = &Thread;
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, MAXIMUM_EXPANSION_SIZE + 1, TRUE, &Context);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER_3);
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, 0, TRUE, &Context);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER_5);
    HOST_CHECK(Callouts == 0 && Creates == 0 && Waits == 0);

    /* A stack that is there at once is used whether the caller may wait or not */
    Status = Expand(PASSIVE_LEVEL, FALSE, 0);
    HOST_CHECK(Status == STATUS_SUCCESS && Callouts == 1 && Creates == 1 && Waits == 0);

    /* A caller that may wait rides out a shortage */
    Status = Expand(PASSIVE_LEVEL, TRUE, 3);
    HOST_CHECK(Status == STATUS_SUCCESS && Callouts == 1 && Creates == 4 && Waits == 3);
    Status = Expand(APC_LEVEL, TRUE, 1000);
    HOST_CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Waits == 64);

    /* One that may not wait fails on the first shortage, at every IRQL it may call from */
    Status = Expand(PASSIVE_LEVEL, FALSE, 1);
    HOST_CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Creates == 1 && Waits == 0);
    Status = Expand(APC_LEVEL, FALSE, 1000);
    HOST_CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Creates == 1 && Waits == 0);
    Status = Expand(DISPATCH_LEVEL, FALSE, 1000);
    HOST_CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Waits == 0);

    return HOST_CHECK_DONE();
}
