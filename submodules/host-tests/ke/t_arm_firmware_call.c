/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that an ARMv7 kernel abort inside a UEFI runtime call returns to the caller instead of stopping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef void *PVOID;
typedef struct _KTHREAD { int Unused; } KTHREAD, *PKTHREAD;
typedef enum { KernelMode, UserMode } KPROCESSOR_MODE;
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define _Out_
#define _In_reads_(n)
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define HIGH_LEVEL 15
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_DATATYPE_MISALIGNMENT ((NTSTATUS)0x80000002L)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005L)
#define STATUS_GUARD_PAGE_VIOLATION ((NTSTATUS)0x80000001L)
#define STATUS_STACK_OVERFLOW ((NTSTATUS)0xC00000FDL)
#define STATUS_IN_PAGE_ERROR ((NTSTATUS)0xC0000006L)
#define KERNEL_DATA_INPAGE_ERROR 0x7A
#define IRQL_NOT_LESS_OR_EQUAL 0x0A
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define InterlockedCompareExchangePointer(t, x, c) __sync_val_compare_and_swap((t), (c), (x))
#define InterlockedExchangePointer(t, x) __atomic_exchange_n((t), (x), __ATOMIC_SEQ_CST)
#define ReadPointerAcquire(s) __atomic_load_n((s), __ATOMIC_ACQUIRE)
#define ASSERT(e) do { if (!(e)) { printf("FAIL assertion %s at line %d\n", #e, __LINE__); exit(2); } } while (0)

typedef struct _KTRAP_FRAME { ULONG_PTR R0, Cpsr, Pc, FaultStatus, FaultAddress; } KTRAP_FRAME, *PKTRAP_FRAME;

#include "arm_firmware_ke.h"

enum { NONE, FAULT, ALIGN, BUGCHECK, RAISE };
static int Action;
static BOOLEAN UserTrap;
static KIRQL Irql;
static KTHREAD Threads[2];
static PKTHREAD CurrentThread = &Threads[0];
static NTSTATUS FaultResult;

static BOOLEAN KiIsUserModeTrap(PKTRAP_FRAME TrapFrame) { (void)TrapFrame; return UserTrap; }
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static PKTHREAD KeGetCurrentThread(void) { return CurrentThread; }
static void _enable(void) { }
static void KeInvalidateTlbEntry(PVOID Address) { (void)Address; }
static NTSTATUS KiArmEmulateUnalignedAccess(PKTRAP_FRAME TrapFrame, ULONG *Address, BOOLEAN *Write)
{ (void)TrapFrame; (void)Address; (void)Write; Action = ALIGN; return STATUS_SUCCESS; }
static void KiArmRaiseException(PKTRAP_FRAME TrapFrame, NTSTATUS Status, ULONG Count, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2)
{ (void)TrapFrame; (void)Status; (void)Count; (void)P0; (void)P1; (void)P2; if (Action != BUGCHECK) Action = RAISE; }
static void KeBugCheckEx(ULONG Code, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3)
{ (void)Code; (void)P0; (void)P1; (void)P2; (void)P3; Action = BUGCHECK; }
static NTSTATUS MmAccessFault(ULONG FaultCode, PVOID Address, KPROCESSOR_MODE Mode, PVOID TrapInformation)
{ (void)FaultCode; (void)Address; (void)Mode; (void)TrapInformation; Action = FAULT; return FaultResult; }

__attribute__((aligned(4))) VOID KiArmFirmwareRecover(VOID) { }
static VOID KiArmHandleAbort(PKTRAP_FRAME TrapFrame, ULONG Address, ULONG Status, BOOLEAN Instruction);

/* The firmware body the thunk runs: an abort at Status on Address, or a plain return. */
enum { RETURN, ABORT, ABORT_OTHER_THREAD, ABORT_RAISED_IRQL, ABORT_USER } Scenario;
static ULONG AbortStatus;
static KTRAP_FRAME Frame;
static int FaultAction;
static ULONG_PTR SeenArguments[KI_ARM_FIRMWARE_ARGUMENTS];

static BOOLEAN KiArmCallFirmwareThunk(PKI_ARM_FIRMWARE_CALL Call)
{
    KIRQL Saved = Irql;
    BOOLEAN UserSaved = UserTrap;
    PKTHREAD ThreadSaved = CurrentThread;

    Call->RecoveryStack = 0x8000;
    memcpy(SeenArguments, Call->Arguments, sizeof(SeenArguments));
    memset(&Frame, 0, sizeof(Frame));
    Frame.Cpsr = 0x13 | CPSR_IT_MASK;
    Frame.Pc = 0xBC40D524;
    Action = NONE;

    if (Scenario == RETURN)
    {
        Call->RecoveryStack = 0;
        Call->Result = 0x55;
        return TRUE;
    }
    if (Scenario == ABORT_OTHER_THREAD)
        CurrentThread = &Threads[1];
    if (Scenario == ABORT_RAISED_IRQL)
        Irql = HIGH_LEVEL;
    if (Scenario == ABORT_USER)
        UserTrap = TRUE;

    KiArmHandleAbort(&Frame, 0x7000E010, AbortStatus, FALSE);
    FaultAction = Action;
    Irql = Saved;
    UserTrap = UserSaved;
    CurrentThread = ThreadSaved;

    if (Frame.Pc == ((ULONG_PTR)KiArmFirmwareRecover & ~(ULONG_PTR)1))
    {
        Call->RecoveryStack = 0;
        return FALSE;
    }
    Call->RecoveryStack = 0;
    Call->Result = 0x66;
    return TRUE;
}

#include "arm_abort_faults.h"
#include "arm_abort_fsr.h"
#include "arm_firmware_call.h"
#include "arm_abort_handler.h"

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #e); } } while (0)

static BOOLEAN Run(int Kind, KIRQL CallIrql, ULONG Status, ULONG_PTR *Result)
{
    static const ULONG_PTR Arguments[KI_ARM_FIRMWARE_ARGUMENTS] = { 1, 2, 3, 4, 5 };
    BOOLEAN Returned;
    ULONG i;

    Scenario = Kind;
    AbortStatus = Status;
    Irql = CallIrql;
    UserTrap = FALSE;
    FaultResult = STATUS_ACCESS_VIOLATION;
    FaultAction = NONE;
    *Result = 0x77;
    Returned = KiArmCallFirmware((PVOID)0x1000, Arguments, Result);
    for (i = 0; i < KI_ARM_FIRMWARE_ARGUMENTS; i++)
        CHECK(SeenArguments[i] == Arguments[i]);
    for (i = 0; i < KI_ARM_FIRMWARE_CALL_SLOTS; i++)
    {
        CHECK(KiArmFirmwareCalls[i] == NULL);
        CHECK(KiArmFirmwareCallOwners[i] == NULL);
    }
    return Returned;
}

int main(void)
{
    static const KIRQL Levels[] = { 0, APC_LEVEL, DISPATCH_LEVEL, HIGH_LEVEL };
    /* Translation fault (FS 0x05), section permission fault (FS 0x0D) and synchronous external abort (FS 0x08). */
    static const ULONG Statuses[] = { 0x05, 0x0D, 0x08, 0x805 };
    ULONG_PTR Result;
    ULONG i, j;

    CHECK(Run(RETURN, HIGH_LEVEL, 0x05, &Result) == TRUE);
    CHECK(Result == 0x55);

    for (i = 0; i < sizeof(Levels) / sizeof(Levels[0]); i++)
    {
        for (j = 0; j < sizeof(Statuses) / sizeof(Statuses[0]); j++)
        {
            CHECK(Run(ABORT, Levels[i], Statuses[j], &Result) == FALSE);
            CHECK(FaultAction != BUGCHECK && FaultAction != RAISE);
            CHECK(Result == 0x77);
            CHECK(Frame.R0 != 0);
            CHECK(Frame.Pc == ((ULONG_PTR)KiArmFirmwareRecover & ~(ULONG_PTR)1));
            CHECK((Frame.Cpsr & CPSR_THUMB) != 0);
            CHECK((Frame.Cpsr & CPSR_IT_MASK) == 0);
            CHECK((Frame.Cpsr & CPSR_MODE_MASK) == CPSR_MODE_SVC);
        }
    }

    CHECK(Run(ABORT_OTHER_THREAD, HIGH_LEVEL, 0x05, &Result) == TRUE);
    CHECK(FaultAction == BUGCHECK);
    CHECK(Run(ABORT_RAISED_IRQL, 0, 0x05, &Result) == TRUE);
    CHECK(FaultAction == BUGCHECK);
    CHECK(Run(ABORT_RAISED_IRQL, 0, 0x08, &Result) == TRUE);
    CHECK(FaultAction == BUGCHECK);
    CHECK(Run(ABORT_USER, HIGH_LEVEL, 0x05, &Result) == TRUE);
    CHECK(FaultAction == BUGCHECK);
    CHECK(Run(ABORT_USER, 0, 0x05, &Result) == TRUE);
    CHECK(FaultAction == RAISE);

    Irql = HIGH_LEVEL;
    UserTrap = FALSE;
    FaultResult = STATUS_ACCESS_VIOLATION;
    memset(&Frame, 0, sizeof(Frame));
    Action = NONE;
    KiArmHandleAbort(&Frame, 0x7000E010, 0x05, FALSE);
    CHECK(Action == BUGCHECK);

    printf("%s: %u checks, %u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
