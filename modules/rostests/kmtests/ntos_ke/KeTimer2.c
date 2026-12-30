/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Second generation kernel timers: setting, cancelling and the callback
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

/* Size of KTIMER2 in the Windows 11 public symbols */
typedef struct { ULONG64 Opaque[17]; } TEST_TIMER2;

typedef VOID (NTAPI *PTEST_TIMER2_CALLBACK)(PVOID Timer, PVOID Context);
typedef VOID (NTAPI *PINITIALIZE)(PVOID Timer, PTEST_TIMER2_CALLBACK Callback, PVOID Context, ULONG Attributes);
typedef BOOLEAN (NTAPI *PSET)(PVOID Timer, LONGLONG DueTime, LONGLONG Period, PVOID Parameters);
typedef BOOLEAN (NTAPI *PCANCEL)(PVOID Timer, PVOID Parameters);

static KEVENT Fired;
static PVOID FiredTimer;
static PVOID FiredContext;
static KIRQL FiredIrql;
static volatile LONG FiredCount;

static
VOID
NTAPI
TimerCallback(
    _In_ PVOID Timer,
    _In_opt_ PVOID Context)
{
    FiredTimer = Timer;
    FiredContext = Context;
    FiredIrql = KeGetCurrentIrql();
    InterlockedIncrement(&FiredCount);
    KeSetEvent(&Fired, IO_NO_INCREMENT, FALSE);
}

START_TEST(KeTimer2)
{
    UNICODE_STRING Name;
    PINITIALIZE pInitialize;
    PSET pSet;
    PCANCEL pCancel;
    TEST_TIMER2 Timer;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"KeInitializeTimer2");
    pInitialize = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"KeSetTimer2");
    pSet = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"KeCancelTimer2");
    pCancel = MmGetSystemRoutineAddress(&Name);
    if (!pInitialize || !pSet || !pCancel)
    {
        skip(FALSE, "KeInitializeTimer2, KeSetTimer2 or KeCancelTimer2 missing\n");
        return;
    }

    KeInitializeEvent(&Fired, NotificationEvent, FALSE);

    RtlFillMemory(&Timer, sizeof(Timer), 0xA5);
    pInitialize(&Timer, TimerCallback, &Fired, 0);
    ok_eq_hex((ULONG)(Timer.Opaque[16] >> 8) & 0xFF, 0UL);

    ok_eq_bool(pCancel(&Timer, NULL), FALSE);

    ok_eq_bool(pSet(&Timer, -10 * 1000 * 1000 * 60LL, 0, NULL), FALSE);
    ok_eq_bool(pSet(&Timer, -10 * 1000 * 1000 * 60LL, 0, NULL), TRUE);
    ok_eq_bool(pCancel(&Timer, NULL), TRUE);
    ok_eq_bool(pCancel(&Timer, NULL), FALSE);
    ok_eq_long(FiredCount, 0L);

    ok_eq_bool(pSet(&Timer, -10 * 1000LL, 0, NULL), FALSE);
    Timeout.QuadPart = -10 * 1000 * 1000 * 10LL;
    Status = KeWaitForSingleObject(&Fired, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(FiredCount, 1L);
    ok_eq_pointer(FiredTimer, &Timer);
    ok_eq_pointer(FiredContext, &Fired);
    ok_eq_uint(FiredIrql, DISPATCH_LEVEL);
    ok_eq_bool(pCancel(&Timer, NULL), FALSE);

    pInitialize(&Timer, TimerCallback, NULL, 0xC);
    ok_eq_hex((ULONG)(Timer.Opaque[16] >> 8) & 0xFF, 0xCUL);
    ok_eq_bool(pCancel(&Timer, NULL), FALSE);
}
