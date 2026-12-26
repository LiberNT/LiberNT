/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise echo cancellation and path MTU errors through the driver request handler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "precomp.h"
#include <icmp.h>
#include <dispatch.h>
#include <psdk/ipexport.h>

static ADDRESS_FILE EchoAddress;
static BOOLEAN CancelSend;
static PIRP EchoIrp;
static ULONG EchoCloses;

NTSTATUS
FileOpenAddress(PTDI_REQUEST Request, PTA_IP_ADDRESS List, USHORT Protocol, BOOLEAN Raw, BOOLEAN Shared, BOOLEAN Exclusive, PVOID Options)
{
    RtlZeroMemory(&EchoAddress, sizeof(EchoAddress));
    EchoAddress.RefCount = 1;
    Request->Handle.AddressHandle = &EchoAddress;
    return ExInitializeResourceLite(&EchoAddress.Resource);
}

NTSTATUS
FileCloseAddress(PTDI_REQUEST Request)
{
    ++EchoCloses;
    return ExDeleteResourceLite(&EchoAddress.Resource);
}

NTSTATUS
ICMPSendDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Info, PCHAR Bytes, ULONG Size, PULONG Sent)
{
    ok(File->DF && Size + sizeof(IPv4_HEADER) == 1300, "DF %u payload %lu\n", File->DF, Size);
    if (CancelSend)
    {
        BOOLEAN Cancelled = IoCancelIrp(EchoIrp);

        ok(Cancelled, "cancel did not own echo\n");
    }
    return STATUS_INVALID_BUFFER_SIZE;
}

NTSTATUS
IRPFinish(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    KeSetEvent(Irp->UserEvent, IO_NO_INCREMENT, FALSE);
    return Status;
}

VOID
CheckEchoCompletion(PDEVICE_OBJECT Device)
{
    ULONG i;

    for (i = 0; i != 2; ++i)
    {
        KEVENT Done;
        PIO_STACK_LOCATION Stack;
        ULONG Length = sizeof(ICMP_ECHO_REPLY) + 1300;
        PICMP_ECHO_REQUEST Data = ExAllocatePoolZero(NonPagedPool, Length, 'cEKM');
        PICMP_ECHO_REPLY Reply = (PVOID)Data;
        NTSTATUS Status;

        EchoIrp = IoAllocateIrp(1, FALSE);
        ok(Data && EchoIrp, "echo request allocation\n");
        if (!Data || !EchoIrp)
        {
            if (EchoIrp)
                IoFreeIrp(EchoIrp);
            if (Data)
                ExFreePoolWithTag(Data, 'cEKM');
            return;
        }
        EchoCloses = 0;
        CancelSend = i != 0;
        KeInitializeEvent(&Done, NotificationEvent, FALSE);
        IoSetNextIrpStackLocation(EchoIrp);
        Stack = IoGetCurrentIrpStackLocation(EchoIrp);
        Stack->DeviceObject = Device;
        Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
        EchoIrp->UserEvent = &Done;
        EchoIrp->AssociatedIrp.SystemBuffer = Data;
        EchoIrp->UserBuffer = Data;
        EchoIrp->Tail.Overlay.DriverContext[0] = &Done;
        Data->Address = DH2N(0xc0000251);
        Data->Timeout = MAXULONG;
        Data->HasOptions = TRUE;
        Data->Flags = IP_FLAG_DF;
        Data->Ttl = 64;
        Data->DataOffset = sizeof(*Data);
        Data->DataSize = 1300 - sizeof(ICMP_HEADER) - sizeof(IPv4_HEADER);
        Status = DispEchoRequest(Device, EchoIrp, Stack);
        ok(Status == STATUS_PENDING, "submit %08lx\n", Status);
        if (Status == STATUS_PENDING)
            KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        ok(EchoCloses == 1 && EchoIrp->Tail.Overlay.DriverContext[0] == &Done, "echo closes %lu\n", EchoCloses);
        if (CancelSend)
            ok(EchoIrp->IoStatus.Status == STATUS_CANCELLED && !EchoIrp->IoStatus.Information, "cancel returned %08lx\n", EchoIrp->IoStatus.Status);
        else
            ok(EchoIrp->IoStatus.Status == STATUS_SUCCESS && EchoIrp->IoStatus.Information == sizeof(*Reply) &&
               Reply->Status == IP_PACKET_TOO_BIG && !Reply->Reserved, "DF send returned %08lx, IP status %lu\n", EchoIrp->IoStatus.Status, Reply->Status);
        IoFreeIrp(EchoIrp);
        ExFreePoolWithTag(Data, 'cEKM');
    }
}
