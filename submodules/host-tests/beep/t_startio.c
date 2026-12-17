/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The beep driver's StartIo is not entered again while it runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/beep/beep.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;
static UCHAR Extension[sizeof(DEVICE_EXTENSION)];
static BOOLEAN Deferred;
static int Inside, MaxInside, Pending, Completed;
static PIRP Queue[1024];
static int Head, Tail;

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    Device.DeviceExtension = Extension;
    *DeviceObject = &Device;
    return STATUS_SUCCESS;
}

VOID NTAPI IoSetStartIoAttributes(PDEVICE_OBJECT DeviceObject, BOOLEAN DeferredStartIo, BOOLEAN NonCancelable)
{
    Deferred = DeferredStartIo;
}

PVOID NTAPI MmPageEntireDriver(PVOID AddressWithinSection)
{
    return NULL;
}

BOOLEAN NTAPI HalMakeBeep(ULONG Frequency)
{
    return TRUE;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed++;
}

static VOID CallStartIo(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    DeviceObject->CurrentIrp = Irp;
    if (++Inside > MaxInside)
        MaxInside = Inside;
    BeepStartIo(DeviceObject, Irp);
    Inside--;
}

static VOID StartNext(PDEVICE_OBJECT DeviceObject)
{
    do
    {
        Pending = 0;
        if (Head == Tail)
        {
            DeviceObject->CurrentIrp = NULL;
            return;
        }
        CallStartIo(DeviceObject, Queue[Head++]);
    }
    while (Deferred && Pending);
}

/* As the I/O manager does: a deferred StartIo is not entered from within itself */
VOID NTAPI IoStartNextPacket(PDEVICE_OBJECT DeviceObject, BOOLEAN Cancelable)
{
    if (Deferred && Inside)
    {
        Pending = 1;
        return;
    }
    StartNext(DeviceObject);
}

int main(void)
{
    static IRP Irps[200];
    static IO_STACK_LOCATION Stacks[200][2];
    static BEEP_SET_PARAMETERS Parameters = { 440, 0 };
    static DRIVER_OBJECT Driver;
    int i;

    HOST_CHECK(NT_SUCCESS(DriverEntry(&Driver, NULL)));
    for (i = 0; i < 200; i++)
    {
        Irps[i].AssociatedIrp.SystemBuffer = &Parameters;
        Irps[i].Tail.Overlay.CurrentStackLocation = &Stacks[i][1];
        Stacks[i][1].Parameters.DeviceIoControl.IoControlCode = IOCTL_BEEP_SET;
        Stacks[i][1].Parameters.DeviceIoControl.InputBufferLength = sizeof(Parameters);
        Queue[Tail++] = &Irps[i];
    }
    StartNext(&Device);
    HOST_CHECK_MSG(MaxInside == 1, "StartIo was entered again while it was running, once per queued request");
    HOST_CHECK_MSG(Completed == 200 && Device.CurrentIrp == NULL, "not every queued request was completed");
    return HOST_CHECK_DONE();
}
