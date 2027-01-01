/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Count synchronous statistics requests on the test miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define NDIS_MINIPORT_DRIVER 1
#define NDIS60_MINIPORT 1
#include <ntddk.h>
#include <ndis.h>
#include "NdisIfStatistics.h"

static KSPIN_LOCK SampleLock;
static HANDLE SampleThread;
static IF_STATS_COUNTS Counts;
static NDIS_HANDLE Control;
static LONG Active;
static NDIS_OID Oids[] =
{
    OID_GEN_STATISTICS, OID_GEN_XMIT_ERROR, OID_GEN_RCV_ERROR, OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK, OID_GEN_RCV_NO_BUFFER, OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_CURRENT_LOOKAHEAD, OID_802_3_MULTICAST_LIST
};

static NTSTATUS NTAPI
Sample(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Device);
    Irp->IoStatus.Information = 0;
    if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        if (Stack->Parameters.DeviceIoControl.IoControlCode != IF_STATS_SAMPLE)
            Status = STATUS_INVALID_DEVICE_REQUEST;
        else if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(Counts))
            Status = STATUS_BUFFER_TOO_SMALL;
        else
        {
            KeAcquireSpinLock(&SampleLock, &Irql);
            *(IF_STATS_COUNTS *)Irp->AssociatedIrp.SystemBuffer = Counts;
            RtlZeroMemory(&Counts, sizeof(Counts));
            SampleThread = PsGetCurrentThreadId();
            KeReleaseSpinLock(&SampleLock, Irql);
            Irp->IoStatus.Information = sizeof(Counts);
        }
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NDIS_STATUS
IfStatsStart(NDIS_HANDLE Driver, NDIS_HANDLE Adapter, PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General)
{
    static PDRIVER_DISPATCH Functions[IRP_MJ_MAXIMUM_FUNCTION + 1];
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KmNdisStats");
    UNICODE_STRING Link = RTL_CONSTANT_STRING(L"\\DosDevices\\KmNdisStats");
    NDIS_DEVICE_OBJECT_ATTRIBUTES Attributes = {0};
    PDEVICE_OBJECT Device;
    NDIS_STATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    General->SupportedOidList = Oids;
    General->SupportedOidListLength = sizeof(Oids);
    General->SupportedStatistics = NDIS_STATISTICS_GEN_STATISTICS_SUPPORTED |
        NDIS_STATISTICS_XMIT_ERROR_SUPPORTED | NDIS_STATISTICS_RCV_ERROR_SUPPORTED |
        NDIS_STATISTICS_XMIT_OK_SUPPORTED | NDIS_STATISTICS_RCV_OK_SUPPORTED;
    General->SupportedPacketFilters |= NDIS_PACKET_TYPE_BROADCAST | NDIS_PACKET_TYPE_MULTICAST;
    General->MaxMulticastListSize = 32;
    Status = NdisMSetMiniportAttributes(Adapter, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)General);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    if (InterlockedCompareExchange(&Active, 1, 0))
        return NDIS_STATUS_RESOURCES;
    KeInitializeSpinLock(&SampleLock);
    Functions[IRP_MJ_CREATE] = Functions[IRP_MJ_CLOSE] = Sample;
    Functions[IRP_MJ_CLEANUP] = Functions[IRP_MJ_DEVICE_CONTROL] = Sample;
    Attributes.Header.Type = NDIS_OBJECT_TYPE_DEVICE_OBJECT_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_DEVICE_OBJECT_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_DEVICE_OBJECT_ATTRIBUTES_REVISION_1;
    Attributes.DeviceName = &Name;
    Attributes.SymbolicName = &Link;
    Attributes.MajorFunctions = Functions;
    Status = NdisRegisterDeviceEx(Driver, &Attributes, &Device, &Control);
    if (Status != NDIS_STATUS_SUCCESS)
        InterlockedExchange(&Active, 0);
    return Status;
}

VOID
IfStatsStop(VOID)
{
    LONG Previous;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Control != NULL);
    NdisDeregisterDeviceEx(Control);
    Previous = InterlockedExchange(&Active, 0);
    ASSERT(Previous == 1);
}

NDIS_STATUS
IfStatsRequest(PNDIS_OID_REQUEST Request)
{
    NDIS_STATISTICS_INFO Statistics = {0};
    ULONG64 Value = 0;
    PVOID Data = &Value;
    ULONG Length = sizeof(Value);
    PULONG Counter;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Request != NULL);
    if (Request->RequestType == NdisRequestSetInformation)
    {
        switch (Request->DATA.SET_INFORMATION.Oid)
        {
            case OID_GEN_CURRENT_PACKET_FILTER:
            case OID_GEN_CURRENT_LOOKAHEAD:
            case OID_802_3_MULTICAST_LIST:
                Request->DATA.SET_INFORMATION.BytesRead = Request->DATA.SET_INFORMATION.InformationBufferLength;
                return NDIS_STATUS_SUCCESS;
            default:
                return NDIS_STATUS_NOT_SUPPORTED;
        }
    }
    if (Request->RequestType != NdisRequestQueryInformation && Request->RequestType != NdisRequestQueryStatistics)
        return NDIS_STATUS_NOT_SUPPORTED;
    switch (Request->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_GEN_STATISTICS:
            Counter = &Counts.Statistics;
            Statistics.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Statistics.Header.Revision = NDIS_STATISTICS_INFO_REVISION_1;
            Statistics.Header.Size = NDIS_SIZEOF_STATISTICS_INFO_REVISION_1;
            Statistics.SupportedStatistics = NDIS_STATISTICS_FLAGS_VALID_RCV_ERROR | NDIS_STATISTICS_FLAGS_VALID_XMIT_ERROR;
            Statistics.ifInErrors = IF_STATS_RX;
            Statistics.ifOutErrors = IF_STATS_TX;
            Data = &Statistics;
            Length = sizeof(Statistics);
            break;
        case OID_GEN_XMIT_ERROR:
            Counter = &Counts.XmitError;
            Value = IF_STATS_TX;
            break;
        case OID_GEN_RCV_ERROR:
            Counter = &Counts.RcvError;
            Value = IF_STATS_RX;
            break;
        case OID_GEN_XMIT_OK:
            Counter = &Counts.XmitOk;
            break;
        case OID_GEN_RCV_OK:
            Counter = &Counts.RcvOk;
            break;
        case OID_GEN_RCV_NO_BUFFER:
        case OID_GEN_BYTES_RCV:
        case OID_GEN_BYTES_XMIT:
        case OID_GEN_RCV_DISCARDS:
        case OID_GEN_XMIT_DISCARDS:
            Counter = &Counts.Other;
            break;
        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }

    KeAcquireSpinLock(&SampleLock, &Irql);
    if (SampleThread == PsGetCurrentThreadId())
        ++*Counter;
    else if (Counter == &Counts.Statistics)
        ++Counts.WorkerStatistics;
    else
        ++Counts.WorkerOther;
    KeReleaseSpinLock(&SampleLock, Irql);

    if (Data == &Value && Request->DATA.QUERY_INFORMATION.InformationBufferLength == sizeof(ULONG))
        Length = sizeof(ULONG);
    if (Request->DATA.QUERY_INFORMATION.InformationBufferLength < Length)
    {
        Request->DATA.QUERY_INFORMATION.BytesNeeded = Length;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }
    RtlCopyMemory(Request->DATA.QUERY_INFORMATION.InformationBuffer, Data, Length);
    Request->DATA.QUERY_INFORMATION.BytesWritten = Length;
    return NDIS_STATUS_SUCCESS;
}
