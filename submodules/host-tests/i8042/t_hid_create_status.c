/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Opening a HID keyboard or mouse honors the status the lower create completes with
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifdef HID_MOUSE
#include "drivers/hid/mouhid/mouhid.c"
#define HID_EXTENSION MOUHID_DEVICE_EXTENSION
#define HidCreate MouHid_Create
#define HidCompletion MouHid_ReadCompletion
#else
#include "drivers/hid/kbdhid/kbdhid.c"
#define HID_EXTENSION KBDHID_DEVICE_EXTENSION
#define HidCreate KbdHid_Create
#define HidCompletion KbdHid_ReadCompletion
#endif
#include <hostrt.h>

static int Pending, Reads;
static NTSTATUS LowerStatus;

/* The lower driver completes the create, and pends it if asked; reads stay in flight */
static NTSTATUS NTAPI LowerDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ)
    {
        Reads++;
        IoMarkIrpPending(Irp);
        return STATUS_PENDING;
    }
    Irp->IoStatus.Status = LowerStatus;
    if (Pending)
        IoMarkIrpPending(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Pending ? STATUS_PENDING : LowerStatus;
}

static void Run(int IsPending, NTSTATUS Lower, int Removed, int Busy)
{
    static DRIVER_OBJECT LowerDriver;
    static DEVICE_OBJECT LowerDevice, Device;
    static HID_EXTENSION Extension;
    static FILE_OBJECT File;
    ACCESS_STATE Access = { .PreviouslyGrantedAccess = FILE_READ_DATA };
    IO_SECURITY_CONTEXT Security = { .AccessState = &Access, .DesiredAccess = FILE_READ_DATA };
    PIRP Irp = HostAllocateIrp(2), ReadIrp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Waits = HostWaitCalls;
    NTSTATUS Result, Expected = Removed ? STATUS_DEVICE_NOT_CONNECTED : Lower;

    memset(&Extension, 0, sizeof(Extension));
    LowerDriver.MajorFunction[IRP_MJ_CREATE] = LowerDispatch;
    LowerDriver.MajorFunction[IRP_MJ_READ] = LowerDispatch;
    LowerDevice.DriverObject = &LowerDriver;
    Device.DeviceExtension = &Extension;
    Extension.NextDeviceObject = &LowerDevice;
    HidReadInitialize(&Extension.Read, &LowerDevice, HidCompletion, &Extension, 0);
    Extension.Read.Irp = ReadIrp;
    Extension.Read.Started = TRUE;
    Extension.Read.Removed = (BOOLEAN)Removed;
    Extension.Read.Active = (BOOLEAN)Busy;
#ifndef HID_MOUSE
    Extension.DeviceStarted = TRUE;
#endif
    Stack->MajorFunction = IRP_MJ_CREATE;
    Stack->FileObject = &File;
    Stack->Parameters.Create.SecurityContext = &Security;
    Pending = IsPending;
    LowerStatus = Lower;
    Reads = 0;

    Result = HidCreate(&Device, Irp);
    HOST_CHECK(HostWaitCalls - Waits == (ULONG)(Removed ? 0 : IsPending));
    HOST_CHECK(Extension.Read.RemoveLock.Common.IoCount == 1);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    if (!NT_SUCCESS(Expected))
    {
#ifndef HID_MOUSE
        HOST_CHECK(!Extension.RepeatWanted);
#endif
        HOST_CHECK_MSG(Result == Expected && Irp->IoStatus.Status == Expected && !Reads && !Extension.Read.File,
                       "failed lower create started input: status=%#x ios=%#x reads=%d file=%d", (unsigned)Result,
                       (unsigned)Irp->IoStatus.Status, Reads, Extension.Read.File != NULL);
    }
    else
    {
        HOST_CHECK(Result == STATUS_SUCCESS && Irp->IoStatus.Status == STATUS_SUCCESS);
        HOST_CHECK(Reads == !Busy && Extension.Read.File == &File);
#ifndef HID_MOUSE
        HOST_CHECK(Extension.RepeatWanted == !Busy);
#endif
    }
    free(Irp);
    free(ReadIrp);
}

int main(void)
{
    Run(1, STATUS_DEVICE_NOT_CONNECTED, 0, 0);
    Run(0, STATUS_DEVICE_NOT_CONNECTED, 0, 0);
    Run(1, STATUS_SUCCESS, 0, 0);
    Run(0, STATUS_SUCCESS, 0, 0);
    Run(0, STATUS_SUCCESS, 1, 0);
    Run(1, STATUS_SUCCESS, 0, 1);
    return HOST_CHECK_DONE();
}
