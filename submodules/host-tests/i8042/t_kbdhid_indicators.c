/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the completion and return status of keyboard indicator queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/hid/kbdhid/kbdhid.c"
#include <hostrt.h>

static void CheckQuery(ULONG Length, NTSTATUS Expected)
{
    const KEYBOARD_INDICATOR_PARAMETERS Indicators = { 7, KEYBOARD_NUM_LOCK_ON | KEYBOARD_SCROLL_LOCK_ON };
    KBDHID_DEVICE_EXTENSION Extension = { .KeyboardIndicator = Indicators };
    DEVICE_OBJECT Device = { .DeviceExtension = &Extension };
    KEYBOARD_INDICATOR_PARAMETERS Output[2] = { { 0, 0 }, { 1, 2 } };
    IO_STATUS_BLOCK Completed = { .Status = STATUS_PENDING };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Before = HostCompletedIrps;
    NTSTATUS Status;

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KEYBOARD_QUERY_INDICATORS;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Irp->AssociatedIrp.SystemBuffer = Output;
    Irp->UserIosb = &Completed;
    Irp->IoStatus.Status = STATUS_PENDING;

    Status = KbdHid_InternalDeviceControl(&Device, Irp);
    HOST_CHECK(HostCompletedIrps == Before + 1);
    HOST_CHECK(Completed.Status == Expected);
    HOST_CHECK_MSG(Status == Completed.Status, "length %u: returned %#x, completed %#x",
                   Length, (unsigned)Status, (unsigned)Completed.Status);
    HOST_CHECK(Completed.Information == (Expected == STATUS_SUCCESS ? sizeof(Output[0]) : 0));
    HOST_CHECK(Output[0].UnitId == (Expected == STATUS_SUCCESS ? Indicators.UnitId : 0));
    HOST_CHECK(Output[0].LedFlags == (Expected == STATUS_SUCCESS ? Indicators.LedFlags : 0));
    HOST_CHECK(Output[1].UnitId == 1 && Output[1].LedFlags == 2);
    free(Irp);
}

int main(void)
{
    CheckQuery(0, STATUS_BUFFER_TOO_SMALL);
    CheckQuery(sizeof(KEYBOARD_INDICATOR_PARAMETERS) - 1, STATUS_BUFFER_TOO_SMALL);
    CheckQuery(sizeof(KEYBOARD_INDICATOR_PARAMETERS), STATUS_SUCCESS);
    CheckQuery(sizeof(KEYBOARD_INDICATOR_PARAMETERS) + 1, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
