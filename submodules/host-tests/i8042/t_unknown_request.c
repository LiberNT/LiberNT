/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     An internal request to a PS/2 device that is not connected yet is refused and completed once
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/i8042prt.c"
#include <hostrt.h>
#include <stdio.h>

static int Asserted, ToKeyboard, ToMouse, Done;
static NTSTATUS Final;
static ULONG_PTR Length;

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    (void)FailedAssertion;
    (void)FileName;
    (void)LineNumber;
    (void)Message;
    Asserted++;
}

VOID IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    Done++;
    Final = Irp->IoStatus.Status;
    Length = Irp->IoStatus.Information;
}

static NTSTATUS Serve(PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI i8042KbdInternalDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    ToKeyboard++;
    return Serve(Irp);
}

NTSTATUS NTAPI i8042MouInternalDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    ToMouse++;
    return Serve(Irp);
}

static int Cases, Failures;

static void Case(const char *What, I8042_DEVICE_TYPE Type, ULONG Code, NTSTATUS Expected, int Keys, int Mice)
{
    FDO_DEVICE_EXTENSION Extension = { .Type = Type };
    DEVICE_OBJECT Device = { .DeviceExtension = &Extension };
    PIRP Irp = HostAllocateIrp(1);
    NTSTATUS Status;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0x1234;
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode = Code;
    ToKeyboard = ToMouse = Asserted = Done = 0;
    Final = 0;
    Length = 0;
    Status = i8042InternalDeviceControl(&Device, Irp);
    Cases++;
    /* Only a device of an impossible type is a mistake of this driver */
    if (Done != 1 || Status != Expected || Final != Expected || Length || Asserted != (Type == PhysicalDeviceObject) || ToKeyboard != Keys || ToMouse != Mice)
    {
        Failures++;
        printf("FAIL %s: completed %d time(s) with 0x%08x and length 0x%x, returned 0x%08x, %d assertions\n", What, Done, (unsigned)Final, (unsigned)Length, (unsigned)Status, Asserted);
    }
    free(Irp);
}

int main(void)
{
    Case("a keyboard is connected", Unknown, IOCTL_INTERNAL_KEYBOARD_CONNECT, STATUS_SUCCESS, 1, 0);
    Case("a mouse is connected", Unknown, IOCTL_INTERNAL_MOUSE_CONNECT, STATUS_SUCCESS, 0, 1);
    Case("another request before a connection", Unknown, 0x0B0FFF, STATUS_INVALID_DEVICE_REQUEST, 0, 0);
    Case("a request without a code before a connection", Unknown, 0, STATUS_INVALID_DEVICE_REQUEST, 0, 0);
    Case("a request to the keyboard", Keyboard, 0x0B0FFF, STATUS_SUCCESS, 1, 0);
    Case("a request to the mouse", Mouse, 0x0F0FFF, STATUS_SUCCESS, 0, 1);
    Case("a request to a device of another type", PhysicalDeviceObject, IOCTL_INTERNAL_KEYBOARD_CONNECT, STATUS_INTERNAL_ERROR, 0, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
