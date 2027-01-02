/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setting the keyboard indicators sends them to the lamps of the keyboard, outside the caller, until the device stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/hid/kbdhid/kbdhid.h"
#include <hostrt.h>

static NTSTATUS WaitForLeds(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout);

static KBDHID_DEVICE_EXTENSION Extension;
static int LedLocks;

#undef KeAcquireSpinLock
#define KeAcquireSpinLock(Lock, Irql) (LedLocks += (Lock) == &Extension.LedLock, *(Irql) = KeAcquireSpinLockRaiseToDpc(Lock))
#define KeWaitForSingleObject WaitForLeds
#include "drivers/hid/kbdhid/kbdhid.c"
#undef KeWaitForSingleObject

#define TEST_REPORT_ID 3

static DEVICE_OBJECT Device = { .DeviceExtension = &Extension }, Lower;
static int Transfers, NextFlags = -1, StopWaits;
static BOOLEAN StopDuringTransfer;
static USHORT LastUnit;
static UCHAR Sent[2];
static USAGE MissingUsage;

static NTSTATUS WaitForLeds(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object == &Extension.LedIdle && !KeReadStateEvent(&Extension.LedIdle))
    {
        HOST_CHECK(StopDuringTransfer && !Timeout);
        ++StopWaits;
        return STATUS_SUCCESS;
    }
    return KeWaitForSingleObject(Object, Reason, Mode, Alertable, Timeout);
}

NTSTATUS NTAPI HidP_GetSpecificButtonCaps(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, USAGE Usage, PHIDP_BUTTON_CAPS ButtonCaps,
                                          PUSHORT ButtonCapsLength, PHIDP_PREPARSED_DATA PreparsedData)
{
    (void)LinkCollection;
    (void)PreparsedData;
    HOST_CHECK(ReportType == HidP_Output && UsagePage == HID_USAGE_PAGE_LED && *ButtonCapsLength == 1);
    if (Usage == MissingUsage)
        return HIDP_STATUS_USAGE_NOT_FOUND;
    memset(ButtonCaps, 0, sizeof(*ButtonCaps));
    ButtonCaps->ReportID = TEST_REPORT_ID;
    return HIDP_STATUS_SUCCESS;
}

NTSTATUS NTAPI HidP_SetUsages(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, PUSAGE UsageList, PULONG UsageLength,
                              PHIDP_PREPARSED_DATA PreparsedData, PCHAR Report, ULONG ReportLength)
{
    (void)LinkCollection;
    (void)PreparsedData;
    HOST_CHECK(ReportType == HidP_Output && UsagePage == HID_USAGE_PAGE_LED && *UsageLength == 1 && ReportLength == 2);
    HOST_CHECK(Report[0] == TEST_REPORT_ID && UsageList[0] != MissingUsage);
    Report[1] |= 1 << (UsageList[0] - 1);
    return HIDP_STATUS_SUCCESS;
}

static void SetIndicators(USHORT Flags)
{
    KEYBOARD_INDICATOR_PARAMETERS Indicators = { ++LastUnit, Flags };
    IO_STATUS_BLOCK Completed = { .Status = STATUS_PENDING };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    int Before = Transfers;

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KEYBOARD_SET_INDICATORS;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Indicators);
    Irp->AssociatedIrp.SystemBuffer = &Indicators;
    Irp->UserIosb = &Completed;
    HOST_CHECK(KbdHid_InternalDeviceControl(&Device, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Completed.Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(Transfers == Before, "the caller waited for the transfer");
    HOST_CHECK(Extension.KeyboardIndicator.LedFlags == Flags);
    free(Irp);
}

static void QueryIndicators(USHORT Flags)
{
    KEYBOARD_INDICATOR_PARAMETERS Indicators = { 0xffff, 0xffff };
    IO_STATUS_BLOCK Completed = { .Status = STATUS_PENDING };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    int Before = LedLocks;

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KEYBOARD_QUERY_INDICATORS;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Indicators);
    Irp->AssociatedIrp.SystemBuffer = &Indicators;
    Irp->UserIosb = &Completed;
    HOST_CHECK(KbdHid_InternalDeviceControl(&Device, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Completed.Status == STATUS_SUCCESS && Completed.Information == sizeof(Indicators));
    HOST_CHECK(Indicators.UnitId == LastUnit && Indicators.LedFlags == Flags);
    HOST_CHECK_MSG(LedLocks == Before + 1, "the query read the indicators without the lock that setting them takes");
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    free(Irp);
}

PIRP IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                   ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    static IRP Request;

    (void)Event;
    HOST_CHECK(IoControlCode == IOCTL_HID_SET_OUTPUT_REPORT && DeviceObject == &Lower && !InternalDeviceIoControl);
    HOST_CHECK(InputBufferLength == sizeof(Sent) && !OutputBuffer && !OutputBufferLength);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    memcpy(Sent, InputBuffer, sizeof(Sent));
    IoStatusBlock->Status = STATUS_SUCCESS;
    return &Request;
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    int Flags = NextFlags;

    (void)Irp;
    HOST_CHECK(DeviceObject == &Lower);
    ++Transfers;
    HOST_CHECK(!KeReadStateEvent(&Extension.LedIdle));

    NextFlags = -1;
    if (Flags >= 0)
    {
        SetIndicators((USHORT)Flags);
        QueryIndicators((USHORT)Flags);
    }
    if (StopDuringTransfer)
        KbdHid_StopLeds(&Extension);
    return STATUS_SUCCESS;
}

int main(void)
{
    Extension.NextDeviceObject = &Lower;
    KeInitializeSpinLock(&Extension.LedLock);
    KeInitializeEvent(&Extension.LedIdle, NotificationEvent, TRUE);
    Extension.LedWorkItem = IoAllocateWorkItem(&Device);

    SetIndicators(KEYBOARD_NUM_LOCK_ON);
    HOST_CHECK(!HostQueuedWorkItems());

    MissingUsage = HID_USAGE_LED_KANA;
    KbdHid_FindLeds(&Extension, NULL, sizeof(Sent));
    HOST_CHECK(Extension.LedMask == (KEYBOARD_NUM_LOCK_ON | KEYBOARD_CAPS_LOCK_ON | KEYBOARD_SCROLL_LOCK_ON));
    KbdHid_StartLeds(&Extension);
    HostRunWorkItems();
    HOST_CHECK(Transfers == 1 && Sent[0] == TEST_REPORT_ID && Sent[1] == 1);

    SetIndicators(KEYBOARD_CAPS_LOCK_ON);
    HostRunWorkItems();
    HOST_CHECK(Transfers == 2 && Sent[1] == 2);

    SetIndicators(0);
    HostRunWorkItems();
    HOST_CHECK(Transfers == 3 && Sent[0] == TEST_REPORT_ID && Sent[1] == 0);
    SetIndicators(KEYBOARD_SCROLL_LOCK_ON | KEYBOARD_KANA_LOCK_ON);
    HostRunWorkItems();
    HOST_CHECK(Transfers == 4 && Sent[1] == 4);

    SetIndicators(KEYBOARD_NUM_LOCK_ON);
    SetIndicators(KEYBOARD_NUM_LOCK_ON | KEYBOARD_CAPS_LOCK_ON);
    HOST_CHECK(HostQueuedWorkItems() == 1);
    NextFlags = KEYBOARD_CAPS_LOCK_ON;
    HostRunWorkItems();
    HOST_CHECK(Transfers == 6 && Sent[1] == 2 && !HostQueuedWorkItems());
    HOST_CHECK(KeReadStateEvent(&Extension.LedIdle));

    KbdHid_StopLeds(&Extension);
    SetIndicators(KEYBOARD_NUM_LOCK_ON);
    HOST_CHECK(!HostQueuedWorkItems() && Transfers == 6);

    KbdHid_StartLeds(&Extension);
    NextFlags = KEYBOARD_CAPS_LOCK_ON;
    StopDuringTransfer = TRUE;
    HostRunWorkItems();
    StopDuringTransfer = FALSE;
    HOST_CHECK_MSG(StopWaits == 1, "stopping the device did not wait for the transfer");
    HOST_CHECK(Transfers == 7 && Sent[1] == 1 && !HostQueuedWorkItems());
    HOST_CHECK(KeReadStateEvent(&Extension.LedIdle));

    KbdHid_FindLeds(&Extension, NULL, 0);
    HOST_CHECK(!Extension.LedMask);
    KbdHid_StartLeds(&Extension);
    SetIndicators(KEYBOARD_CAPS_LOCK_ON);
    HOST_CHECK(!HostQueuedWorkItems() && Transfers == 7);
    KbdHid_StopLeds(&Extension);
    IoFreeWorkItem(Extension.LedWorkItem);
    return HOST_CHECK_DONE();
}
