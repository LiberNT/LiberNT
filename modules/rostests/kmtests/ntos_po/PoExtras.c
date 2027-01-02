/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test device busy routines and effective power mode notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static LONG ModeCalls;
static PO_EFFECTIVE_POWER_MODE LastMode;
static PVOID LastContext;
static PKTHREAD RegisteringThread;
static LONG CallsOnRegisteringThread;
static KEVENT ModeDelivered;

static
VOID
NTAPI
TestModeCallback(
    _In_ PO_EFFECTIVE_POWER_MODE Mode,
    _In_opt_ PVOID Context)
{
    if (KeGetCurrentThread() == RegisteringThread)
        InterlockedIncrement(&CallsOnRegisteringThread);
    LastMode = Mode;
    LastContext = Context;
    InterlockedIncrement(&ModeCalls);
    KeSetEvent(&ModeDelivered, IO_NO_INCREMENT, FALSE);
}

START_TEST(PoExtras)
{
    PO_EPM_HANDLE Handle = NULL;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    ModeCalls = 0;
    CallsOnRegisteringThread = 0;
    RegisteringThread = KeGetCurrentThread();
    KeInitializeEvent(&ModeDelivered, NotificationEvent, FALSE);
    Status = PoRegisterForEffectivePowerModeNotifications(1, TestModeCallback, (PVOID)0x1234, &Handle, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Handle != NULL, "no registration handle\n");
    if (NT_SUCCESS(Status))
    {
        Timeout.QuadPart = -10LL * 1000 * 1000 * 10;
        ok_eq_hex(KeWaitForSingleObject(&ModeDelivered, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        ok_eq_long(CallsOnRegisteringThread, 0L);
        ok_eq_pointer(LastContext, (PVOID)0x1234);
        ok(LastMode >= PoEffectivePowerModeBatterySaver && LastMode <= PoEffectivePowerModeMixedReality,
           "effective power mode %d\n", LastMode);
        trace("effective power mode %d\n", LastMode);
        ok_eq_hex(PoUnregisterFromEffectivePowerModeNotifications(Handle), STATUS_SUCCESS);
    }

    Handle = (PO_EPM_HANDLE)1;
    Status = PoRegisterForEffectivePowerModeNotifications(99, TestModeCallback, NULL, &Handle, NULL);
    ok(!NT_SUCCESS(Status), "version 99 was accepted\n");
}
