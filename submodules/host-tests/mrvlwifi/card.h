/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The whole Marvell miniport above a model of the card at the SD bus and of NDIS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/network/dd/mrvlwifi/sdio.c"
#include "drivers/network/dd/mrvlwifi/port.c"
#include "drivers/network/dd/mrvlwifi/cmd.c"
#include "drivers/network/dd/mrvlwifi/fwdl.c"
#include "drivers/network/dd/mrvlwifi/frame.c"
#include "drivers/network/dd/mrvlwifi/key.c"
#include "drivers/network/dd/mrvlwifi/reorder.c"
#include "drivers/network/dd/mrvlwifi/ps.c"
#include "drivers/network/dd/mrvlwifi/scan.c"
#include "drivers/network/dd/mrvlwifi/assoc.c"
#include "drivers/network/dd/mrvlwifi/bss.c"
#include "drivers/network/dd/mrvlwifi/conn.c"
#include "drivers/network/dd/mrvlwifi/oid.c"
#include "drivers/network/dd/mrvlwifi/chip.c"
#include "drivers/network/dd/mrvlwifi/io.c"
#include "drivers/network/dd/mrvlwifi/mrvlwifi.c"
#include <hostrt.h>

#define CARD_IO_PORT    0x8000U
#define CARD_MAX_READS  64
#define CARD_MAX_CONTROL 8

static const UCHAR CardBssid[MRVL_ADDRESS_LENGTH] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR CardStation[MRVL_ADDRESS_LENGTH] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };
static const UCHAR CardPeer[MRVL_ADDRESS_LENGTH] = { 0x02, 0xBB, 0xCC, 0xDD, 0xEE, 0xF0 };
static const UCHAR CardSnapIp[MRVL_SNAP_LEN] = { 0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00 };

/* The card, and in Trace one letter for each operation that reached it, the bus or NDIS:
   d registers read, p port read, w data port written, C sleep confirm written, X other command written, W power-up
   written, a acknowledge, r and u callback set and removed, F and f function interrupt on and off, M and m interrupt mask
   set and cleared, i frames indicated, c send completed */
static struct
{
    char Trace[256];
    ULONG TraceLength;
    ULONG IoPort;
    ULONG RdBitmap, WrBitmap;
    USHORT PortLength[MRVL_MAX_PORTS];
    UCHAR Port[MRVL_MAX_PORTS][MRVL_FW_SCRATCH_SIZE + MRVL_RX_DATA_MAX];
    /* What the control port gives next, one packet for each time the registers are read */
    struct { UCHAR Data[MRVL_FW_SCRATCH_SIZE]; USHORT Length; BOOLEAN Sleeps; } Control[CARD_MAX_CONTROL];
    ULONG ControlCount;
    NTSTATUS RegsStatus, CallbackStatus, FunctionStatus, MaskStatus, WriteStatus, WakeStatus;
    ULONG FailRead;
    ULONG RegsReads, PortReads, PortWrites, Acks;
    ULONG ReadAddress[CARD_MAX_READS], ReadLength[CARD_MAX_READS];
    ULONG WriteAddress;
    UCHAR HostIntMask;
    BOOLEAN FunctionInterrupt;
    PSDBUS_CALLBACK_ROUTINE Callback;
    PVOID CallbackContext;
    VOID (*OnRegsRead)(VOID);
    VOID (*OnDataWrite)(VOID);
    VOID (*OnCommand)(USHORT Command, USHORT Sequence, const UCHAR *Body, ULONG BodyLength);
    VOID (*OnIndication)(NDIS_STATUS Status, PVOID Buffer, ULONG Size);
    /* A sleeping card answers nothing until it was asked to power up: at the next delay with WakesOnDelay */
    BOOLEAN Asleep, WakesOnDelay, WakeRequested;
    ULONG AsleepAccesses, WakeWrites, Delays;
    ULONG NblsAllocated, NblsFreed, FailNbl;
    PNET_BUFFER_LIST Indicated;
    ULONG IndicatedCount;
    ULONG SendsCompleted;
    NDIS_STATUS LastSendStatus;
} Card;

/* From the pool, as the miniport takes it: a halt frees it */
static PMRVL_ADAPTER CardAdapter;
#define Adapter (*CardAdapter)
static DEVICE_OBJECT CardPdo;

static VOID CardNote(char Letter)
{
    if (Card.TraceLength + 1 < sizeof(Card.Trace))
    {
        Card.Trace[Card.TraceLength++] = Letter;
        Card.Trace[Card.TraceLength] = 0;
    }
}

static VOID CardClearTrace(VOID)
{
    Card.TraceLength = 0;
    Card.Trace[0] = 0;
}

static VOID CardInterrupt(VOID);

static VOID CardPushControl(UCHAR Type, const UCHAR *Body, ULONG BodyLength, ULONG Length, BOOLEAN Sleeps)
{
    PUCHAR Data = Card.Control[Card.ControlCount].Data;

    HOST_CHECK(Card.ControlCount < CARD_MAX_CONTROL);
    if (Card.ControlCount == CARD_MAX_CONTROL)
        return;
    RtlZeroMemory(Data, sizeof(Card.Control[0].Data));
    Data[0] = (UCHAR)Length;
    Data[1] = (UCHAR)(Length >> 8);
    Data[2] = Type;
    RtlCopyMemory(Data + MRVL_SDIO_HDR_LEN, Body, BodyLength);
    Card.Control[Card.ControlCount].Length = (USHORT)Length;
    Card.Control[Card.ControlCount++].Sleeps = Sleeps;
}

static VOID CardPushEvent(ULONG Id)
{
    UCHAR Body[4] = { (UCHAR)Id, (UCHAR)(Id >> 8), (UCHAR)(Id >> 16), (UCHAR)(Id >> 24) };

    CardPushControl(MRVL_SDIO_TYPE_EVENT, Body, sizeof(Body), MRVL_SDIO_HDR_LEN + sizeof(Body), FALSE);
}

static VOID CardPushResponse(USHORT Command, USHORT Sequence, USHORT Result, const UCHAR *Body, ULONG BodyLength, BOOLEAN Sleeps)
{
    UCHAR Response[MRVL_HOSTCMD_HDR_LEN + 256];
    USHORT Size = (USHORT)(MRVL_HOSTCMD_HDR_LEN + BodyLength);

    HOST_CHECK(Size <= sizeof(Response));
    Command |= MRVL_CMD_RET_BIT;
    Response[0] = (UCHAR)Command;
    Response[1] = (UCHAR)(Command >> 8);
    Response[2] = (UCHAR)Size;
    Response[3] = (UCHAR)(Size >> 8);
    Response[4] = (UCHAR)Sequence;
    Response[5] = (UCHAR)(Sequence >> 8);
    Response[6] = (UCHAR)Result;
    Response[7] = (UCHAR)(Result >> 8);
    if (BodyLength != 0)
        RtlCopyMemory(Response + MRVL_HOSTCMD_HDR_LEN, Body, BodyLength);
    CardPushControl(MRVL_SDIO_TYPE_CMD, Response, Size, MRVL_SDIO_HDR_LEN + Size, Sleeps);
}

static VOID CardWake(VOID)
{
    Card.Asleep = FALSE;
    CardPushEvent(MRVL_EVENT_PS_AWAKE);
    CardInterrupt();
}

static ULONG CardRound(ULONG Length)
{
    return ((Length + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE;
}

static NTSTATUS CardReadPorts(ULONG Address, PUCHAR Buffer, ULONG Length)
{
    ULONG Offset = 0, Start, Bits, i;

    HOST_CHECK(Card.PortReads < CARD_MAX_READS);
    HOST_CHECK(Length % MRVL_SDIO_BLOCK_SIZE == 0);
    if (Card.PortReads >= CARD_MAX_READS)
        return STATUS_IO_DEVICE_ERROR;
    Card.ReadAddress[Card.PortReads] = Address;
    Card.ReadLength[Card.PortReads] = Length;
    if (Card.PortReads++ == Card.FailRead)
        return STATUS_IO_DEVICE_ERROR;

    if (Address == Card.IoPort + MRVL_CTRL_PORT)
    {
        HOST_CHECK(Card.ControlCount != 0 && Length == CardRound(Card.Control[0].Length));
        if (Card.ControlCount == 0 || Length > sizeof(Card.Control[0].Data))
            return STATUS_IO_DEVICE_ERROR;
        RtlCopyMemory(Buffer, Card.Control[0].Data, Length);
        Card.Asleep = Card.Control[0].Sleeps;
        RtlMoveMemory(&Card.Control[0], &Card.Control[1], --Card.ControlCount * sizeof(Card.Control[0]));
        return STATUS_SUCCESS;
    }
    if (Address >= Card.IoPort && Address < Card.IoPort + MRVL_MAX_PORTS)
    {
        Start = Address - Card.IoPort;
        Bits = 1;
    }
    else
    {
        HOST_CHECK((Address & ~MRVL_RX_AGGR_ADDR_MASK) == Card.IoPort && (Address & MRVL_MPA_ADDR_BASE) != 0);
        Start = Address & (MRVL_MAX_PORTS - 1);
        Bits = (Address >> 4) & 0xFF;
    }
    for (i = 0; i < MRVL_RX_AGGR_PORT_SPAN; i++)
    {
        ULONG Port = (Start + i) & (MRVL_MAX_PORTS - 1);

        if (!(Bits & (1U << i)))
            continue;
        HOST_CHECK(Bits == 1 || Port != MRVL_CTRL_PORT);
        HOST_CHECK_MSG(Card.RdBitmap & (1U << Port), "port %u is read with nothing to read", Port);
        HOST_CHECK(Offset + CardRound(Card.PortLength[Port]) <= Length);
        if (Offset + CardRound(Card.PortLength[Port]) > Length)
            return STATUS_IO_DEVICE_ERROR;
        RtlCopyMemory(Buffer + Offset, Card.Port[Port], CardRound(Card.PortLength[Port]));
        Offset += CardRound(Card.PortLength[Port]);
        Card.RdBitmap &= ~(1U << Port);
    }
    HOST_CHECK(Offset == Length);
    return STATUS_SUCCESS;
}

static VOID CardReadRegs(PUCHAR Buffer, ULONG Length)
{
    ULONG i;

    HOST_CHECK(Length == MRVL_MP_REGS_LENGTH);
    RtlZeroMemory(Buffer, Length);
    Card.RdBitmap &= ~MRVL_CTRL_PORT_MASK;
    if (Card.ControlCount != 0)
        Card.RdBitmap |= MRVL_CTRL_PORT_MASK;
    Card.PortLength[MRVL_CTRL_PORT] = Card.ControlCount != 0 ? Card.Control[0].Length : 0;
    Buffer[MRVL_MP_REG_RD_BITMAP_L] = (UCHAR)Card.RdBitmap;
    Buffer[MRVL_MP_REG_RD_BITMAP_U] = (UCHAR)(Card.RdBitmap >> 8);
    Buffer[MRVL_MP_REG_WR_BITMAP_L] = (UCHAR)Card.WrBitmap;
    Buffer[MRVL_MP_REG_WR_BITMAP_U] = (UCHAR)(Card.WrBitmap >> 8);
    for (i = 0; i < MRVL_MAX_PORTS; i++)
    {
        Buffer[MRVL_MP_REG_RD_LEN_P0_L + 2 * i] = (UCHAR)Card.PortLength[i];
        Buffer[MRVL_MP_REG_RD_LEN_P0_L + 2 * i + 1] = (UCHAR)(Card.PortLength[i] >> 8);
    }
}

static NTSTATUS CardWritePort(ULONG Address, const UCHAR *Buffer, ULONG Length)
{
    USHORT Command = (USHORT)(Buffer[4] | (Buffer[5] << 8));
    const UCHAR *Body = Buffer + MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN;

    HOST_CHECK(Length % MRVL_SDIO_BLOCK_SIZE == 0);
    if (Card.Asleep)
    {
        Card.AsleepAccesses++;
        return STATUS_IO_DEVICE_ERROR;
    }
    Card.WriteAddress = Address;
    if (Address != Card.IoPort + MRVL_CTRL_PORT)
    {
        HOST_CHECK(Address > Card.IoPort && Address < Card.IoPort + MRVL_MAX_PORTS);
        CardNote('w');
        Card.PortWrites++;
        if (Card.OnDataWrite != NULL)
            Card.OnDataWrite();
        return Card.WriteStatus;
    }
    CardNote(Command == MRVL_CMD_802_11_PS_MODE_ENH && Body[0] == (UCHAR)MRVL_PS_ACTION_SLEEP_CONFIRM ? 'C' : 'X');
    if (NT_SUCCESS(Card.WriteStatus) && Card.OnCommand != NULL)
        Card.OnCommand(Command, (USHORT)(Buffer[8] | (Buffer[9] << 8)), Body,
                       (Buffer[0] | (Buffer[1] << 8)) - MRVL_SDIO_HDR_LEN - MRVL_HOSTCMD_HDR_LEN);
    return Card.WriteStatus;
}

/* A wait for the card between two reads: the time passes and the card goes on */
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval->QuadPart < 0);
    HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Interval->QuadPart);
    Card.Delays++;
    if (Card.WakeRequested)
    {
        Card.WakeRequested = FALSE;
        CardWake();
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SdBusSubmitRequest(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet)
{
    PUCHAR Buffer;
    ULONG Length;

    HOST_CHECK(InterfaceContext == &Card);
    switch (Packet->RequestFunction)
    {
        case SDRF_IO_RW_DIRECT:
            if (!Packet->Parameters.IoDirect.Write)
                return STATUS_SUCCESS;
            if (Packet->Parameters.IoDirect.Address == MRVL_REG_HOST_INT_MASK)
            {
                CardNote(Packet->Parameters.IoDirect.DataIn != 0 ? 'M' : 'm');
                if (NT_SUCCESS(Card.MaskStatus))
                    Card.HostIntMask = Packet->Parameters.IoDirect.DataIn;
                return Card.MaskStatus;
            }
            if (Packet->Parameters.IoDirect.Address == MRVL_REG_CONFIGURATION)
            {
                HOST_CHECK(Packet->Parameters.IoDirect.DataIn == MRVL_CONFIGURATION_HOST_POWER_UP);
                HOST_CHECK(MRVL_CMD_LOCK_HELD(&Adapter));
                CardNote('W');
                Card.WakeWrites++;
                Card.WakeRequested = NT_SUCCESS(Card.WakeStatus) && Card.Asleep && Card.WakesOnDelay;
                return Card.WakeStatus;
            }
            return STATUS_SUCCESS;
        case SDRF_SET_PROPERTY:
        {
            BOOLEAN Enable = *(PBOOLEAN)Packet->Parameters.GetSetProperty.Buffer;

            HOST_CHECK(Packet->Parameters.GetSetProperty.Property == SDP_FUNCTION_INT_ENABLE);
            CardNote(Enable ? 'F' : 'f');
            if (Enable && !NT_SUCCESS(Card.FunctionStatus))
                return Card.FunctionStatus;
            Card.FunctionInterrupt = Enable;
            return STATUS_SUCCESS;
        }
        case SDRF_IO_RW_EXTENDED:
            HOST_CHECK(Packet->Parameters.IoExtended.Function == MRVL_SDIO_FUNCTION);
            HOST_CHECK(MRVL_CMD_LOCK_HELD(&Adapter));
            Buffer = MmGetMdlVirtualAddress(Packet->Parameters.IoExtended.Mdl);
            Length = MmGetMdlByteCount(Packet->Parameters.IoExtended.Mdl);
            HOST_CHECK(Length == Packet->Parameters.IoExtended.BlockCount *
                                 (Packet->Parameters.IoExtended.BlockMode ? MRVL_SDIO_BLOCK_SIZE : 1));
            if (Packet->Parameters.IoExtended.Write)
                return CardWritePort(Packet->Parameters.IoExtended.Address, Buffer, Length);
            if (Card.Asleep)
            {
                Card.AsleepAccesses++;
                return STATUS_IO_DEVICE_ERROR;
            }
            if (!Packet->Parameters.IoExtended.BlockMode)
            {
                CardNote('d');
                Card.RegsReads++;
                if (Card.OnRegsRead != NULL)
                    Card.OnRegsRead();
                CardReadRegs(Buffer, Length);
                return Card.RegsStatus;
            }
            CardNote('p');
            return CardReadPorts(Packet->Parameters.IoExtended.Address, Buffer, Length);
        default:
            HOST_CHECK_MSG(FALSE, "SD bus request %u", Packet->RequestFunction);
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS NTAPI CardInitializeInterface(PVOID Context, PSDBUS_INTERFACE_PARAMETERS Parameters)
{
    HOST_CHECK(Context == &Card && Parameters->Size == sizeof(*Parameters));
    CardNote(Parameters->CallbackRoutine != NULL ? 'r' : 'u');
    if (Parameters->CallbackRoutine != NULL && !NT_SUCCESS(Card.CallbackStatus))
        return Card.CallbackStatus;
    HOST_CHECK(Parameters->DeviceGeneratesInterrupts == (Parameters->CallbackRoutine != NULL));
    Card.Callback = Parameters->CallbackRoutine;
    Card.CallbackContext = Parameters->CallbackRoutineContext;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI CardAcknowledgeInterrupt(PVOID Context)
{
    HOST_CHECK(Context == &Card);
    CardNote('a');
    Card.Acks++;
    return STATUS_SUCCESS;
}

PNET_BUFFER_LIST NTAPI NdisAllocateNetBufferAndNetBufferList(NDIS_HANDLE PoolHandle, USHORT ContextSize, USHORT ContextBackFill,
                                                             PMDL MdlChain, ULONG DataOffset, SIZE_T DataLength)
{
    PNET_BUFFER_LIST Nbl;
    PNET_BUFFER Nb;

    if (Card.FailNbl != 0 && --Card.FailNbl == 0)
        return NULL;
    HOST_CHECK(DataOffset == 0 && MmGetMdlByteCount(MdlChain) == DataLength);
    Nbl = calloc(1, sizeof(*Nbl));
    Nb = calloc(1, sizeof(*Nb));
    NET_BUFFER_FIRST_MDL(Nb) = MdlChain;
    NET_BUFFER_CURRENT_MDL(Nb) = MdlChain;
    NET_BUFFER_DATA_LENGTH(Nb) = (ULONG)DataLength;
    NET_BUFFER_LIST_FIRST_NB(Nbl) = Nb;
    Card.NblsAllocated++;
    return Nbl;
}

VOID NTAPI NdisFreeNetBufferList(PNET_BUFFER_LIST NetBufferList)
{
    Card.NblsFreed++;
    free(NET_BUFFER_LIST_FIRST_NB(NetBufferList));
    free(NetBufferList);
}

PVOID NTAPI NdisGetDataBuffer(PNET_BUFFER NetBuffer, ULONG BytesNeeded, PVOID Storage, UINT AlignMultiple, UINT AlignOffset)
{
    HOST_CHECK(BytesNeeded <= NET_BUFFER_DATA_LENGTH(NetBuffer));
    return MmGetMdlVirtualAddress(NET_BUFFER_CURRENT_MDL(NetBuffer));
}

VOID NTAPI NdisMIndicateReceiveNetBufferLists(NDIS_HANDLE NdisMiniportHandle, PNET_BUFFER_LIST NetBufferLists,
                                              NDIS_PORT_NUMBER PortNumber, ULONG NumberOfNetBufferLists, ULONG ReceiveFlags)
{
    HOST_CHECK(!MRVL_CMD_LOCK_HELD(&Adapter));
    HOST_CHECK(Card.Indicated == NULL);
    CardNote('i');
    Card.Indicated = NetBufferLists;
    Card.IndicatedCount += NumberOfNetBufferLists;
}

VOID NTAPI NdisMIndicateStatusEx(NDIS_HANDLE MiniportAdapterHandle, PNDIS_STATUS_INDICATION StatusIndication)
{
    HOST_CHECK(StatusIndication->Header.Size == sizeof(*StatusIndication));
    if (Card.OnIndication != NULL)
        Card.OnIndication(StatusIndication->StatusCode, StatusIndication->StatusBuffer, StatusIndication->StatusBufferSize);
}

VOID NTAPI NdisMSendNetBufferListsComplete(NDIS_HANDLE NdisMiniportHandle, PNET_BUFFER_LIST NetBufferList, ULONG SendCompleteFlags)
{
    HOST_CHECK(NET_BUFFER_LIST_NEXT_NBL(NetBufferList) == NULL);
    CardNote('c');
    Card.SendsCompleted++;
    Card.LastSendStatus = NET_BUFFER_LIST_STATUS(NetBufferList);
}

static VOID CardFreeAdapter(VOID)
{
    if (CardAdapter == NULL)
        return;
    MrvlFree(Adapter.CmdBuffer);
    MrvlFree(Adapter.RespBuffer);
    MrvlFree(Adapter.RxBuffer);
    MrvlFree(Adapter.TxWire);
    MrvlFree(Adapter.TxFrame);
    MrvlFree(CardAdapter);
    CardAdapter = NULL;
}

/* An associated adapter above an idle card, as MrvlMiniportInitializeEx and MrvlChipBringUp leave it */
static VOID CardReset(VOID)
{
    RtlZeroMemory(&Card, sizeof(Card));
    Card.IoPort = CARD_IO_PORT;
    Card.FailRead = ~0U;
    Card.WrBitmap = 0xFFFF;
    HostPoolFailAfter = -1;

    CardFreeAdapter();
    CardAdapter = MrvlAllocate(sizeof(*CardAdapter));
    Adapter.Pdo = &CardPdo;
    Adapter.Sdio.Opened = TRUE;
    Adapter.Sdio.SdBus.Context = &Card;
    Adapter.Sdio.SdBus.InitializeInterface = CardInitializeInterface;
    Adapter.Sdio.SdBus.AcknowledgeInterrupt = CardAcknowledgeInterrupt;
    Adapter.IoPort = CARD_IO_PORT;
    Adapter.CmdBuffer = MrvlAllocate(MRVL_CMD_WIRE_MAX);
    Adapter.RespBuffer = MrvlAllocate(MRVL_FW_SCRATCH_SIZE);
    Adapter.RxBuffer = MrvlAllocate(MRVL_RX_AGGR_BUFFER_SIZE);
    Adapter.TxWire = MrvlAllocate(MRVL_CMD_WIRE_MAX);
    Adapter.TxFrame = MrvlAllocate(MRVL_RX_FRAME_MAX);
    MrvlPortsInit(&Adapter.Ports, 1, 1, 0xFFFE);
    NdisAllocateSpinLock(&Adapter.Lock);
    KeInitializeMutex(&Adapter.CmdLock, 0);
    KeInitializeMutex(&Adapter.EventLock, 0);
    KeInitializeSpinLock(&Adapter.WorkItemLock);
    KeInitializeSpinLock(&Adapter.TxLock);
    InitializeListHead(&Adapter.TxQueue);
    KeInitializeEvent(&Adapter.WorkItemsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.ServiceStop, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter.ServiceWake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter.RxDrained, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.ScanIdle, NotificationEvent, TRUE);
    MrvlReorderInit(&Adapter.Reorder, MrvlIoDeliverRx, MrvlIoDiscardRx, &Adapter);
    Adapter.PsState = MRVL_PS_AWAKE;
    Adapter.RadioOn = TRUE;
    Adapter.Associated = TRUE;
    Adapter.ConnectedRssi = -40;
    RtlCopyMemory(Adapter.ConnectedBssid, CardBssid, sizeof(CardBssid));
    HostPoolAllocations = HostPoolFrees = 0;
}

static VOID CardLock(VOID) { KeWaitForSingleObject(&Adapter.CmdLock, Executive, KernelMode, FALSE, NULL); }
static VOID CardUnlock(VOID) { KeReleaseMutex(&Adapter.CmdLock, FALSE); }

static NTSTATUS CardDrain(PBOOLEAN GotResponse)
{
    NTSTATUS Status;

    CardLock();
    Status = MrvlIoDrain(&Adapter, GotResponse);
    CardUnlock();
    return Status;
}

/* A frame the system sends, held by the test until the driver completes it */
typedef struct _CARD_SEND
{
    NET_BUFFER_LIST Nbl;
    NET_BUFFER Nb;
    MDL Mdl;
    PFN_NUMBER Pages[4];
    UCHAR Frame[MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN + 40];
} CARD_SEND, *PCARD_SEND;

static VOID CardInitSend(PCARD_SEND Send)
{
    RtlZeroMemory(Send, sizeof(*Send));
    Send->Frame[0] = MRVL_DOT11_FC0_DATA;
    Send->Frame[1] = MRVL_DOT11_FC1_TODS;
    RtlCopyMemory(Send->Frame + 4, CardBssid, 6);
    RtlCopyMemory(Send->Frame + 10, CardStation, 6);
    RtlCopyMemory(Send->Frame + 16, CardPeer, 6);
    RtlCopyMemory(Send->Frame + MRVL_DOT11_HDR_LEN, CardSnapIp, sizeof(CardSnapIp));
    MmInitializeMdl(&Send->Mdl, Send->Frame, sizeof(Send->Frame));
    NET_BUFFER_CURRENT_MDL(&Send->Nb) = &Send->Mdl;
    NET_BUFFER_DATA_LENGTH(&Send->Nb) = sizeof(Send->Frame);
    NET_BUFFER_LIST_FIRST_NB(&Send->Nbl) = &Send->Nb;
}

/* The bus calls back at DISPATCH_LEVEL */
static VOID CardInterrupt(VOID)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    MrvlIoCardInterrupt(&Adapter, SDBUS_INTTYPE_DEVICE);
    KeLowerIrql(OldIrql);
}

/* A packet the host can read from a port: SDIO header, then the rest as given */
static VOID CardOffer(ULONG Port, USHORT Type, const UCHAR *Body, ULONG BodyLength, ULONG Length)
{
    if (Port == MRVL_CTRL_PORT)
    {
        CardPushControl((UCHAR)Type, Body, BodyLength, Length, FALSE);
        return;
    }
    HOST_CHECK(MRVL_SDIO_HDR_LEN + BodyLength <= Length && CardRound(Length) <= sizeof(Card.Port[0]));
    RtlZeroMemory(Card.Port[Port], sizeof(Card.Port[Port]));
    Card.Port[Port][0] = (UCHAR)Length;
    Card.Port[Port][1] = (UCHAR)(Length >> 8);
    Card.Port[Port][2] = (UCHAR)Type;
    RtlCopyMemory(Card.Port[Port] + MRVL_SDIO_HDR_LEN, Body, BodyLength);
    Card.PortLength[Port] = (USHORT)Length;
    Card.RdBitmap |= 1U << Port;
}

/* A data packet: SDIO header, receive descriptor with its body at offset 20, then the body */
static ULONG CardMakeData(PUCHAR Packet, USHORT PacketType, const UCHAR *Body, ULONG BodyLength)
{
    ULONG Total = MRVL_SDIO_HDR_LEN + 20 + BodyLength;

    RtlZeroMemory(Packet, Total);
    Packet[0] = (UCHAR)Total;
    Packet[1] = (UCHAR)(Total >> 8);
    Packet[2] = MRVL_SDIO_TYPE_DATA;
    Packet[4 + 2] = (UCHAR)BodyLength;
    Packet[4 + 3] = (UCHAR)(BodyLength >> 8);
    Packet[4 + 4] = 20;
    Packet[4 + MRVL_RXPD_TYPE_OFFSET] = (UCHAR)PacketType;
    Packet[4 + MRVL_RXPD_TYPE_OFFSET + 1] = (UCHAR)(PacketType >> 8);
    Packet[4 + MRVL_RXPD_SEQ_OFFSET] = 0x10;
    RtlCopyMemory(Packet + 24, Body, BodyLength);
    return Total;
}

/* A-MSDU subframe (IEEE 802.11 9.3.2.2.2): DA, SA, big-endian MSDU length, MSDU, padding to 4 bytes */
static ULONG CardAddSubframe(PUCHAR Body, ULONG Offset, const UCHAR *Da, const UCHAR *Sa, ULONG MsduLength, UCHAR Fill, BOOLEAN Pad)
{
    RtlCopyMemory(Body + Offset, Da, 6);
    RtlCopyMemory(Body + Offset + 6, Sa, 6);
    Body[Offset + 12] = (UCHAR)(MsduLength >> 8);
    Body[Offset + 13] = (UCHAR)MsduLength;
    RtlCopyMemory(Body + Offset + 14, CardSnapIp, min(MsduLength, sizeof(CardSnapIp)));
    if (MsduLength > sizeof(CardSnapIp))
        RtlFillMemory(Body + Offset + 22, MsduLength - 8, Fill);
    Offset += 14 + MsduLength;
    while (Pad && (Offset & 3))
        Body[Offset++] = 0xEE;
    return Offset;
}

/* A data frame of a block ack stream on the port the driver reads next */
static VOID CardOfferSequence(UCHAR Tid, USHORT Sequence)
{
    UCHAR Body[64], Packet[96];
    ULONG Length;

    CardAddSubframe(Body, 0, CardStation, CardPeer, 50, 0x77, FALSE);
    Length = CardMakeData(Packet, 0, Body, sizeof(Body));
    Packet[4 + MRVL_RXPD_SEQ_OFFSET] = (UCHAR)Sequence;
    Packet[4 + MRVL_RXPD_SEQ_OFFSET + 1] = (UCHAR)(Sequence >> 8);
    Packet[4 + MRVL_RXPD_PRIORITY_OFFSET] = Tid;
    CardOffer(Adapter.Ports.CurRdPort, MRVL_SDIO_TYPE_DATA, Packet + MRVL_SDIO_HDR_LEN, Length - MRVL_SDIO_HDR_LEN, Length);
}

static PUCHAR CardFrame(PNET_BUFFER_LIST Nbl)
{
    return ((PMRVL_RX_BUF)Nbl->MiniportReserved[0])->Frame;
}

/* NDIS returns every frame the driver indicated or still holds; nothing stays allocated */
static VOID CardReleaseRx(VOID)
{
    if (Card.Indicated != NULL)
        MrvlIoReturnNbls(&Adapter, Card.Indicated);
    if (Adapter.RxHead != NULL)
        MrvlIoReturnNbls(&Adapter, Adapter.RxHead);
    Card.Indicated = NULL;
    Adapter.RxHead = Adapter.RxTail = NULL;
    Adapter.RxCount = 0;
    HOST_CHECK(Adapter.OutstandingRx == 0 && KeReadStateEvent(&Adapter.RxDrained) != 0);
    HOST_CHECK(Card.NblsAllocated == Card.NblsFreed);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u freed", HostPoolAllocations, HostPoolFrees);
}
