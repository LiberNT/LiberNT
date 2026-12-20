/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scan requests, BSS list and NDIS work items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

#define MRVL_SCAN_CHUNK         4
#define MRVL_SCAN_RESPONSE_SIZE (MRVL_FW_UPLD_SIZE)

static const MRVL_SCAN_CHANNEL MrvlScanChannels[] =
{
    { MRVL_SCAN_BAND_2GHZ, 1 }, { MRVL_SCAN_BAND_2GHZ, 2 }, { MRVL_SCAN_BAND_2GHZ, 3 },
    { MRVL_SCAN_BAND_2GHZ, 4 }, { MRVL_SCAN_BAND_2GHZ, 5 }, { MRVL_SCAN_BAND_2GHZ, 6 },
    { MRVL_SCAN_BAND_2GHZ, 7 }, { MRVL_SCAN_BAND_2GHZ, 8 }, { MRVL_SCAN_BAND_2GHZ, 9 },
    { MRVL_SCAN_BAND_2GHZ, 10 }, { MRVL_SCAN_BAND_2GHZ, 11 },
    { MRVL_SCAN_BAND_5GHZ, 36 }, { MRVL_SCAN_BAND_5GHZ, 40 }, { MRVL_SCAN_BAND_5GHZ, 44 },
    { MRVL_SCAN_BAND_5GHZ, 48 }, { MRVL_SCAN_BAND_5GHZ, 149 }, { MRVL_SCAN_BAND_5GHZ, 153 },
    { MRVL_SCAN_BAND_5GHZ, 157 }, { MRVL_SCAN_BAND_5GHZ, 161 }, { MRVL_SCAN_BAND_5GHZ, 165 },
};

VOID
MrvlIndicateDot11Status(
    _In_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS StatusCode,
    _In_reads_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize)
{
    NDIS_STATUS_INDICATION Indication;

    RtlZeroMemory(&Indication, sizeof(Indication));
    Indication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    Indication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    Indication.Header.Size = sizeof(Indication);
    Indication.SourceHandle = Adapter->MiniportAdapterHandle;
    Indication.StatusCode = StatusCode;
    Indication.StatusBuffer = Buffer;
    Indication.StatusBufferSize = BufferSize;
    NdisMIndicateStatusEx(Adapter->MiniportAdapterHandle, &Indication);
}

BOOLEAN
MrvlQueueWorkItem(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_IO_WORKITEM_ROUTINE Routine,
    _In_opt_ PVOID Context)
{
    NDIS_HANDLE WorkItem;
    KIRQL OldIrql;
    BOOLEAN Queue = FALSE;

    WorkItem = NdisAllocateIoWorkItem(Adapter->MiniportAdapterHandle);
    if (WorkItem == NULL)
    {
        return FALSE;
    }

    KeAcquireSpinLock(&Adapter->WorkItemLock, &OldIrql);
    if (InterlockedCompareExchange(&Adapter->Halting, 0, 0) == 0)
    {
        if (Adapter->WorkItemsPending++ == 0)
        {
            KeResetEvent(&Adapter->WorkItemsDrainedEvent);
        }
        Queue = TRUE;
    }
    KeReleaseSpinLock(&Adapter->WorkItemLock, OldIrql);

    if (Queue)
    {
        NdisQueueIoWorkItem(WorkItem, Routine, Context);
    }
    else
    {
        NdisFreeIoWorkItem(WorkItem);
    }
    return Queue;
}

VOID
MrvlCompleteWorkItem(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_HANDLE WorkItem)
{
    KIRQL OldIrql;

    NdisFreeIoWorkItem(WorkItem);

    KeAcquireSpinLock(&Adapter->WorkItemLock, &OldIrql);
    ASSERT(Adapter->WorkItemsPending > 0);
    if (--Adapter->WorkItemsPending == 0)
    {
        KeSetEvent(&Adapter->WorkItemsDrainedEvent, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&Adapter->WorkItemLock, OldIrql);
}

VOID
MrvlFlushBssList(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->BssCount = 0;
    NdisReleaseSpinLock(&Adapter->Lock);
}

static
VOID
MrvlMergeBss(
    _Inout_updates_(*Count) PMRVL_BSS_ENTRY List,
    _Inout_ PULONG Count,
    _In_ const MRVL_BSS_ENTRY *Entry)
{
    ULONG i;

    for (i = 0; i < *Count; i++)
    {
        if (RtlEqualMemory(List[i].Bssid, Entry->Bssid, MRVL_ADDRESS_LENGTH))
        {
            List[i] = *Entry;
            return;
        }
    }
    if (*Count < MRVL_BSS_MAX_ENTRIES)
    {
        List[(*Count)++] = *Entry;
    }
}

NTSTATUS
MrvlRunScan(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Out_ PULONG Count)
{
    PMRVL_BSS_ENTRY Found;
    PMRVL_BSS_ENTRY Chunk;
    PUCHAR Body;
    PUCHAR Response;
    ULONG FoundCount = 0;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *Count = 0;
    Found = MrvlAllocate(MRVL_BSS_MAX_ENTRIES * sizeof(*Found));
    Chunk = MrvlAllocate(MRVL_SCAN_MAX_RESULTS * sizeof(*Chunk));
    Body = MrvlAllocate(MRVL_CMD_MAX_BODY);
    Response = MrvlAllocate(MRVL_SCAN_RESPONSE_SIZE);
    if (Found == NULL || Chunk == NULL || Body == NULL || Response == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(MrvlScanChannels); Index += MRVL_SCAN_CHUNK)
    {
        ULONG ChannelCount = min(MRVL_SCAN_CHUNK, RTL_NUMBER_OF(MrvlScanChannels) - Index);
        ULONG BodyLength;
        ULONG ResponseLength;
        ULONG Parsed;
        ULONG i;

        if (InterlockedCompareExchange(&Adapter->Halting, 0, 0) != 0)
        {
            Status = STATUS_CANCELLED;
            goto Done;
        }

        Status = MrvlScanBuild(Body, MRVL_CMD_MAX_BODY, NULL, 0, &MrvlScanChannels[Index], ChannelCount, &BodyLength);
        if (NT_SUCCESS(Status))
        {
            Status = MrvlCmdExchange(Adapter, MRVL_CMD_802_11_SCAN, Body, BodyLength, Response, MRVL_SCAN_RESPONSE_SIZE, &ResponseLength);
        }
        if (NT_SUCCESS(Status))
        {
            Status = MrvlScanParse(Response, ResponseLength, MrvlScanChannels[Index].Number, Chunk, MRVL_SCAN_MAX_RESULTS, &Parsed);
        }
        if (!NT_SUCCESS(Status))
        {
            goto Done;
        }
        for (i = 0; i < Parsed; i++)
        {
            MrvlMergeBss(Found, &FoundCount, &Chunk[i]);
        }
    }

    NdisAcquireSpinLock(&Adapter->Lock);
    RtlCopyMemory(Adapter->Bss, Found, FoundCount * sizeof(*Found));
    Adapter->BssCount = FoundCount;
    NdisReleaseSpinLock(&Adapter->Lock);
    *Count = FoundCount;

Done:
    if (Found != NULL) MrvlFree(Found);
    if (Chunk != NULL) MrvlFree(Chunk);
    if (Body != NULL) MrvlFree(Body);
    if (Response != NULL) MrvlFree(Response);
    return Status;
}

static
VOID
MrvlScanComplete(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS ScanStatus)
{
    DOT11_STATUS_INDICATION Confirm;
    PNDIS_OID_REQUEST Request;

    NdisAcquireSpinLock(&Adapter->Lock);
    Request = Adapter->PendingScan;
    Adapter->PendingScan = NULL;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Request == NULL)
    {
        return;
    }

    RtlZeroMemory(&Confirm, sizeof(Confirm));
    Confirm.uStatusType = DOT11_STATUS_SCAN_CONFIRM;
    Confirm.ndisStatus = ScanStatus;
    MrvlIndicateDot11Status(Adapter, NDIS_STATUS_DOT11_SCAN_CONFIRM, &Confirm, sizeof(Confirm));
    NdisMOidRequestComplete(Adapter->MiniportAdapterHandle, Request, ScanStatus);
}

static
VOID
NTAPI
MrvlScanWorker(
    _In_ PVOID WorkItemContext,
    _In_ NDIS_HANDLE NdisIoWorkItemHandle)
{
    PMRVL_ADAPTER Adapter = WorkItemContext;
    ULONG Count;
    NTSTATUS Status;

    Status = MrvlRunScan(Adapter, &Count);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: scan failed (0x%08lx)\n", Status);
    }
    else
    {
        DPRINT("MRVL: scan found %lu networks\n", Count);
    }

    MrvlScanComplete(Adapter, NT_SUCCESS(Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE);
    MrvlCompleteWorkItem(Adapter, NdisIoWorkItemHandle);
}

PMRVL_BSS_ENTRY
MrvlFindBss(
    _In_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(SsidLength) const UCHAR *Ssid,
    _In_ ULONG SsidLength,
    _In_opt_ const UCHAR *Bssid,
    _Out_ PMRVL_BSS_ENTRY Copy)
{
    PMRVL_BSS_ENTRY Best = NULL;
    ULONG i;

    ASSERT(Copy != NULL);

    NdisAcquireSpinLock(&Adapter->Lock);
    for (i = 0; i < Adapter->BssCount; i++)
    {
        PMRVL_BSS_ENTRY Entry = &Adapter->Bss[i];

        if (Entry->SsidLength != SsidLength ||
            !RtlEqualMemory(Entry->Ssid, Ssid, SsidLength) ||
            (Bssid != NULL && !RtlEqualMemory(Entry->Bssid, Bssid, MRVL_ADDRESS_LENGTH)))
        {
            continue;
        }
        if (Best == NULL || Entry->RssiDbm > Best->RssiDbm)
        {
            Best = Entry;
        }
    }
    if (Best != NULL)
    {
        *Copy = *Best;
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    return Best != NULL ? Copy : NULL;
}

NDIS_STATUS
MrvlOidScanRequest(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNDIS_OID_REQUEST Request)
{
    ULONG Minimum = FIELD_OFFSET(DOT11_SCAN_REQUEST_V2, ucBuffer);

    if (Request->DATA.SET_INFORMATION.InformationBufferLength < Minimum)
    {
        Request->DATA.SET_INFORMATION.BytesNeeded = Minimum;
        return NDIS_STATUS_INVALID_LENGTH;
    }
    Request->DATA.SET_INFORMATION.BytesRead = Request->DATA.SET_INFORMATION.InformationBufferLength;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->PendingScan != NULL)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_DOT11_MEDIA_IN_USE;
    }
    Adapter->PendingScan = Request;
    NdisReleaseSpinLock(&Adapter->Lock);

    /* TODO: honour the SSID list, channel list and scan type of DOT11_SCAN_REQUEST_V2; every scan is a broadcast scan of the fixed channel list */
    if (!MrvlQueueWorkItem(Adapter, MrvlScanWorker, Adapter))
    {
        NdisAcquireSpinLock(&Adapter->Lock);
        Adapter->PendingScan = NULL;
        NdisReleaseSpinLock(&Adapter->Lock);
        return NDIS_STATUS_NOT_ACCEPTED;
    }
    return NDIS_STATUS_PENDING;
}

VOID
MrvlCancelScan(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PVOID RequestId)
{
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(RequestId);

    /* FIXME: a scan in flight cannot be aborted; the firmware command runs to completion */
}

static
ULONG
MrvlChannelToFrequency(
    _In_ UCHAR Channel)
{
    if (Channel == 14)
    {
        return 2484;
    }
    if (Channel < 14)
    {
        return 2407 + 5UL * Channel;
    }
    return 5000 + 5UL * Channel;
}

NDIS_STATUS
MrvlOidEnumBssList(
    _In_ PMRVL_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    PUCHAR Buffer = Request->DATA.METHOD_INFORMATION.InformationBuffer;
    ULONG BufferLength = Request->DATA.METHOD_INFORMATION.OutputBufferLength;
    PDOT11_BYTE_ARRAY ByteArray;
    PUCHAR Cursor;
    ULONG PayloadSize = 0;
    ULONG TotalSize;
    ULONG64 Now;
    ULONG i;

    Request->DATA.METHOD_INFORMATION.BytesWritten = 0;
    Request->DATA.METHOD_INFORMATION.BytesNeeded = 0;
    Request->DATA.METHOD_INFORMATION.BytesRead = 0;

    NdisAcquireSpinLock(&Adapter->Lock);
    for (i = 0; i < Adapter->BssCount; i++)
    {
        PayloadSize += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + Adapter->Bss[i].IeLength;
    }
    TotalSize = FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer) + PayloadSize;

    if (Buffer == NULL || BufferLength < TotalSize)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        Request->DATA.METHOD_INFORMATION.BytesNeeded = TotalSize;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }

    ByteArray = (PDOT11_BYTE_ARRAY)Buffer;
    RtlZeroMemory(ByteArray, FIELD_OFFSET(DOT11_BYTE_ARRAY, ucBuffer));
    ByteArray->Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    ByteArray->Header.Revision = DOT11_BSS_ENTRY_BYTE_ARRAY_REVISION_1;
    ByteArray->Header.Size = sizeof(DOT11_BYTE_ARRAY);
    ByteArray->uNumOfBytes = PayloadSize;
    ByteArray->uTotalNumOfBytes = PayloadSize;

    Now = (ULONG64)KeQueryInterruptTime();
    Cursor = ByteArray->ucBuffer;
    for (i = 0; i < Adapter->BssCount; i++)
    {
        PMRVL_BSS_ENTRY Src = &Adapter->Bss[i];
        PDOT11_BSS_ENTRY Entry = (PDOT11_BSS_ENTRY)Cursor;

        RtlZeroMemory(Entry, FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer));
        Entry->PhySpecificInfo.uChCenterFrequency = MrvlChannelToFrequency(Src->Channel);
        RtlCopyMemory(Entry->dot11BSSID, Src->Bssid, MRVL_ADDRESS_LENGTH);
        Entry->dot11BSSType = (Src->Capability & 0x0002) ? dot11_BSS_type_independent : dot11_BSS_type_infrastructure;
        Entry->lRSSI = Src->RssiDbm;
        Entry->uLinkQuality = (Src->RssiDbm >= -50) ? 100 : (Src->RssiDbm <= -100) ? 0 : (ULONG)(2 * (Src->RssiDbm + 100));
        Entry->bInRegDomain = TRUE;
        Entry->usBeaconPeriod = Src->BeaconPeriod;
        Entry->ullTimestamp = Src->Timestamp;
        Entry->ullHostTimestamp = Now;
        Entry->usCapabilityInformation = Src->Capability;
        Entry->uBufferLength = Src->IeLength;
        RtlCopyMemory(Entry->ucBuffer, Src->Ie, Src->IeLength);
        Cursor += FIELD_OFFSET(DOT11_BSS_ENTRY, ucBuffer) + Src->IeLength;
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    ASSERT((ULONG)(Cursor - Buffer) == TotalSize);
    Request->DATA.METHOD_INFORMATION.BytesRead = Request->DATA.METHOD_INFORMATION.InputBufferLength;
    Request->DATA.METHOD_INFORMATION.BytesWritten = TotalSize;
    return NDIS_STATUS_SUCCESS;
}
