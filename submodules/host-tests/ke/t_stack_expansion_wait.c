/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stack expansion told not to wait never waits for memory to allocate its stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NTAPI
#define FASTCALL
#define _In_
#define _In_opt_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define PAGE_SIZE 0x1000
#define PAGE_SHIFT 12
#define KERNEL_STACK_SIZE 0x6000
#define KERNEL_LARGE_STACK_SIZE 0x12000
#define KERNEL_LARGE_STACK_COMMIT KERNEL_STACK_SIZE
#define MAXIMUM_EXPANSION_SIZE (KERNEL_LARGE_STACK_SIZE - (PAGE_SIZE / 2))
#define KSTACK_ACTUAL_LIMIT_EXPANDED 1
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INVALID_PARAMETER_3 ((NTSTATUS)0xC00000F1)
#define STATUS_INVALID_PARAMETER_4 ((NTSTATUS)0xC00000F2)
#define STATUS_INVALID_PARAMETER_5 ((NTSTATUS)0xC00000F3)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define CHECK(x) do { if (!(x)) { printf("%d: %s failed\n", __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define ASSERT_IRQL_LESS_OR_EQUAL(x) CHECK(Irql <= (x))
#define RtlZeroMemory(d, n) memset((d), 0, (n))
typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN, UCHAR, KIRQL, *PKIRQL;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64;
typedef int32_t NTSTATUS;
typedef uintptr_t ULONG_PTR, SIZE_T, KSPIN_LOCK;
typedef VOID (NTAPI *PEXPAND_STACK_CALLOUT)(PVOID Parameter);
typedef struct {
    PVOID StackBase;
    ULONG_PTR StackLimit;
    PVOID InitialStack;
    BOOLEAN CalloutActive;
    ULONG IdealProcessor;
} KTHREAD, *PKTHREAD;
typedef struct {
    ULONG_PTR StackBase;
    ULONG_PTR ActualLimit;
    struct { ULONG_PTR StackBase, StackLimit, InitialStack; } Previous;
} KSTACK_CONTROL, *PKSTACK_CONTROL;
typedef struct { int Unused; } MI_SYSTEM;

static KIRQL Irql;
static KTHREAD Thread;
static MI_SYSTEM MiSystem;
static ULONG_PTR MmLargeStackSize = KERNEL_LARGE_STACK_SIZE;
static int Shortage, Creates, Waits, Callouts;
static unsigned char NewStack[KERNEL_LARGE_STACK_SIZE] __attribute__((aligned(PAGE_SIZE)));

static void KiCallOnKernelStack(PVOID Context, PVOID StackTop);
static PKTHREAD KeGetCurrentThread(void) { return &Thread; }
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, PKIRQL OldIrql) { (void)Lock; *OldIrql = Irql; if (Irql < DISPATCH_LEVEL) Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql) { (void)Lock; Irql = OldIrql; }
static BOOLEAN KeDisableInterrupts(void) { return TRUE; }
static void KeRestoreInterrupts(BOOLEAN Enabled) { (void)Enabled; }
static NTSTATUS MmGrowKernelStackEx(PVOID StackPointer, ULONG Size) { (void)StackPointer; (void)Size; return STATUS_SUCCESS; }

static NTSTATUS
MiCreateKernelStack(MI_SYSTEM *System, ULONG Reserve, ULONG Commit, ULONG64 *Top)
{
    CHECK(System == &MiSystem);
    CHECK(Reserve == KERNEL_LARGE_STACK_SIZE >> PAGE_SHIFT);
    CHECK(Commit == KERNEL_LARGE_STACK_COMMIT >> PAGE_SHIFT);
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

static void
MiDeleteKernelStack(MI_SYSTEM *System, ULONG64 Top, ULONG Reserve)
{
    (void)System; (void)Top; (void)Reserve;
}

/* The NVS memory wait: it waits for the balance set manager below DISPATCH_LEVEL and gives up after 64 attempts */
static NTSTATUS
MiWaitForMemory(NTSTATUS Status, PULONG Attempts)
{
    if (Status != STATUS_NO_MEMORY)
        return STATUS_SUCCESS;
    if (++*Attempts > 64 || Irql > APC_LEVEL)
        return STATUS_NO_MEMORY;
    Waits++;
    return STATUS_SUCCESS;
}

#include "stack_expansion_wait_mm.h"
#include "stack_expansion_wait_ke.h"

static void
KiCallOnKernelStack(PVOID Context, PVOID StackTop)
{
    PKI_STACK_CALLOUT Request = Context;
    CHECK(StackTop == (PVOID)((PKSTACK_CONTROL)(NewStack + sizeof(NewStack)) - 1));
    CHECK(Thread.StackBase == NewStack + sizeof(NewStack));
    Request->Status = STATUS_SUCCESS;
    Request->Callout(Request->Parameter);
}

static VOID NTAPI Callout(PVOID Parameter) { CHECK(Parameter == &Thread); Callouts++; }

static NTSTATUS
Expand(KIRQL Level, BOOLEAN Wait, int Failures)
{
    unsigned char Here;
    NTSTATUS Status;

    Irql = Level;
    Shortage = Failures;
    Creates = Waits = Callouts = 0;
    MiStackCacheCount[0] = MiStackCacheCount[1] = 0;
    Thread.StackBase = &Here + 0x100;
    Thread.StackLimit = (ULONG_PTR)&Here - 0x800;
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, MAXIMUM_EXPANSION_SIZE, Wait, NULL);
    CHECK(Irql == Level);
    CHECK(Thread.StackBase == &Here + 0x100);
    return Status;
}

int
main(void)
{
    KI_CALLOUT_STACK Context = { .Signature = KI_CALLOUT_STACK_SIGNATURE, .Single = TRUE };
    NTSTATUS Status;

    Irql = PASSIVE_LEVEL;
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, MAXIMUM_EXPANSION_SIZE + 1, TRUE, &Context);
    CHECK(Status == STATUS_INVALID_PARAMETER_3);
    Status = KeExpandKernelStackAndCalloutEx(Callout, &Thread, 0, TRUE, &Context);
    CHECK(Status == STATUS_INVALID_PARAMETER_5);
    CHECK(Callouts == 0 && Creates == 0 && Waits == 0);

    /* A stack that is there at once is used whether the caller may wait or not */
    Status = Expand(PASSIVE_LEVEL, FALSE, 0);
    CHECK(Status == STATUS_SUCCESS && Callouts == 1 && Creates == 1 && Waits == 0);

    /* A caller that may wait rides out a shortage */
    Status = Expand(PASSIVE_LEVEL, TRUE, 3);
    CHECK(Status == STATUS_SUCCESS && Callouts == 1 && Creates == 4 && Waits == 3);
    Status = Expand(APC_LEVEL, TRUE, 1000);
    CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Waits == 64);

    /* One that may not wait fails on the first shortage, at every IRQL it may call from */
    Status = Expand(PASSIVE_LEVEL, FALSE, 1);
    printf("Wait FALSE at PASSIVE_LEVEL, one shortage: status %08x, %d allocations, %d waits, %d callouts\n",
           (unsigned)Status, Creates, Waits, Callouts);
    CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Creates == 1 && Waits == 0);
    Status = Expand(APC_LEVEL, FALSE, 1000);
    CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Creates == 1 && Waits == 0);
    Status = Expand(DISPATCH_LEVEL, FALSE, 1000);
    CHECK(Status == STATUS_NO_MEMORY && Callouts == 0 && Waits == 0);

    printf("stack-expansion-wait: passed\n");
    return 0;
}
