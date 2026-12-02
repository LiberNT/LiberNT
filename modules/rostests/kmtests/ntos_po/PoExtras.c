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

static
VOID
NTAPI
TestModeCallback(
    _In_ PO_EFFECTIVE_POWER_MODE Mode,
    _In_opt_ PVOID Context)
{
    InterlockedIncrement(&ModeCalls);
    LastMode = Mode;
    LastContext = Context;
}

START_TEST(PoExtras)
{
    PO_EPM_HANDLE Handle = NULL;
    NTSTATUS Status;

    ModeCalls = 0;
    Status = PoRegisterForEffectivePowerModeNotifications(1, TestModeCallback, (PVOID)0x1234, &Handle, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Handle != NULL, "no registration handle\n");
    ok(ModeCalls == 0, "the callback ran %ld times on registration, context %p\n", ModeCalls, LastContext);
    trace("effective power mode %d\n", LastMode);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(PoUnregisterFromEffectivePowerModeNotifications(Handle), STATUS_SUCCESS);
    }

    Handle = (PO_EPM_HANDLE)1;
    Status = PoRegisterForEffectivePowerModeNotifications(99, TestModeCallback, NULL, &Handle, NULL);
    ok(!NT_SUCCESS(Status), "version 99 was accepted\n");
}
