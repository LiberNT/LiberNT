/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A power setting callback is noted while it runs, and no longer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>
#include <hostrt.h>
#include "ntos/po/posystem.c"

static const GUID Setting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x07 } };
static PVOID Noted;
static ULONG Calls;

BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { return FALSE; }
VOID NTAPI PopNoteDisplayCallback(PVOID Callback) { Noted = Callback; }

static NTSTATUS NTAPI Callback(LPCGUID Guid, PVOID Value, ULONG Length, PVOID Context)
{
    Calls++;
    HOST_CHECK_MSG(Noted == (PVOID)(ULONG_PTR)Callback, "a callback that is not noted runs");
    return STATUS_SUCCESS;
}

int main(void)
{
    ULONG Value;
    PVOID Handle;

    PopInitializeEventSupport();
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, NULL, &Handle) == STATUS_SUCCESS);
    for (Value = 1; Value <= 2; Value++)
    {
        HOST_CHECK(PopSetPowerSettingValue(&Setting, PoAc, &Value, sizeof(Value)) == STATUS_SUCCESS);
        HostRunWorkItems();
        HOST_CHECK(Calls == Value);
        HOST_CHECK_MSG(Noted == NULL, "a callback that has ended is still noted");
    }
    HOST_CHECK(PoUnregisterPowerSettingCallback(Handle) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
