/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a written error log entry gives its driver and device references back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioerrlog.c"
#include <hostrt.h>

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static LONG DriverReferences, DeviceReferences;
static ULONG Requests;

static LONG *Counter(PVOID Object)
{
    HOST_CHECK(Object == &Driver || Object == &Device);
    return Object == &Driver ? &DriverReferences : &DeviceReferences;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return ++*Counter(Object); }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return --*Counter(Object); }

NTSTATUS NTAPI ZwConnectPort(PHANDLE PortHandle, PUNICODE_STRING PortName, PSECURITY_QUALITY_OF_SERVICE SecurityQos,
                             PPORT_VIEW ClientView, PREMOTE_PORT_VIEW ServerView, PULONG MaxMessageLength,
                             PVOID ConnectionInformation, PULONG ConnectionInformationLength)
{
    (void)PortName; (void)SecurityQos; (void)ClientView; (void)ServerView;
    (void)MaxMessageLength; (void)ConnectionInformation; (void)ConnectionInformationLength;
    *PortHandle = (HANDLE)(ULONG_PTR)0x10;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwRequestPort(HANDLE PortHandle, PPORT_MESSAGE LpcRequest)
{
    (void)PortHandle; (void)LpcRequest;
    HOST_CHECK(DriverReferences == 1);
    Requests++;
    return STATUS_SUCCESS;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    WorkItem->WorkerRoutine(WorkItem->Parameter);
}

static void Write(PVOID Object)
{
    PIO_ERROR_LOG_PACKET Packet = IoAllocateErrorLogEntry(Object, sizeof(IO_ERROR_LOG_PACKET));

    HOST_CHECK(Packet != NULL);
    IoWriteErrorLogEntry(Packet);
}

int main(void)
{
    PVOID Entry;

    Driver.Type = IO_TYPE_DRIVER;
    Device.Type = IO_TYPE_DEVICE;
    Device.DriverObject = &Driver;
    InitializeListHead(&IopErrorLogListHead);

    Entry = IoAllocateErrorLogEntry(&Device, sizeof(IO_ERROR_LOG_PACKET));
    HOST_CHECK(Entry != NULL && DriverReferences == 1 && DeviceReferences == 1);
    IoFreeErrorLogEntry(Entry);
    HOST_CHECK(DriverReferences == 0 && DeviceReferences == 0);

    Write(&Driver);
    HOST_CHECK(Requests == 1);
    HOST_CHECK_MSG(DriverReferences == 0, "%ld references to the driver were kept", (long)DriverReferences);
    DriverReferences = 0;

    Write(&Device);
    HOST_CHECK(Requests == 2);
    HOST_CHECK_MSG(DriverReferences == 0 && DeviceReferences == 0, "%ld references to the driver and %ld to the device were kept",
                   (long)DriverReferences, (long)DeviceReferences);
    HOST_CHECK(IopTotalLogSize == 0);
    return HOST_CHECK_DONE();
}
