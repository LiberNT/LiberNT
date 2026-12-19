/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A failed or stopped mouse HID read neither replays the last report nor starts another read
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/hid/mouhid/mouhid.c"
#include <hostrt.h>

static unsigned Parsed, Dispatched, Resubmitted;

/* The report says X moved by its first LONG; nothing else is set */
NTSTATUS NTAPI HidP_GetScaledUsageValue(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, USAGE Usage, PLONG UsageValue,
                                        PHIDP_PREPARSED_DATA PreparsedData, PCHAR Report, ULONG ReportLength)
{
    (void)ReportType;
    (void)UsagePage;
    (void)LinkCollection;
    (void)PreparsedData;
    (void)ReportLength;
    HOST_CHECK(Usage == HID_USAGE_GENERIC_X || Usage == HID_USAGE_GENERIC_Y);
    if (Usage == HID_USAGE_GENERIC_X)
    {
        ++Parsed;
        memcpy(UsageValue, Report, sizeof(LONG));
    }
    else
    {
        *UsageValue = 0;
    }
    return HIDP_STATUS_SUCCESS;
}

NTSTATUS NTAPI HidP_GetUsages(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, PUSAGE UsageList, PULONG UsageLength,
                              PHIDP_PREPARSED_DATA PreparsedData, PCHAR Report, ULONG ReportLength)
{
    (void)ReportType;
    (void)UsagePage;
    (void)LinkCollection;
    (void)UsageList;
    (void)PreparsedData;
    (void)Report;
    (void)ReportLength;
    *UsageLength = 0;
    return HIDP_STATUS_SUCCESS;
}

NTSTATUS NTAPI HidP_UsageListDifference(PUSAGE PreviousUsageList, PUSAGE CurrentUsageList, PUSAGE BreakUsageList, PUSAGE MakeUsageList, ULONG UsageListLength)
{
    (void)PreviousUsageList;
    (void)CurrentUsageList;
    (void)BreakUsageList;
    (void)MakeUsageList;
    (void)UsageListLength;
    return HIDP_STATUS_SUCCESS;
}

static VOID NTAPI Callback(PDEVICE_OBJECT Object, PMOUSE_INPUT_DATA Start, PMOUSE_INPUT_DATA End, PULONG Count)
{
    (void)Object;
    HOST_CHECK(End == Start + 1 && Start->LastX == 17);
    ++Dispatched;
    *Count = 1;
}

/* A read the driver starts again stays in flight */
static NTSTATUS NTAPI LowerRead(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    ++Resubmitted;
    IoMarkIrpPending(Irp);
    return STATUS_PENDING;
}

static void Run(NTSTATUS Status, int Stopping)
{
    static DRIVER_OBJECT LowerDriver;
    static DEVICE_OBJECT LowerDevice;
    static MOUHID_DEVICE_EXTENSION Device;
    static FILE_OBJECT File;
    LONG Stale = 17;
    PIRP Irp = HostAllocateIrp(2);

    memset(&Device, 0, sizeof(Device));
    LowerDriver.MajorFunction[IRP_MJ_READ] = LowerRead;
    LowerDevice.DriverObject = &LowerDriver;
    HidReadInitialize(&Device.Read, &LowerDevice, MouHid_ReadCompletion, &Device, 0);
    Device.Report = (PCHAR)&Stale;
    Device.ReportLength = sizeof(Stale);
    Device.ClassService = (PVOID)Callback;
    Device.ClassDeviceObject = (PDEVICE_OBJECT)&Device;
    Device.Read.Irp = Irp;
    Device.Read.File = &File;
    Device.Read.Started = TRUE;
    Device.Read.Active = TRUE;
    Device.Read.InFlight = TRUE;
    Device.Read.Stops = Stopping ? 1 : 0;
    KeClearEvent(&Device.Read.Idle);
    Irp->IoStatus.Status = Status;
    Parsed = Dispatched = Resubmitted = 0;

    HOST_CHECK(MouHid_ReadCompletion(NULL, Irp, &Device) == STATUS_MORE_PROCESSING_REQUIRED);
    if (!NT_SUCCESS(Status) || Stopping)
    {
        HOST_CHECK_MSG(!Parsed && !Dispatched && !Resubmitted, "failed or stopped mouse read replayed input or submitted another read");
        HOST_CHECK(!Device.Read.Active && KeReadStateEvent(&Device.Read.Idle));
    }
    else
    {
        HOST_CHECK(Parsed == 1 && Dispatched == 1 && Resubmitted == 1);
        HOST_CHECK(Device.Read.Active && Device.Read.InFlight && !Device.Read.Submitting);
    }
    free(Irp);
}

int main(void)
{
    Run(STATUS_IO_TIMEOUT, 0);
    Run(STATUS_CANCELLED, 0);
    Run(STATUS_SUCCESS, 1);
    Run(STATUS_SUCCESS, 0);
    return HOST_CHECK_DONE();
}
