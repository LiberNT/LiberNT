/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Socket endpoints for the Linux subsystem whose room, data and connections a test sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "subsystems/linux/lxcore/inet.c"
#include "waithost.h"

typedef struct _ENDPOINT
{
    FILE_OBJECT File;
    BOOLEAN Datagram;
    BOOLEAN Listening;
    BOOLEAN Connected;
    ULONG Room;        /* Bytes that can be sent */
    ULONG Ready;       /* Bytes that can be received */
    ULONG Packets;     /* Datagrams of four bytes */
    ULONG Source;      /* The address they come from */
    ULONG Connections; /* That nobody has accepted */
    ULONG Sequence;    /* Of the first one */
    ULONG StolenConnections; /* Accepted by somebody else once they have been shown */
    ULONG64 Sent;
    ULONG Disconnects;
    ULONG DisconnectType; /* Of the last one */
    PIRP Connect;
    PIRP Selects[8];
} ENDPOINT;

static ENDPOINT Endpoints[32];
static ULONG EndpointCount;
static pthread_mutex_t EndpointLock = PTHREAD_MUTEX_INITIALIZER;
static LX_INSTANCE Instance;
static LX_NS NetNs;
static LX_PROCESS Process;
static DRIVER_OBJECT AfdDriver;
static DEVICE_OBJECT AfdDevice = { .DriverObject = &AfdDriver, .StackSize = 1 };
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;

static ENDPOINT *
EndpointOf(HANDLE Handle)
{
    ULONG Index = HandleToUlong(Handle) / 4 - 1;

    HOST_CHECK(Index < EndpointCount);
    return &Endpoints[Index];
}

static ULONG
EventsOf(const ENDPOINT *Endpoint)
{
    ULONG Events = 0;

    if (Endpoint->Datagram)
        Events = AFD_EVENT_SEND | (Endpoint->Packets != 0 ? AFD_EVENT_RECEIVE : 0);
    else if (Endpoint->Listening)
        Events = Endpoint->Connections != 0 ? AFD_EVENT_ACCEPT : 0;
    else if (Endpoint->Connected)
        Events = (Endpoint->Room != 0 ? AFD_EVENT_SEND : 0) | (Endpoint->Ready != 0 ? AFD_EVENT_RECEIVE : 0);
    return Events;
}

/* Completes the requests that wait for what an endpoint has now */
static void
Notify(ENDPOINT *Endpoint)
{
    PAFD_POLL_INFO Info;
    ULONG Index, Events;
    PIRP Irp;

    do
    {
        Irp = NULL;
        pthread_mutex_lock(&EndpointLock);
        for (Index = 0; Irp == NULL && Index < RTL_NUMBER_OF(Endpoint->Selects); Index++)
        {
            if (Endpoint->Selects[Index] == NULL)
                continue;
            Info = Endpoint->Selects[Index]->AssociatedIrp.SystemBuffer;
            Events = Info->Handles[0].Events & EventsOf(Endpoint);
            if (Events == 0)
                continue;
            Irp = Endpoint->Selects[Index];
            Endpoint->Selects[Index] = NULL;
            Info->HandleCount = 1;
            Info->Handles[0].Events = Events;
        }
        pthread_mutex_unlock(&EndpointLock);
        if (Irp != NULL)
        {
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
        }
    } while (Irp != NULL);
}

static NTSTATUS NTAPI
AfdDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ENDPOINT *Endpoint = CONTAINING_RECORD(Stack->FileObject, ENDPOINT, File);
    ULONG Index;

    IoMarkIrpPending(Irp);
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_CONNECT)
    {
        HOST_CHECK(Endpoint->Connect == NULL);
        Endpoint->Connect = Irp;
        return STATUS_PENDING;
    }
    HOST_CHECK(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_SELECT);
    pthread_mutex_lock(&EndpointLock);
    for (Index = 0; Index < RTL_NUMBER_OF(Endpoint->Selects) && Endpoint->Selects[Index] != NULL; Index++)
        ;
    HOST_CHECK(Index < RTL_NUMBER_OF(Endpoint->Selects));
    Endpoint->Selects[Index] = Irp;
    pthread_mutex_unlock(&EndpointLock);
    Notify(Endpoint);
    return STATUS_PENDING;
}

VOID
ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue)
{
    Item->WorkerRoutine(Item->Parameter);
}

NTSTATUS NTAPI
ZwCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb, PLARGE_INTEGER Allocation,
             ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID EaBuffer, ULONG EaLength)
{
    PFILE_FULL_EA_INFORMATION Ea = EaBuffer;
    PAFD_CREATE_PACKET Packet = (PAFD_CREATE_PACKET)(Ea->EaName + AFD_PACKET_COMMAND_LENGTH + 1);
    ULONG Index = InterlockedIncrement((PLONG)&EndpointCount) - 1;

    HOST_CHECK(Index < RTL_NUMBER_OF(Endpoints));
    Endpoints[Index].Datagram = (Packet->EndpointFlags & AFD_ENDPOINT_CONNECTIONLESS) != 0;
    Endpoints[Index].File.DeviceObject = &AfdDevice;
    *Handle = ULongToHandle((Index + 1) * 4);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    EndpointOf(Handle);
    return STATUS_SUCCESS;
}

NTSTATUS
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    *Object = &EndpointOf(Handle)->File;
    return STATUS_SUCCESS;
}

LONG_PTR
ObfDereferenceObject(PVOID Object)
{
    return 1;
}

PDEVICE_OBJECT
IoGetRelatedDeviceObject(PFILE_OBJECT File)
{
    return &AfdDevice;
}

static NTSTATUS
Move(PULONG Available, ULONG Wanted, PIO_STATUS_BLOCK Iosb)
{
    NTSTATUS Status = STATUS_CANT_WAIT;

    pthread_mutex_lock(&EndpointLock);
    if (*Available != 0)
    {
        Iosb->Information = min(*Available, Wanted);
        *Available -= (ULONG)Iosb->Information;
        Status = STATUS_SUCCESS;
    }
    pthread_mutex_unlock(&EndpointLock);
    return Status;
}

NTSTATUS NTAPI
ZwDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, ULONG Code,
                      PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    ENDPOINT *Endpoint = EndpointOf(Handle);
    PAFD_RECEIVED_ACCEPT_DATA Shown = Output;
    PAFD_POLL_INFO Poll = Output;
    NTSTATUS Status = STATUS_SUCCESS;
    PAFD_RECV_INFO_UDP Datagram;

    switch (Code)
    {
        case IOCTL_AFD_SELECT:
            HOST_CHECK(Poll->HandleCount == 1 && !Poll->Timeout.QuadPart);
            Poll->HandleCount = (Poll->Handles[0].Events & EventsOf(Endpoint)) != 0;
            if (Poll->HandleCount)
                Poll->Handles[0] = (AFD_HANDLE){ Poll->Handles[0].Handle, Poll->Handles[0].Events & EventsOf(Endpoint), STATUS_SUCCESS };
            break;
        case IOCTL_AFD_START_LISTEN:
            Endpoint->Listening = TRUE;
            break;
        case IOCTL_AFD_WAIT_FOR_LISTEN:
            pthread_mutex_lock(&EndpointLock);
            Status = Endpoint->Connections != 0 ? STATUS_SUCCESS : STATUS_CANT_WAIT;
            Shown->SequenceNumber = Endpoint->Sequence;
            if (Endpoint->Connections != 0 && Endpoint->StolenConnections != 0)
            {
                Endpoint->StolenConnections--;
                Endpoint->Connections--;
                Endpoint->Sequence++;
            }
            pthread_mutex_unlock(&EndpointLock);
            break;
        case IOCTL_AFD_ACCEPT:
            pthread_mutex_lock(&EndpointLock);
            if (Endpoint->Connections != 0 && ((PAFD_ACCEPT_DATA)Input)->SequenceNumber == Endpoint->Sequence)
            {
                Endpoint->Connections--;
                Endpoint->Sequence++;
                EndpointOf(((PAFD_ACCEPT_DATA)Input)->ListenHandle)->Connected = TRUE;
            }
            else
            {
                Status = STATUS_UNSUCCESSFUL;
            }
            pthread_mutex_unlock(&EndpointLock);
            break;
        case IOCTL_AFD_SEND:
            Status = Move(&Endpoint->Room, ((PAFD_SEND_INFO)Input)->BufferArray[0].len, Iosb);
            Endpoint->Sent += Iosb->Information;
            break;
        case IOCTL_AFD_DISCONNECT:
            Endpoint->Disconnects++;
            Endpoint->DisconnectType = ((PAFD_DISCONNECT_INFO)Input)->DisconnectType;
            break;
        case IOCTL_AFD_RECV:
            Status = Move(&Endpoint->Ready, ((PAFD_RECV_INFO)Input)->BufferArray[0].len, Iosb);
            break;
        case IOCTL_AFD_RECV_DATAGRAM:
            Datagram = Input;
            Status = Move(&Endpoint->Packets, 1, Iosb);
            if (Status == STATUS_SUCCESS)
            {
                Endpoint->Packets += (Datagram->TdiFlags & TDI_RECEIVE_PEEK) != 0;
                Iosb->Information = min(Datagram->BufferArray[0].len, 4);
                if (Datagram->Address != NULL)
                    *(PLX_SOCKADDR_IN)Datagram->Address = (LX_SOCKADDR_IN){ LX_AF_INET, 7, Endpoint->Source };
            }
            break;
    }
    Iosb->Status = Status;
    return Status;
}

static void
PrepareAfd(void)
{
    AfdDriver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = AfdDispatch;
    LxInetInitialize();
    Instance.RefCount = 1;
    NetNs.RefCount = 1;
    Process.Instance = &Instance;
    Process.Ns[LxNsNet] = &NetNs;
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
}
