/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stopping the keyboard HID device keeps a report completing meanwhile from rearming key repeat
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/hid/kbdhid/kbdhid.c"
#include <hostrt.h>

static int Locked, Arms, CancelCalls, FlushCalls, InjectCompletion, Translations;
static PKBDHID_DEVICE_EXTENSION InjectedDevice;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    (void)SpinLock;
    HOST_CHECK(!Locked);
    Locked = 1;
    return PASSIVE_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)SpinLock;
    (void)NewIrql;
    HOST_CHECK(Locked);
    Locked = 0;
}

VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    KeAcquireSpinLockRaiseToDpc(SpinLock);
}

VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock)
{
    KeReleaseSpinLock(SpinLock, PASSIVE_LEVEL);
}

NTSTATUS NTAPI HidP_TranslateUsageAndPagesToI8042ScanCodes(PUSAGE_AND_PAGE ChangedUsageList, ULONG UsageListLength, HIDP_KEYBOARD_DIRECTION KeyAction,
                                                           PHIDP_KEYBOARD_MODIFIER_STATE ModifierState, PHIDP_INSERT_SCANCODES InsertCodesProcedure,
                                                           PVOID InsertCodesContext)
{
    (void)ChangedUsageList;
    (void)UsageListLength;
    (void)KeyAction;
    (void)ModifierState;
    (void)InsertCodesProcedure;
    (void)InsertCodesContext;
    HOST_CHECK(Locked);
    ++Translations;
    return HIDP_STATUS_SUCCESS;
}

BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    (void)Timer;
    HOST_CHECK(Locked);
    ++CancelCalls;
    return FALSE;
}

/* Arming the repeat is setting its timer */
BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    (void)Timer;
    (void)DueTime;
    (void)Dpc;
    HOST_CHECK(Locked);
    ++Arms;
    return FALSE;
}

/* A report completes while the stop waits for the DPCs */
VOID KeFlushQueuedDpcs(VOID)
{
    ++FlushCalls;
    HOST_CHECK(!Locked);
    if (InjectCompletion)
    {
        KIRQL Old;
        InjectCompletion = 0;
        KeAcquireSpinLock(&InjectedDevice->InputLock, &Old);
        KbdHid_UpdateRepeat(InjectedDevice);
        KeReleaseSpinLock(&InjectedDevice->InputLock, Old);
    }
}

int main(void)
{
    static KBDHID_DEVICE_EXTENSION Device;
    static USAGE_AND_PAGE Make[2], Break[2];
    KIRQL Old;

    Device.UsageListLength = 2;
    Device.MakeUsageList = Make;
    Device.BreakUsageList = Break;
    Make[0].UsagePage = HID_USAGE_PAGE_KEYBOARD;
    Make[0].Usage = 4;
    Device.RepeatEnabled = TRUE;
    Device.RepeatWanted = TRUE;
    Device.DeviceStarted = TRUE;
    KeAcquireSpinLock(&Device.InputLock, &Old);
    KbdHid_UpdateRepeat(&Device);
    KeReleaseSpinLock(&Device.InputLock, Old);
    HOST_CHECK(Arms == 1 && Device.RepeatUsage.Usage == 4);

    Arms = 0;
    InjectedDevice = &Device;
    InjectCompletion = 1;
    KbdHid_StopRepeat(&Device, TRUE);
    HOST_CHECK_MSG(!Arms && !Device.RepeatUsage.Usage && !Device.RepeatEnabled,
                   "report completion rearmed repeat during shutdown: arms=%d usage=%u enabled=%u", Arms, Device.RepeatUsage.Usage, Device.RepeatEnabled);
    HOST_CHECK(CancelCalls && FlushCalls == 1 && !Locked && !Device.DeviceStarted && Device.RepeatWanted);

    /* A repeat DPC that was already queued does nothing once stopped */
    Device.RepeatUsage.Usage = 4;
    HostIrql = DISPATCH_LEVEL;
    KbdHid_RepeatDpc(NULL, &Device, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(!Translations && !Arms);

    /* Repeat comes back only once the device is started again */
    Device.RepeatUsage.Usage = 0;
    KbdHid_EnableRepeat(&Device);
    HOST_CHECK(!Device.RepeatEnabled);
    KbdHid_MarkStarted(&Device);
    HOST_CHECK(Device.RepeatEnabled && Device.RepeatWanted);
    KeAcquireSpinLock(&Device.InputLock, &Old);
    KbdHid_UpdateRepeat(&Device);
    KeReleaseSpinLock(&Device.InputLock, Old);
    HOST_CHECK(Arms == 1 && Device.RepeatUsage.Usage == 4);
    HostIrql = DISPATCH_LEVEL;
    KbdHid_RepeatDpc(NULL, &Device, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(Translations == 1 && Arms == 2);

    /* A stop that keeps the device started still ends the repeat until it is enabled again */
    KbdHid_StopRepeat(&Device, FALSE);
    HOST_CHECK(Device.DeviceStarted && !Device.RepeatWanted && !Device.RepeatEnabled && Device.RepeatUsage.Usage == 0);
    KbdHid_MarkStarted(&Device);
    HOST_CHECK(!Device.RepeatEnabled);
    KbdHid_EnableRepeat(&Device);
    HOST_CHECK(Device.RepeatEnabled && Device.RepeatWanted);
    return HOST_CHECK_DONE();
}
