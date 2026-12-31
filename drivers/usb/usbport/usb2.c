/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Bus time that periodic endpoints reserve on USB 2.0 controllers
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 5.7.4: periodic transfers get 80% of a microframe, which has 7500 bytes, and here a little more */
#define USB2_MICROFRAME_LIMIT 7000
#define USB2_CONTROLLER_DELAY 100

/*
 * USB 2.0, 11.18.1: a full speed bus moves at most 188 bytes in a microframe, and periodic transfers get 90% of a frame,
 * 1157 bytes without the stuffed bits. The first bytes pass until the hub has repeated the start of the frame.
 */
#define USB2_TT_MICROFRAME_BYTES 188
#define USB2_TT_FRAME_LIMIT 1157
#define USB2_TT_FRAME_START 36
#define USB2_TT_DELAY 1

/* USB 2.0, 11.18.4 */
#define USB2_TT_MAX_START_SPLITS 16
#define USB2_COMPLETE_SPLITS 3
#define USB2_COMPLETE_SPLIT_DISTANCE 2

/* Token, handshake and the gaps between the packets of a split transaction, in bytes at high speed */
#define USB2_START_SPLIT_OUT 58
#define USB2_START_SPLIT_IN 39
#define USB2_COMPLETE_SPLIT_OUT 36
#define USB2_COMPLETE_SPLIT_IN 38

static
ULONG
USB2_AddStuffedBits(
    _In_ ULONG Bytes)
{
    return Bytes + Bytes / 16;
}

static
BOOLEAN
USB2_IsHighSpeed(
    _In_ PUSB2_TT_ENDPOINT TtEndpoint)
{
    return TtEndpoint->Endpoint->EndpointProperties.DeviceSpeed == UsbHighSpeed;
}

/* A frame has the endpoints with the longest period first, the others would leave gaps in some of their frames */
static
BOOLEAN
USB2_IsBehind(
    _In_ PUSB2_TT_ENDPOINT TtEndpoint,
    _In_ PUSB2_TT_ENDPOINT Other)
{
    if (TtEndpoint->Place.Period != Other->Place.Period)
        return TtEndpoint->Place.Period < Other->Place.Period;

    return TtEndpoint->Place.Turn > Other->Place.Turn;
}

static
PUSB2_TT_ENDPOINT
USB2_GetNextEndpoint(
    _In_ PUSB2_TT Tt,
    _In_opt_ PUSB2_TT_ENDPOINT Previous)
{
    PUSB2_TT_ENDPOINT Next = NULL;
    PUSB2_TT_ENDPOINT TtEndpoint;
    PLIST_ENTRY Entry;

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        if ((!Previous || USB2_IsBehind(TtEndpoint, Previous)) && (!Next || USB2_IsBehind(Next, TtEndpoint)))
            Next = TtEndpoint;
    }

    return Next;
}

/* An endpoint starts at the same time in all of its frames */
static
BOOLEAN
USB2_LayOutFrames(
    _Inout_ PUSB2_TT Tt)
{
    PUSB2_TT_ENDPOINT TtEndpoint = NULL;
    ULONG End[USB2_FRAMES];
    ULONG Start;
    ULONG Frame;

    for (Frame = 0; Frame < USB2_FRAMES; Frame++)
        End[Frame] = USB2_TT_FRAME_START;

    while ((TtEndpoint = USB2_GetNextEndpoint(Tt, TtEndpoint)) != NULL)
    {
        Start = 0;
        for (Frame = TtEndpoint->Place.Frame; Frame < USB2_FRAMES; Frame += TtEndpoint->Place.Period)
            Start = max(Start, End[Frame]);

        if (Start + TtEndpoint->BusTime > USB2_TT_FRAME_LIMIT)
            return FALSE;

        for (Frame = TtEndpoint->Place.Frame; Frame < USB2_FRAMES; Frame += TtEndpoint->Place.Period)
            End[Frame] = Start + TtEndpoint->BusTime;

        TtEndpoint->Place.Microframe = (UCHAR)(Start / USB2_TT_MICROFRAME_BYTES);
    }

    return TRUE;
}

static
VOID
USB2_AddSplits(
    _Inout_ PUSB2_TT Tt,
    _In_ PUSB2_TT_ENDPOINT TtEndpoint,
    _In_ ULONG Frame)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &TtEndpoint->Endpoint->EndpointProperties;
    BOOLEAN IsOut = Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT;
    ULONG Data = min(USB2_AddStuffedBits(Properties->TotalMaxPacketSize), USB2_TT_MICROFRAME_BYTES);
    ULONG CompleteSplits = USB2_COMPLETE_SPLITS;
    ULONG Microframe;
    ULONG Index;

    /* USB 2.0, 11.18.4: a transaction in the last microframe that can have one needs one less */
    if (TtEndpoint->Place.Microframe == 6)
        CompleteSplits--;

    /* The frames of the bus start one microframe later than those of the controller */
    Microframe = Frame * USB2_MICROFRAMES + TtEndpoint->Place.Microframe + USB2_SCHEDULE_LENGTH - 1;

    Index = Microframe % USB2_SCHEDULE_LENGTH;
    Tt->StartSplits[Index]++;
    Tt->SplitTime[Index] += USB2_CONTROLLER_DELAY + (IsOut ? USB2_START_SPLIT_OUT + Data : USB2_START_SPLIT_IN);

    Microframe += USB2_COMPLETE_SPLIT_DISTANCE;
    for (; CompleteSplits; CompleteSplits--, Microframe++)
    {
        Index = Microframe % USB2_SCHEDULE_LENGTH;
        Tt->SplitTime[Index] += USB2_CONTROLLER_DELAY + (IsOut ? USB2_COMPLETE_SPLIT_OUT : USB2_COMPLETE_SPLIT_IN);
        if (!IsOut)
            Tt->ReplyTime[Index] += (USHORT)Data;
    }
}

static
BOOLEAN
USB2_BookSplits(
    _Inout_ PUSB2_TT Tt)
{
    PUSHORT BusTime = Tt->HcExtension->BusTime;
    PUSB2_TT_ENDPOINT TtEndpoint;
    BOOLEAN IsRoom = TRUE;
    PLIST_ENTRY Entry;
    ULONG Frame;
    ULONG Index;

    for (Index = 0; Index < USB2_SCHEDULE_LENGTH; Index++)
        BusTime[Index] -= Tt->SplitTime[Index];

    RtlZeroMemory(Tt->SplitTime, sizeof(Tt->SplitTime));
    RtlZeroMemory(Tt->ReplyTime, sizeof(Tt->ReplyTime));
    RtlZeroMemory(Tt->StartSplits, sizeof(Tt->StartSplits));

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        for (Frame = TtEndpoint->Place.Frame; Frame < USB2_FRAMES; Frame += TtEndpoint->Place.Period)
            USB2_AddSplits(Tt, TtEndpoint, Frame);
    }

    for (Index = 0; Index < USB2_SCHEDULE_LENGTH; Index++)
    {
        /* However many ask for it, the translator has no more data than its bus can bring */
        Tt->SplitTime[Index] += min(Tt->ReplyTime[Index], USB2_TT_MICROFRAME_BYTES);
        BusTime[Index] += Tt->SplitTime[Index];

        if (BusTime[Index] > USB2_MICROFRAME_LIMIT || Tt->StartSplits[Index] > USB2_TT_MAX_START_SPLITS)
            IsRoom = FALSE;
    }

    return IsRoom;
}

/*
 * The controller looks at an endpoint in the frames of the endpoint only. When the last complete split is in the frame
 * after that, the endpoint has to be in every frame.
 */
static
BOOLEAN
USB2_NeedsEveryFrame(
    _In_ PUSB2_TT_ENDPOINT TtEndpoint)
{
    ULONG LastSplit = TtEndpoint->Place.Microframe + USB2_COMPLETE_SPLIT_DISTANCE + USB2_COMPLETE_SPLITS - 1;

    return TtEndpoint->Place.Period > 1 && LastSplit >= USB2_MICROFRAMES;
}

static
BOOLEAN
USB2_FindRoom(
    _Inout_ PUSB2_TT Tt,
    _In_ PUSB2_TT_ENDPOINT NewEndpoint)
{
    PUSB2_TT_ENDPOINT TtEndpoint;

    while (USB2_LayOutFrames(Tt) && USB2_BookSplits(Tt))
    {
        TtEndpoint = NewEndpoint;
        if (!USB2_NeedsEveryFrame(TtEndpoint))
        {
            TtEndpoint = NULL;
            while ((TtEndpoint = USB2_GetNextEndpoint(Tt, TtEndpoint)) != NULL && !USB2_NeedsEveryFrame(TtEndpoint))
                ;
        }

        if (!TtEndpoint)
            return TRUE;

        TtEndpoint->Place.Period = 1;
        TtEndpoint->Place.Frame = 0;
        TtEndpoint->Place.Turn = Tt->NextTurn++;
    }

    return FALSE;
}

static
UCHAR
USB2_ChooseFrame(
    _In_ PUSB2_TT Tt,
    _In_ ULONG Period)
{
    ULONG BusTime[USB2_FRAMES] = { 0 };
    PUSB2_TT_ENDPOINT TtEndpoint;
    PLIST_ENTRY Entry;
    ULONG Best = 0;
    ULONG Frame;

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        for (Frame = TtEndpoint->Place.Frame; Frame < USB2_FRAMES; Frame += TtEndpoint->Place.Period)
            BusTime[Frame] += TtEndpoint->BusTime;
    }

    for (Frame = 1; Frame < Period; Frame++)
    {
        if (BusTime[Frame] < BusTime[Best])
            Best = Frame;
    }

    return (UCHAR)Best;
}

static
VOID
USB2_SavePlaces(
    _In_ PUSB2_TT Tt)
{
    PUSB2_TT_ENDPOINT TtEndpoint;
    PLIST_ENTRY Entry;

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        TtEndpoint->OldPlace = TtEndpoint->Place;
    }
}

static
VOID
USB2_RestorePlaces(
    _Inout_ PUSB2_TT Tt)
{
    PUSB2_TT_ENDPOINT TtEndpoint;
    PLIST_ENTRY Entry;

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        TtEndpoint->Place = TtEndpoint->OldPlace;
    }

    USB2_BookSplits(Tt);
}

static
BOOLEAN
USB2_AddToTt(
    _Inout_ PUSB2_TT Tt,
    _Inout_ PUSB2_TT_ENDPOINT NewEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &NewEndpoint->Endpoint->EndpointProperties;

    /* TODO: isochronous endpoints of full speed devices */
    if (Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
        return FALSE;

    NewEndpoint->BusTime = Properties->TotalMaxPacketSize + (USHORT)USBPORT_GetOverhead(Properties);
    if (Properties->DeviceSpeed == UsbLowSpeed)
    {
        /* Eight bit times for one, and the preamble that opens the ports of the hubs for them */
        NewEndpoint->BusTime = NewEndpoint->BusTime * 8 + 13;
    }
    NewEndpoint->BusTime += USB2_TT_DELAY;

    USB2_SavePlaces(Tt);

    NewEndpoint->Place.Period = Properties->Period;
    NewEndpoint->Place.Frame = USB2_ChooseFrame(Tt, Properties->Period);
    NewEndpoint->Place.Turn = Tt->NextTurn++;
    InsertTailList(&Tt->EndpointList, &NewEndpoint->TtLink);

    if (USB2_FindRoom(Tt, NewEndpoint))
        return TRUE;

    RemoveEntryList(&NewEndpoint->TtLink);
    USB2_RestorePlaces(Tt);
    return FALSE;
}

static
BOOLEAN
USB2_AddHighSpeed(
    _Inout_ PUSB2_HC_EXTENSION HcExtension,
    _Inout_ PUSB2_TT_ENDPOINT TtEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &TtEndpoint->Endpoint->EndpointProperties;
    PUSHORT BusTime = HcExtension->BusTime;
    ULONG Best = 0;
    ULONG Index;

    for (Index = 1; Index < Properties->Period; Index++)
    {
        if (BusTime[Index] < BusTime[Best])
            Best = Index;
    }

    TtEndpoint->BusTime = (USHORT)(USB2_CONTROLLER_DELAY + USBPORT_GetOverhead(Properties) +
                                   USB2_AddStuffedBits(Properties->TotalMaxPacketSize));

    for (Index = Best; Index < USB2_SCHEDULE_LENGTH; Index += Properties->Period)
    {
        if (BusTime[Index] + TtEndpoint->BusTime > USB2_MICROFRAME_LIMIT)
            return FALSE;
    }

    for (Index = Best; Index < USB2_SCHEDULE_LENGTH; Index += Properties->Period)
        BusTime[Index] += TtEndpoint->BusTime;

    TtEndpoint->Place.Period = Properties->Period;
    TtEndpoint->Place.Frame = (UCHAR)(Best / USB2_MICROFRAMES);
    TtEndpoint->Place.Microframe = Best % USB2_MICROFRAMES;
    return TRUE;
}

/* The busiest microframe tells how much of a frame is used */
static
VOID
USB2_UpdateBandwidth(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSB2_HC_EXTENSION HcExtension = FdoExtension->Usb2Extension;
    ULONG Frame;
    ULONG Index;
    ULONG Used;

    for (Frame = 0; Frame < USB2_FRAMES; Frame++)
    {
        Used = 0;
        for (Index = 0; Index < USB2_MICROFRAMES; Index++)
            Used = max(Used, HcExtension->BusTime[Frame * USB2_MICROFRAMES + Index]);

        FdoExtension->Bandwidth[Frame] += HcExtension->UsedBandwidth[Frame];
        HcExtension->UsedBandwidth[Frame] = min(Used * 8 * USB2_MICROFRAMES, FdoExtension->Bandwidth[Frame]);
        FdoExtension->Bandwidth[Frame] -= HcExtension->UsedBandwidth[Frame];
    }
}

static
VOID
USB2_SetProperties(
    _In_ PUSB2_TT_ENDPOINT TtEndpoint)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &TtEndpoint->Endpoint->EndpointProperties;
    ULONG CompleteMask = 0;

    if (!USB2_IsHighSpeed(TtEndpoint))
    {
        CompleteMask = ((1 << USB2_COMPLETE_SPLITS) - 1) << (TtEndpoint->Place.Microframe + USB2_COMPLETE_SPLIT_DISTANCE);
        CompleteMask |= CompleteMask >> USB2_MICROFRAMES;
    }

    Properties->Period = TtEndpoint->Place.Period;
    Properties->ScheduleOffset = TtEndpoint->Place.Frame;
    Properties->InterruptScheduleMask = (UCHAR)(1 << TtEndpoint->Place.Microframe);
    Properties->SplitCompletionMask = (UCHAR)CompleteMask;
    Properties->UsbBandwidth = TtEndpoint->BusTime * 8;
}

static
VOID
USB2_MoveEndpoints(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSB2_TT Tt,
    _In_ BOOLEAN IsToOtherFrames)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    PUSB2_TT_ENDPOINT TtEndpoint;
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsInSameFrames;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    for (Entry = Tt->EndpointList.Flink; Entry != &Tt->EndpointList; Entry = Entry->Flink)
    {
        TtEndpoint = CONTAINING_RECORD(Entry, USB2_TT_ENDPOINT, TtLink);
        Endpoint = TtEndpoint->Endpoint;
        Properties = &Endpoint->EndpointProperties;

        IsInSameFrames = Properties->Period == TtEndpoint->Place.Period &&
                         Properties->ScheduleOffset == TtEndpoint->Place.Frame;

        if (IsInSameFrames == IsToOtherFrames ||
            (IsInSameFrames && Properties->InterruptScheduleMask == 1 << TtEndpoint->Place.Microframe))
        {
            continue;
        }

        KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &Endpoint->EndpointOldIrql);
        USB2_SetProperties(TtEndpoint);

        KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
        FdoExtension->MiniPortInterface->Packet.RebalanceEndpoint(FdoExtension->MiniPortExt, Properties, Endpoint + 1);
        KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

        KeReleaseSpinLock(&Endpoint->EndpointSpinLock, Endpoint->EndpointOldIrql);
    }
}

/* The caller holds DeviceSemaphore, or is the only one who knows the bus */
BOOLEAN
NTAPI
USBPORT_AllocateBandwidthUSB2(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSB2_HC_EXTENSION HcExtension = FdoExtension->Usb2Extension;
    PUSB2_TT_ENDPOINT TtEndpoint = Endpoint->TtEndpoint;
    PUSB2_TT Tt = &HcExtension->HcTt;
    BOOLEAN IsHighSpeed = Endpoint->EndpointProperties.DeviceSpeed == UsbHighSpeed;

    if (!USBPORT_IsPeriodicEndpoint(Endpoint) || (Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0))
        return TRUE;

    if (!IsHighSpeed)
    {
        if (Endpoint->TtExtension)
            Tt = &Endpoint->TtExtension->Tt;
        else if (!(FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2_DIRECT_FSLS))
            return FALSE;
    }

    TtEndpoint->Endpoint = Endpoint;

    if (IsHighSpeed ? !USB2_AddHighSpeed(HcExtension, TtEndpoint) : !USB2_AddToTt(Tt, TtEndpoint))
        return FALSE;

    TtEndpoint->Tt = Tt;
    USB2_SetProperties(TtEndpoint);
    USB2_MoveEndpoints(FdoExtension, Tt, TRUE);
    USB2_MoveEndpoints(FdoExtension, Tt, FALSE);
    USB2_UpdateBandwidth(FdoExtension);

    return TRUE;
}

/* The caller holds DeviceSemaphore, or is the only one who knows the bus */
VOID
NTAPI
USBPORT_FreeBandwidthUSB2(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSB2_TT_ENDPOINT TtEndpoint = Endpoint->TtEndpoint;
    PUSB2_TT Tt = TtEndpoint->Tt;
    ULONG Index;

    if (!Tt)
        return;

    TtEndpoint->Tt = NULL;

    if (USB2_IsHighSpeed(TtEndpoint))
    {
        Index = TtEndpoint->Place.Frame * USB2_MICROFRAMES + TtEndpoint->Place.Microframe;
        for (; Index < USB2_SCHEDULE_LENGTH; Index += TtEndpoint->Place.Period)
            Tt->HcExtension->BusTime[Index] -= TtEndpoint->BusTime;
    }
    else
    {
        USB2_SavePlaces(Tt);
        RemoveEntryList(&TtEndpoint->TtLink);

        /* The others move up, unless the high speed bus has no time for them there */
        if (!USB2_LayOutFrames(Tt) || !USB2_BookSplits(Tt))
            USB2_RestorePlaces(Tt);

        USB2_MoveEndpoints(FdoExtension, Tt, TRUE);
        USB2_MoveEndpoints(FdoExtension, Tt, FALSE);
    }

    USB2_UpdateBandwidth(FdoExtension);
}

VOID
NTAPI
USB2_InitTT(
    _In_ PUSB2_HC_EXTENSION HcExtension,
    _Out_ PUSB2_TT Tt)
{
    RtlZeroMemory(Tt, sizeof(*Tt));
    Tt->HcExtension = HcExtension;
    InitializeListHead(&Tt->EndpointList);
}

VOID
NTAPI
USB2_InitController(
    _Out_ PUSB2_HC_EXTENSION HcExtension)
{
    RtlZeroMemory(HcExtension, sizeof(*HcExtension));
    USB2_InitTT(HcExtension, &HcExtension->HcTt);
}
