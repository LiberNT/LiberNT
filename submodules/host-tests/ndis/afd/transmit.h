/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A socket whose transmit requests run to their end, the transport and the file system below AFD being the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/afd/afd/transmit.c"
#include "drivers/network/afd/afd/requests.c"
#include <hostrt.h>

DWORD DebugTraceLevel = MIN_TRACE;
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static FILE_OBJECT Socket;
static AFD_FCB Fcb;
static PKSTART_ROUTINE ThreadRoutine;
static PVOID ThreadContext;
static UCHAR Sent[16];
static ULONG SentBytes, Sends, FailAt;

PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT FileObject) { return &Device; }
VOID PollReeval(PAFD_DEVICE_EXTENSION DeviceExt, PFILE_OBJECT FileObject) { }
NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS Status) { return Status; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClearEvent(HANDLE Event) { return STATUS_SUCCESS; }

NTSTATUS NTAPI
ZwCreateEvent(PHANDLE Event, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    *Event = (HANDLE)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
PsCreateSystemThread(PHANDLE Thread, ULONG Access, POBJECT_ATTRIBUTES Attributes, HANDLE Process, PCLIENT_ID ClientId,
                     PKSTART_ROUTINE Routine, PVOID Context)
{
    *Thread = (HANDLE)8;
    ThreadRoutine = Routine;
    ThreadContext = Context;
    return STATUS_SUCCESS;
}

/* The handle of an object is its address */
NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    ObReferenceObject(Handle);
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type,
                      KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    *Handle = Object;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Send(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PAFD_SEND_INFO Info = Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(Stack->FileObject == &Socket && Irp->RequestorMode == KernelMode);
    HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SEND);
    HOST_CHECK(Stack->Parameters.DeviceIoControl.InputBufferLength == sizeof(*Info) && Info->BufferCount == 1);
    HOST_CHECK(SentBytes + Info->BufferArray[0].len <= sizeof(Sent));
    Irp->IoStatus.Information = 0;
    if (++Sends == FailAt)
    {
        Status = STATUS_UNSUCCESSFUL;
    }
    else
    {
        memcpy(Sent + SentBytes, Info->BufferArray[0].buf, Info->BufferArray[0].len);
        SentBytes += Info->BufferArray[0].len;
        Irp->IoStatus.Information = Info->BufferArray[0].len;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID
OpenSocket(BOOLEAN Connectionless)
{
    Driver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = Send;
    Device.DriverObject = &Driver;
    Device.StackSize = 1;
    Socket.FsContext = &Fcb;
    Fcb.Flags = Connectionless ? AFD_ENDPOINT_CONNECTIONLESS : 0;
    Fcb.SharedData.State = Connectionless ? SOCKET_STATE_BOUND : SOCKET_STATE_CONNECTED;
    KeInitializeMutex(&Fcb.Mutex, 0);
    SentBytes = Sends = 0;
}

static IO_STATUS_BLOCK
Transmit(NTSTATUS (NTAPI *Request)(PDEVICE_OBJECT, PIRP, PIO_STACK_LOCATION), PVOID Info, ULONG Length)
{
    LONG References = HostObjectReferences;
    ULONG Memory = HostPoolAllocations - HostPoolFrees, Completed = HostCompletedIrps;
    IO_STATUS_BLOCK Iosb = {{0}};
    PIO_STACK_LOCATION Stack;
    PIRP Irp = IoAllocateIrp(1, FALSE);

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &Socket;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
    Irp->AssociatedIrp.SystemBuffer = Info;
    Irp->RequestorMode = UserMode;
    Irp->UserIosb = &Iosb;
    HOST_CHECK(Request(&Device, Irp, Stack) == STATUS_PENDING);
    HOST_CHECK(HostCompletedIrps == Completed);
    ThreadRoutine(ThreadContext);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
    HOST_CHECK(HostObjectReferences == References && HostPoolAllocations - HostPoolFrees == Memory);
    return Iosb;
}
