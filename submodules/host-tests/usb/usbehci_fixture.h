/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A model of an EHCI controller with its devices, for the tests of the EHCI miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * The model follows the EHCI specification 1.0 and reads queue heads and descriptors as plain dwords, so it does not
 * depend on the structures of the driver. The driver is reached only through the packet that it registers.
 */

#pragma once

#include <ntddk.h>
#include <windef.h>
#include <stdio.h>
#include <hubbusif.h>
#include <usbbusif.h>
#include <usbdlib.h>
#include <drivers/usbport/usbmport.h>
#include <hostrt.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

ULONG HwRead(volatile ULONG *Register);
UCHAR HwReadByte(volatile UCHAR *Register);
VOID HwWrite(volatile ULONG *Register, ULONG Value);

#define READ_REGISTER_ULONG(Register) HwRead(Register)
#define READ_REGISTER_UCHAR(Register) HwReadByte(Register)
#define WRITE_REGISTER_ULONG(Register, Value) HwWrite(Register, Value)

#include "usbehci_sources.h"

/* Memory that the controller reaches */
#define PA_BASE 0x10000000u
#define PA_SIZE 0x1000000u
#define PA_RESOURCES 0x0u
#define PA_PIPES 0x100000u
#define PA_PIPE_SIZE 0x40000u
#define PA_DATA 0x800000u

/* Registers: capability registers at 0, operational ones behind them */
#define HW_CAPLENGTH 0x20
#define OP_COMMAND 0x00
#define OP_STATUS 0x04
#define OP_INTERRUPT 0x08
#define OP_FRAME 0x0C
#define OP_SEGMENT 0x10
#define OP_PERIODIC 0x14
#define OP_ASYNC 0x18
#define OP_MODE 0x68
#define OP_CONFIG 0x40
#define OP_PORT 0x44
#define OP_LPM_MODE 0xC8

static PUCHAR Memory;
static ULONG HwRegisters[0x100];
static BOOLEAN HwGone, HwResetStuck, HwNeverHalts, HwUnmapped, HwHoldDoorbell, HwTdi, HwHostPc, HwStaleRing;

/* The status of the asynchronous schedule follows the command after so many microframes, or never */
static ULONG HwScheduleLag, HwScheduleWaits;

/* How often the asynchronous schedule was switched off */
static ULONG HwAsyncStops;

/* EHCI does not say what a doorbell does that is written as 0 */
static BOOLEAN HwDoorbellClears;
static ULONG HwPorts = 4, HwCompanions = 2, HwPortsPerCompanion = 2, HwPortRoute, HwDebugPort, HwPortPower = 1, HwExtended;
static ULONG HwResets, HwResetWhileRunning, HwMisuse, HwMicroSeconds, HwFrames, HwInterrupts, HwTransactions, HwResetReads;

/* Devices at the ports: speed 0 none, 1 low, 2 full, 3 high */
static UCHAR HwPortDevice[16];
static ULONG HwPortResetStuck;

/* So many microseconds the port still shows the reset after its end */
static ULONG HwPortResetLag;
static ULONG64 HwPortResetEnd;

/* How often a port was reset or resumed, and how long the last time, in microseconds */
static ULONG HwPortResets[16], HwPortResetTime[16], HwPortResumes[16], HwPortResumeTime[16];
static ULONG64 HwPortSince[16];

/* What stands on the bus side of a pipe */
#define HW_ANSWER_DATA 0
#define HW_ANSWER_NAK 1
#define HW_ANSWER_STALL 2
#define HW_ANSWER_ERROR 3
#define HW_ANSWER_BABBLE 4
#define HW_ANSWER_MISSED 5
#define HW_ANSWER_BUFFER 6

typedef struct _HW_PIPE
{
    UCHAR Address, Endpoint, Speed, Hub, Port, StartMask, CompleteMask;
    BOOLEAN In;
    ULONG MaxPacket, Toggle;
    /* IN: Supply bytes are left, every packet full until then, and Ends times an empty packet when none is. OUT: Received counts */
    ULONG Supply, Sent, Ends, Received;
    /* After AnswerAfter packets every one gets Answer, AnswerCount times */
    ULONG Answer, AnswerAfter, AnswerCount;
    ULONG Packets, EmptyPackets, ToggleErrors, OrderErrors, Visits, VisitFrames[32], VisitMicroframes[8];
    UCHAR Setup[8];
    ULONG Setups, StatusStages, DataSent, DataReceived;
} HW_PIPE, *PHW_PIPE;

static HW_PIPE HwPipes[64];
static ULONG HwPipeCount;

static VOID HwBad(PCSTR Text)
{
    static PCSTR Known[32];
    ULONG i;

    /* Each kind once, it can come with every frame */
    HwMisuse++;
    for (i = 0; i < RTL_NUMBER_OF(Known) - 1 && Known[i] && Known[i] != Text; i++)
        ;
    if (!Known[i])
        HOST_CHECK_MSG(FALSE, "%s", Text);
    Known[i] = Text;
}

static UCHAR HwPattern(ULONG Seed, ULONG Position)
{
    return (UCHAR)(Position * 7 + (Position >> 8) * 13 + (Position >> 16) + Seed * 31 + 1);
}

static PVOID HwMap(ULONG Address)
{
    if (Address < PA_BASE || Address - PA_BASE >= PA_SIZE)
    {
        HwBad("the controller reads an address that nobody gave it");
        HostFail("address %#x", Address);
    }
    return Memory + (Address - PA_BASE);
}

static ULONG HwOp(ULONG Offset) { return HwRegisters[(HW_CAPLENGTH + Offset) / 4]; }
static VOID HwSetOp(ULONG Offset, ULONG Value) { HwRegisters[(HW_CAPLENGTH + Offset) / 4] = Value; }

/* What the mode register of a controller with a translator holds after a reset */
static ULONG HwModeReset;

static VOID HwResetRegisters(VOID)
{
    ULONG Port;

    memset(&HwRegisters[HW_CAPLENGTH / 4], 0, sizeof(HwRegisters) - HW_CAPLENGTH);
    HwSetOp(OP_COMMAND, 0x00080000);
    if (HwTdi)
        HwSetOp(HwHostPc ? OP_LPM_MODE : OP_MODE, HwModeReset);
    HwSetOp(OP_STATUS, 0x1000);
    for (Port = 0; Port < HwPorts; Port++)
        HwSetOp(OP_PORT + Port * 4, (HwTdi ? 0 : 0x2000) | (HwPortPower ? 0 : 0x1000));
}

/* A port shows its device while it has power and belongs to this controller */
static VOID HwUpdatePort(ULONG Port, ULONG Value)
{
    UCHAR Device = HwPortDevice[Port];
    ULONG Old = HwOp(OP_PORT + (Port - 1) * 4);

    if (!Device || (Value & 0x2000) || !(Value & 0x1000))
    {
        if (Value & 1)
            Value |= 2;
        Value &= ~0xDC5;
    }
    else if (!(Value & 1))
    {
        Value |= 3 | (Device == 1 ? 0x400 : 0x800);
    }
    if (HwTdi && Device && !HwHostPc)
        Value = (Value & ~0x0C000000) | (Device == 1 ? 1u << 26 : Device == 3 ? 2u << 26 : 0);
    if (HwHostPc)
        HwSetOp(0x84 + (Port - 1) * 4, Device == 1 ? 1u << 25 : Device == 3 ? 2u << 25 : 0);
    HwSetOp(OP_PORT + (Port - 1) * 4, Value);
    if (Value & ~Old & 0x2A)
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
}

static VOID HwPlug(ULONG Port, UCHAR Speed)
{
    if (HwPortDevice[Port])
    {
        HwPortDevice[Port] = 0;
        HwUpdatePort(Port, HwOp(OP_PORT + (Port - 1) * 4));
    }
    HwPortDevice[Port] = Speed;
    HwUpdatePort(Port, HwOp(OP_PORT + (Port - 1) * 4));
}

static PHW_PIPE HwFindPipe(ULONG Address, ULONG Endpoint, BOOLEAN In)
{
    ULONG i;

    for (i = 0; i < HwPipeCount; i++)
    {
        if (HwPipes[i].Address == Address && HwPipes[i].Endpoint == Endpoint && (!Endpoint || HwPipes[i].In == In))
            return &HwPipes[i];
    }
    return NULL;
}

/* Copies between the bus and the five pages of a descriptor. C_Page and the offset are where the last packet ended */
static BOOLEAN HwCopy(PULONG Overlay, PUCHAR Packet, ULONG Length, BOOLEAN ToMemory)
{
    ULONG Page = (Overlay[6] >> 12) & 7, Offset = Overlay[7] & 0xFFF, Part;

    while (Length)
    {
        if (Page > 4)
        {
            HwBad("a descriptor is longer than its five pages");
            return FALSE;
        }
        Part = min(Length, 0x1000 - Offset);
        if (ToMemory)
            memcpy(HwMap((Overlay[7 + Page] & ~0xFFF) + Offset), Packet, Part);
        else
            memcpy(Packet, HwMap((Overlay[7 + Page] & ~0xFFF) + Offset), Part);
        Packet += Part;
        Length -= Part;
        Offset += Part;
        if (Offset == 0x1000)
        {
            Offset = 0;
            Page++;
        }
    }
    Overlay[7] = (Overlay[7] & ~0xFFF) | Offset;
    Overlay[6] = (Overlay[6] & ~0x7000) | (min(Page, 7) << 12);
    return TRUE;
}

static VOID HwRetire(PULONG Qh, ULONG Status)
{
    PULONG Td = HwMap(Qh[3]);
    ULONG Token = (Qh[6] & ~0x80) | Status;

    Qh[6] = Token;
    KeMemoryBarrier();
    Td[2] = Token;
    if (Status & 0x40)
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 2);
    if ((Token & 0x8000) || ((Token >> 16) & 0x7FFF))
    {
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 1);
        HwInterrupts++;
    }
}

/* One transaction of a queue head, EHCI 4.10. FALSE when it has nothing to do or is answered with NAK */
static BOOLEAN HwExecute(PULONG Qh)
{
    ULONG Params = Qh[1], Address = Params & 0x7F, Endpoint = (Params >> 8) & 0xF, MaxPacket = (Params >> 16) & 0x7FF;
    ULONG Link, Pid, Bytes, Length, Toggle, i;
    BOOLEAN In;
    UCHAR Packet[2048];
    PHW_PIPE Pipe;
    PULONG Td;

    if (Qh[6] & 0x40)
        return FALSE;

    if (!(Qh[6] & 0x80))
    {
        Link = ((Qh[6] >> 16) & 0x7FFF) && !(Qh[5] & 1) ? Qh[5] : Qh[4];
        if (Link & 1)
            return FALSE;
        Td = HwMap(Link & ~0x1F);
        if (!(Td[2] & 0x80))
            return FALSE;
        if ((Link & 0xFFF) > 0x1000 - 52)
            HwBad("a descriptor crosses a page");
        Toggle = (Params & 0x4000) ? Td[2] & 0x80000000 : Qh[6] & 0x80000000;
        Qh[3] = Link & ~0x1F;
        Qh[4] = Td[0];
        Qh[5] = Td[1];
        Qh[6] = (Td[2] & 0x7FFFFFFF) | Toggle;
        for (i = 0; i < 5; i++)
            Qh[7 + i] = Td[3 + i];
        if (Td[8] | Td[9] | Td[10] | Td[11] | Td[12])
            HwBad("a buffer above 4 GB");
        /* A controller can read ahead, whatever the length says */
        HwMap(Td[3]);
        if (((Td[2] >> 16) & 0x7FFF) > 0x5000)
            HwBad("a descriptor of more than 20 KB");
    }

    Pid = (Qh[6] >> 8) & 3;
    In = Pid == 1;
    Bytes = (Qh[6] >> 16) & 0x7FFF;
    Toggle = Qh[6] >> 31;
    Length = min(Bytes, MaxPacket);
    HwTransactions++;

    Pipe = HwFindPipe(Address, Endpoint, In);
    if (!Pipe)
    {
        Qh[6] &= ~0xC00;
        HwRetire(Qh, 0x48);
        return FALSE;
    }

    if (Pipe->Speed != ((Params >> 12) & 3) || Pipe->MaxPacket != MaxPacket)
        HwBad("speed or packet size of the queue head is not that of the endpoint");
    if (Pipe->Speed != 2 && (((Qh[2] >> 16) & 0x7F) != Pipe->Hub || ((Qh[2] >> 23) & 0x7F) != Pipe->Port))
        HwBad("the queue head names another translator port");
    if (!Endpoint && Pipe->Speed != 2 && !(Params & 0x08000000))
        HwBad("a control endpoint behind a translator is not marked");
    if ((Qh[2] & 0xFF) != Pipe->StartMask || ((Qh[2] >> 8) & 0xFF) != Pipe->CompleteMask)
        HwBad("the microframe masks are not those of the endpoint");

    if (Pipe->Answer != HW_ANSWER_DATA && Pipe->Packets >= Pipe->AnswerAfter && Pipe->AnswerCount)
    {
        Pipe->AnswerCount--;
        switch (Pipe->Answer)
        {
            case HW_ANSWER_NAK:
                return FALSE;
            case HW_ANSWER_STALL:
                HwRetire(Qh, 0x40);
                return TRUE;
            case HW_ANSWER_BABBLE:
                HwRetire(Qh, 0x50);
                return TRUE;
            case HW_ANSWER_MISSED:
                HwRetire(Qh, 0x44);
                return TRUE;
            case HW_ANSWER_BUFFER:
                HwRetire(Qh, 0x60);
                return TRUE;
            default:
                Qh[6] |= 8;
                if (((Qh[6] >> 10) & 3) == 1)
                {
                    Qh[6] &= ~0xC00;
                    HwRetire(Qh, 0x40);
                }
                else if ((Qh[6] >> 10) & 3)
                {
                    Qh[6] -= 0x400;
                }
                return TRUE;
        }
    }

    if (Pid == 2)
    {
        if (Endpoint || Bytes != 8 || Toggle)
            HwBad("a SETUP packet that is none");
        if (!HwCopy(Qh, Pipe->Setup, 8, FALSE))
            return FALSE;
        Pipe->Setups++;
        Pipe->Toggle = 1;
        Pipe->DataSent = Pipe->DataReceived = 0;
        Length = 8;
    }
    else if (!Endpoint && !Bytes)
    {
        /* The status stage: other direction, DATA1, no bytes */
        if (!Toggle)
            HwBad("a status stage with DATA0");
        if ((Pipe->Setup[6] | Pipe->Setup[7]) ? In == !!(Pipe->Setup[0] & 0x80) : !In)
            HwBad("a status stage in the direction of the data");
        Pipe->StatusStages++;
        Length = 0;
    }
    else
    {
        if (Toggle != Pipe->Toggle)
        {
            Pipe->ToggleErrors++;
            if (In)
            {
                /* The host takes the packet for a repeated one and throws it away */
                Pipe->Toggle ^= 1;
                return TRUE;
            }
        }
        if (In)
        {
            if (!Pipe->Supply)
            {
                if (!Pipe->Ends)
                    return FALSE;
                Pipe->Ends--;
            }
            Length = min(Length, Pipe->Supply);
            for (i = 0; i < Length; i++)
                Packet[i] = HwPattern(Address + Endpoint, Pipe->Sent + i);
            if (!HwCopy(Qh, Packet, Length, TRUE))
                return FALSE;
            Pipe->Supply -= Length;
            Pipe->Sent += Length;
            Pipe->DataSent += Length;
        }
        else
        {
            if (!HwCopy(Qh, Packet, Length, FALSE))
                return FALSE;
            for (i = 0; i < Length; i++)
            {
                if (Packet[i] != HwPattern(Address + Endpoint, Pipe->Received + i))
                {
                    Pipe->OrderErrors++;
                    break;
                }
            }
            Pipe->Received += Length;
            Pipe->DataReceived += Length;
        }
        Pipe->Toggle ^= 1;
    }

    Pipe->Packets++;
    if (!Length)
        Pipe->EmptyPackets++;
    Bytes -= Length;
    Qh[6] = (Qh[6] & 0x8000FFFF) | (Bytes << 16);
    Qh[6] ^= 0x80000000;
    if (!Bytes || Length < MaxPacket)
        HwRetire(Qh, 0);
    return TRUE;
}

/* EHCI 3.6.2: speed 3 is reserved, and no transaction in a microframe has undefined results. No endpoint has the address 0 of a head */
static VOID HwCheckHead(PULONG Qh)
{
    if (((Qh[1] >> 12) & 3) == 3 || !(Qh[2] >> 30))
        HwBad("a queue head without a speed or a number of transactions");
    if (!(Qh[1] & 0x07FF0F7F) && (((Qh[1] >> 12) & 3) != 2 || !(Qh[6] & 0x40)))
        HwBad("a head of the schedule that the controller can take for an endpoint");
}

static ULONG HwLastRing[256], HwLastRingLength, HwAsyncBurst = 16;

static VOID HwRunAsync(VOID)
{
    ULONG Ring[256], Count = 0, Living, Heads = 0, Head = 0, Link = HwOp(OP_ASYNC) & ~0x1F, i, j;
    PULONG Qh;

    /* The first one can be a queue head that was taken out just now: the ring is what comes round again */
    for (i = 0; i == Count;)
    {
        Qh = HwMap(Link);
        if (Qh[1] & 0x8000)
        {
            Heads++;
            Head = Link;
        }
        if (Qh[2] & 0xFF)
            HwBad("a queue head with a start mask is in the asynchronous schedule");
        HwCheckHead(Qh);
        Ring[Count++] = Link;
        if ((Qh[0] & 0x1F) != 2 || Count == RTL_NUMBER_OF(Ring))
        {
            HwBad("the asynchronous ring is broken");
            return;
        }
        Link = Qh[0] & ~0x1F;
        for (i = 0; i < Count && Ring[i] != Link; i++);
    }
    Living = Count;

    if (Heads != 1)
        HwBad("the asynchronous ring has not exactly one head");

    /* A controller can go on with queue heads that it read before they were taken out, until it answers the doorbell */
    if (HwStaleRing)
    {
        for (i = 0; i < HwLastRingLength; i++)
        {
            for (j = 0; j < Count && Ring[j] != HwLastRing[i]; j++);
            for (; j == Count && Count < RTL_NUMBER_OF(Ring); Count++)
                Ring[Count] = HwLastRing[i];
        }
    }

    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < HwAsyncBurst && HwExecute(HwMap(Ring[i])); j++);
    }
    HwSetOp(OP_ASYNC, Ring[HwFrames % Living]);
    memcpy(HwLastRing, Ring, sizeof(Ring));
    HwLastRingLength = Count;

    if ((HwOp(OP_COMMAND) & 0x40) && !HwHoldDoorbell)
    {
        HwSetOp(OP_COMMAND, HwOp(OP_COMMAND) & ~0x40);
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 0x20);
        HwSetOp(OP_ASYNC, Head);
        HwLastRingLength = 0;
    }
}

static VOID HwRunPeriodic(ULONG Microframe)
{
    PULONG List = HwMap(HwOp(OP_PERIODIC));
    ULONG Link = List[(Microframe >> 3) & 1023], Count = 0, i;
    PULONG Qh;

    while (!(Link & 1))
    {
        if ((Link & 6) != 2 || ++Count > 200)
        {
            HwBad("the periodic schedule is broken");
            return;
        }
        Qh = HwMap(Link & ~0x1F);
        if (!(Qh[2] & 0xFF))
            HwBad("a queue head without a start mask is in the periodic schedule");
        HwCheckHead(Qh);
        if ((Qh[2] >> (Microframe & 7)) & 1)
        {
            for (i = 0; i < HwPipeCount; i++)
            {
                if (!(Qh[6] & 0x40) && HwPipes[i].Address == (Qh[1] & 0x7F) && HwPipes[i].Endpoint == ((Qh[1] >> 8) & 0xF))
                {
                    HwPipes[i].Visits++;
                    HwPipes[i].VisitFrames[(Microframe >> 3) & 31]++;
                    HwPipes[i].VisitMicroframes[Microframe & 7]++;
                }
            }
            HwExecute(Qh);
        }
        Link = Qh[0];
    }
}

/* One microframe */
static VOID HwStep(VOID)
{
    ULONG Command = HwOp(OP_COMMAND), Status = HwOp(OP_STATUS), Frame = HwOp(OP_FRAME);

    if (HwGone)
        return;

    if (!(Command & 1))
    {
        if (!HwNeverHalts)
            HwSetOp(OP_STATUS, (Status & ~0xC000) | 0x1000);
        return;
    }

    Status &= ~0x5000;
    if (!(Command & 0x20) == !(Status & 0x8000))
        HwScheduleWaits = 0;
    else if (HwScheduleWaits++ >= HwScheduleLag)
        Status ^= 0x8000;
    Status |= (Command & 0x10) ? 0x4000 : 0;
    HwSetOp(OP_STATUS, Status);

    if (Status & 0x4000)
        HwRunPeriodic(Frame);
    if (Status & 0x8000)
        HwRunAsync();
    else
        HwLastRingLength = 0;

    HwFrames++;
    Frame = (Frame + 1) & 0x3FFF;
    HwSetOp(OP_FRAME, Frame);
    if (!(Frame & 0x1FFF))
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 8);
}

static VOID HwRun(ULONG Microframes)
{
    while (Microframes--)
        HwStep();
}

/* Time goes on with every register access, stall and wait */
static VOID HwPass(ULONG MicroSeconds)
{
    HostSetInterruptTime(HostGetInterruptTime() + MicroSeconds * 10ull);
    HostSetSystemTime(HostGetInterruptTime() + 0x1D00000000000000ull);
    HwMicroSeconds += MicroSeconds;
    while (HwMicroSeconds >= 125)
    {
        HwMicroSeconds -= 125;
        HwStep();
    }
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds) { HwPass(MicroSeconds); }

static ULONG HwOffset(volatile VOID *Register)
{
    ULONG_PTR Offset = (ULONG_PTR)Register - (ULONG_PTR)HwRegisters;

    if (Offset >= sizeof(HwRegisters))
        HostFail("an access at %p, which is no register", Register);
    if (HwUnmapped)
        HostFail("an access at %#x after the registers are given back", (ULONG)Offset);
    return (ULONG)Offset;
}

ULONG HwRead(volatile ULONG *Register)
{
    ULONG Offset = HwOffset(Register);

    HwPass(1);
    if (HwGone)
        return MAXULONG;
    if (HostGetInterruptTime() < HwPortResetEnd && Offset >= HW_CAPLENGTH + OP_PORT && Offset < HW_CAPLENGTH + OP_PORT + HwPorts * 4)
        return (HwRegisters[Offset / 4] & ~4) | 0x100;
    if (Offset == HW_CAPLENGTH + OP_COMMAND && (HwOp(OP_COMMAND) & 2) && !HwResetStuck && HwResetReads++ >= 3)
        HwResetRegisters();
    return HwRegisters[Offset / 4];
}

UCHAR HwReadByte(volatile UCHAR *Register)
{
    ULONG Offset = HwOffset(Register);

    HwPass(1);
    return HwGone ? 0xFF : ((PUCHAR)HwRegisters)[Offset];
}

static VOID HwWritePort(ULONG Port, ULONG Value)
{
    ULONG Old = HwOp(OP_PORT + (Port - 1) * 4), New = Old & ~(Value & 0x2A);
    ULONG Plain = 0x7FC000 | (HwTdi ? 0 : 0x2000) | (HwPortPower ? 0x1000 : 0);

    if ((Value & 0x104) == 0x104)
        HwBad("a port is reset without the enable bit written as 0");
    if (HwTdi && (Value & 0x2000))
        HwBad("a port goes to a companion that does not exist");
    if ((Value & ~Old & 0x100) && (HwOp(OP_STATUS) & 0x1000))
        HwBad("a port is reset while the controller stands");
    if ((Value & ~Old & 0x40) && !(Old & 0x80))
        HwBad("a port is resumed that is not suspended");
    if (Value & ~Old & 0x140)
        HwPortSince[Port] = HostGetInterruptTime();
    if (Old & ~Value & 0x100)
    {
        HwPortResets[Port]++;
        HwPortResetTime[Port] = (ULONG)((HostGetInterruptTime() - HwPortSince[Port]) / 10);
    }
    if (Old & ~Value & 0x40)
    {
        HwPortResumes[Port]++;
        HwPortResumeTime[Port] = (ULONG)((HostGetInterruptTime() - HwPortSince[Port]) / 10);
    }

    New = (New & ~Plain) | (Value & Plain);
    if (!(Value & 4))
        New &= ~4;
    if ((Value & 0x80) && (New & 4))
        New |= 0x80;
    if (Value & 0x40)
        New |= 0x40;
    else if (New & 0x40)
        New &= ~0xC0;
    if ((Value & 0x100) && (New & 0x1000))
    {
        New = (New | 0x100) & ~0xC4;
    }
    else if ((Old & 0x100) && !(Value & 0x100) && !(HwPortResetStuck & (1u << Port)))
    {
        New &= ~0x100;
        HwPortResetEnd = HostGetInterruptTime() + HwPortResetLag * 10ull;
        if (HwPortDevice[Port] == 3 || (HwTdi && HwPortDevice[Port]))
            New |= 4;
    }
    HwUpdatePort(Port, New);
}

VOID HwWrite(volatile ULONG *Register, ULONG Value)
{
    ULONG Offset = HwOffset(Register), Old, Port;

    HwPass(1);
    if (HwGone)
        return;
    if (Offset < HW_CAPLENGTH)
    {
        HwBad("a write to the capability registers");
        return;
    }
    Offset -= HW_CAPLENGTH;
    Old = HwOp(Offset);

    switch (Offset)
    {
        case OP_COMMAND:
            if (Value & 2)
            {
                HwResets++;
                HwResetReads = 0;
                if (!(HwOp(OP_STATUS) & 0x1000))
                    HwResetWhileRunning++;
                HwSetOp(Offset, 2);
                HwSetOp(OP_STATUS, 0x1000);
                break;
            }
            if ((Value & 0x40) && !(Old & 0x40) && !(HwOp(OP_STATUS) & 0x8000))
                HwBad("the doorbell is rung while the asynchronous schedule stands");
            if ((Value ^ Old) & 0x20 && (HwOp(OP_STATUS) & 0x1000) == 0 && !!(Old & 0x20) != !!(HwOp(OP_STATUS) & 0x8000) && HwScheduleLag != MAXULONG)
                HwBad("the asynchronous schedule is switched before the last switch is through");
            if ((Value ^ Old) & 0x10 && (HwOp(OP_STATUS) & 0x1000) == 0 && !!(Old & 0x10) != !!(HwOp(OP_STATUS) & 0x4000))
                HwBad("the periodic schedule is switched before the last switch is through");
            if (Old & ~Value & 0x20)
                HwAsyncStops++;
            HwSetOp(Offset, Value | (HwDoorbellClears ? 0 : Old & 0x40));
            break;

        case OP_STATUS:
            HwSetOp(Offset, Old & ~(Value & 0x3F));
            break;

        case OP_PERIODIC:
            if (Value & 0xFFF)
                HwBad("the frame list is not at a page");
            HwSetOp(Offset, Value);
            break;

        case OP_ASYNC:
            if (HwOp(OP_STATUS) & 0x8000)
                HwBad("the asynchronous list address is written while the schedule runs");
            HwSetOp(Offset, Value & ~0x1F);
            break;

        case OP_CONFIG:
            if (Value & ~1)
                HwBad("the configuration flag is written like a port");
            HwSetOp(Offset, Value & 1);
            for (Port = 1; Port <= HwPorts && ((Value ^ Old) & 1); Port++)
                HwUpdatePort(Port, (Value & 1) ? HwOp(OP_PORT + (Port - 1) * 4) & ~0x2000 : HwOp(OP_PORT + (Port - 1) * 4) | 0x2000);
            break;

        default:
            if (Offset >= OP_PORT && Offset < OP_PORT + HwPorts * 4)
                HwWritePort((Offset - OP_PORT) / 4 + 1, Value);
            else
                HwSetOp(Offset, Value);
            break;
    }
}

/* The port driver */
static PUSBPORT_REGISTRATION_PACKET Packet;
static PUCHAR Extension;
static ULONG RootHubCalls, EndpointCalls, SoftInterrupts, ResetRequests, SurpriseRemovals, BugChecks, WaitedMs;
static UCHAR ConfigSpace[256];
static BOOLEAN ConfigFails;
static ULONG BiosReleasesAfter, BiosReads, ConfigReads;
static ULONG RegistryIdle = MAXULONG;

typedef struct _TEST_CALLBACK
{
    ASYNC_TIMER_CALLBACK *Routine;
    ULONG64 Due;
    UCHAR Context[64];
} TEST_CALLBACK;

static TEST_CALLBACK Callbacks[32];
static ULONG CallbackCount;
static BOOLEAN CallbackFails;

typedef struct _TEST_TRANSFER
{
    PVOID Miniport;
    USBPORT_TRANSFER_PARAMETERS Parameters;
    PUSBPORT_SCATTER_GATHER_LIST Sg;
    ULONG Completions, Length, Data, Order, LastElement;
    USBD_STATUS Status;
    BOOLEAN IsQueued;
} TEST_TRANSFER, *PTEST_TRANSFER;

static ULONG CompletionOrder;

static VOID NTAPI PortCompleteTransfer(PVOID Ext, PVOID Endpoint, PVOID Parameters, USBD_STATUS Status, ULONG Length)
{
    PTEST_TRANSFER Transfer = CONTAINING_RECORD(Parameters, TEST_TRANSFER, Parameters);

    Transfer->Completions++;
    Transfer->Status = Status;
    Transfer->Length = Length;
    Transfer->Order = ++CompletionOrder;
    Transfer->IsQueued = FALSE;
}

static ULONG NTAPI PortInvalidateController(PVOID Ext, ULONG Type)
{
    if (Type == USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT)
        SoftInterrupts++;
    else if (Type == USBPORT_INVALIDATE_CONTROLLER_RESET)
        ResetRequests++;
    else
        SurpriseRemovals++;
    return 0;
}

static ULONG NTAPI PortInvalidateRootHub(PVOID Ext) { RootHubCalls++; return 0; }
static ULONG NTAPI PortInvalidateEndpoint(PVOID Ext, PVOID Endpoint) { EndpointCalls++; return 0; }
static VOID NTAPI PortBugCheck(PVOID Ext) { BugChecks++; HostFail("the miniport gives up"); }

/* What happens during the next wait */
static VOID (*WaitHook)(VOID);

static NTSTATUS NTAPI PortWait(PVOID Ext, ULONG Milliseconds)
{
    VOID (*Hook)(VOID) = WaitHook;

    WaitedMs += Milliseconds;
    HwPass(Milliseconds * 1000);
    WaitHook = NULL;
    if (Hook)
        Hook();
    return STATUS_SUCCESS;
}

static PVOID NTAPI PortMap(ULONG Address, PVOID Ext, PVOID Endpoint) { return HwMap(Address); }

static ULONG NTAPI PortRequestCallback(PVOID Ext, ULONG Milliseconds, PVOID Context, SIZE_T Length, ASYNC_TIMER_CALLBACK *Routine)
{
    if (CallbackFails)
        return 1;
    if (CallbackCount == RTL_NUMBER_OF(Callbacks) || Length > sizeof(Callbacks[0].Context))
        HostFail("too many callbacks");
    Callbacks[CallbackCount].Routine = Routine;
    Callbacks[CallbackCount].Due = HostGetInterruptTime() + Milliseconds * 10000ull;
    memcpy(Callbacks[CallbackCount++].Context, Context, Length);
    return 0;
}

static MPSTATUS NTAPI PortConfigSpace(PVOID Ext, BOOLEAN IsRead, PVOID Buffer, ULONG Offset, ULONG Length)
{
    if (ConfigFails)
        return MP_STATUS_FAILURE;
    if (Offset + Length > sizeof(ConfigSpace))
        HostFail("configuration space ends at 256");
    if (Offset % Length)
        HwBad("a register of the configuration space is not read as a whole");
    HwPass(1);
    if (!IsRead)
    {
        memcpy(ConfigSpace + Offset, Buffer, Length);
        return MP_STATUS_SUCCESS;
    }
    if (++ConfigReads > 2000000)
        HostFail("the capability list has no end");
    /* The firmware lets go some time after it was asked */
    if (Length == 4 && ConfigSpace[Offset] == 1 && (ConfigSpace[Offset + 3] & 1) && BiosReads++ >= BiosReleasesAfter)
        ConfigSpace[Offset + 2] &= ~1;
    memcpy(Buffer, ConfigSpace + Offset, Length);
    return MP_STATUS_SUCCESS;
}

static MPSTATUS NTAPI PortRegistry(PVOID Ext, BOOL Software, PCWSTR Name, SIZE_T NameLength, PVOID Buffer, SIZE_T Length)
{
    ULONG Value = Name[0] == L'E' ? RegistryIdle : MAXULONG;

    if (Value == MAXULONG)
        return MP_STATUS_UNSUCCESSFUL;
    memcpy(Buffer, &Value, min(Length, sizeof(Value)));
    return MP_STATUS_SUCCESS;
}

ULONG NTAPI USBPORT_GetHciMn(VOID) { return USBPORT_HCI_MN; }

NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT DriverObject, ULONG Version, PUSBPORT_REGISTRATION_PACKET RegistrationPacket)
{
    HOST_CHECK(Version == USB20_MINIPORT_INTERFACE_VERSION);
    Packet = RegistrationPacket;
    Packet->UsbPortInvalidateRootHub = PortInvalidateRootHub;
    Packet->UsbPortInvalidateEndpoint = PortInvalidateEndpoint;
    Packet->UsbPortCompleteTransfer = PortCompleteTransfer;
    Packet->UsbPortGetMappedVirtualAddress = PortMap;
    Packet->UsbPortRequestAsyncCallback = PortRequestCallback;
    Packet->UsbPortReadWriteConfigSpace = PortConfigSpace;
    Packet->UsbPortGetMiniportRegistryKeyValue = PortRegistry;
    Packet->UsbPortWait = PortWait;
    Packet->UsbPortInvalidateController = PortInvalidateController;
    Packet->UsbPortBugCheck = PortBugCheck;
    return STATUS_SUCCESS;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = 0xFEBF0000;
    return Physical;
}

/* Runs what is due within the time given, and lets it pass */
static VOID RunCallbacks(ULONG Milliseconds)
{
    ULONG64 End = HostGetInterruptTime() + Milliseconds * 10000ull;
    TEST_CALLBACK Next;
    ULONG i, First;

    for (;;)
    {
        for (First = MAXULONG, i = 0; i < CallbackCount; i++)
        {
            if (Callbacks[i].Due <= End && (First == MAXULONG || Callbacks[i].Due < Callbacks[First].Due))
                First = i;
        }
        if (First == MAXULONG)
            break;
        Next = Callbacks[First];
        Callbacks[First] = Callbacks[--CallbackCount];
        if (HostGetInterruptTime() < Next.Due)
            HwPass((ULONG)((Next.Due - HostGetInterruptTime()) / 10));
        Next.Routine(Extension, Next.Context);
    }
    if (HostGetInterruptTime() < End)
        HwPass((ULONG)((End - HostGetInterruptTime()) / 10));
}

static USBPORT_RESOURCES Resources;

static DRIVER_OBJECT Driver;

static VOID LoadDriver(VOID)
{
    static UNICODE_STRING Path;
    ULONG Cap;

    Memory = mmap(NULL, PA_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    HostSetInterruptTime(10000000);
    HwPortResetEnd = 0;
    HOST_CHECK(DriverEntry(&Driver, &Path) == STATUS_SUCCESS && Packet);
    Extension = calloc(1, Packet->MiniPortExtensionSize);

    Cap = HwPorts | (HwPortPower << 4) | (HwPortRoute << 7) | (HwPortsPerCompanion << 8) | (HwCompanions << 12) | (HwDebugPort << 20);
    HwRegisters[0] = 0x01000000 | HW_CAPLENGTH;
    HwRegisters[1] = Cap;
    HwRegisters[2] = (HwHostPc ? 0x20000 : 0) | (HwExtended << 8);
    HwResetRegisters();

    Resources.ResourcesTypes = USBPORT_RESOURCES_MEMORY | USBPORT_RESOURCES_INTERRUPT;
    Resources.ResourceBase = HwRegisters;
    Resources.IoSpaceLength = sizeof(HwRegisters);
    Resources.StartVA = (ULONG_PTR)Memory + PA_RESOURCES;
    Resources.StartPA = PA_BASE + PA_RESOURCES;
    Resources.Reserved = HwTdi ? USBPORT_RES_INTEGRATED_TT : 0;
    HOST_CHECK(Packet->MiniPortResourcesSize <= PA_PIPES);
    memset((PVOID)Resources.StartVA, 0xCC, Packet->MiniPortResourcesSize);
}

static VOID StartController(VOID)
{
    MPSTATUS Status;

    LoadDriver();
    Status = Packet->StartController(Extension, &Resources);
    HOST_CHECK_MSG(Status == MP_STATUS_SUCCESS, "the controller does not start, %u", Status);
    if (Status)
        HostFail("no controller");
    Packet->EnableInterrupts(Extension);
}

/* The hub driver switches the ports on */
static VOID PowerPorts(VOID)
{
    USHORT Port;

    for (Port = 1; Port <= HwPorts; Port++)
        HOST_CHECK(Packet->RH_SetFeaturePortPower(Extension, Port) == MP_STATUS_SUCCESS);
}

/* An endpoint with the device behind it */
typedef struct _TEST_PIPE
{
    PVOID Endpoint;
    PHW_PIPE Hw;
    USBPORT_ENDPOINT_PROPERTIES Properties;
    ULONG Number;
} TEST_PIPE, *PTEST_PIPE;

static ULONG PipesOpened;

/* The place that the next pipe takes, when it is not a new one */
static ULONG OpenAt = MAXULONG;

static BOOLEAN ExactBuffers;

/* The miniport decides where in the memory of an endpoint it is */
static PULONG QueueHeadOf(PTEST_PIPE Pipe)
{
    ULONG_PTR Place = Pipe->Properties.BufferVA;
    PULONG Qh;

    for (; Place < Pipe->Properties.BufferVA + Pipe->Properties.BufferLength; Place += 0x20)
    {
        Qh = (PULONG)Place;
        if ((Qh[1] & 0x7F) == Pipe->Hw->Address && ((Qh[1] >> 16) & 0x7FF) == Pipe->Hw->MaxPacket)
            return Qh;
    }
    HOST_CHECK_MSG(FALSE, "no queue head for the endpoint");
    return (PULONG)Pipe->Properties.BufferVA;
}

static MPSTATUS TryOpen(PTEST_PIPE Pipe, ULONG Type, USB_DEVICE_SPEED Speed, BOOLEAN In, ULONG MaxPacket, UCHAR Period, ULONG Offset)
{
    USBPORT_ENDPOINT_REQUIREMENTS Requirements = { 0 };
    MPSTATUS Status;
    ULONG Place;

    memset(Pipe, 0, sizeof(*Pipe));
    if (OpenAt == MAXULONG && HwPipeCount == RTL_NUMBER_OF(HwPipes))
        HostFail("too many pipes");
    Place = OpenAt == MAXULONG ? HwPipeCount++ : OpenAt;
    Pipe->Number = PipesOpened++ % ((PA_DATA - PA_PIPES) / PA_PIPE_SIZE);
    Pipe->Endpoint = calloc(1, Packet->MiniPortEndpointSize);
    Pipe->Hw = &HwPipes[Place];
    memset(Pipe->Hw, 0, sizeof(*Pipe->Hw));

    Pipe->Properties.TransferType = Type;
    Pipe->Properties.DeviceSpeed = Speed;
    Pipe->Properties.DeviceAddress = 4 + Place % 100;
    Pipe->Properties.EndpointAddress = Type == USBPORT_TRANSFER_TYPE_CONTROL ? 0 : 1 + Place % 15;
    Pipe->Properties.MaxPacketSize = MaxPacket;
    Pipe->Properties.TotalMaxPacketSize = (USHORT)MaxPacket;
    Pipe->Properties.TransactionPerMicroframe = 1;
    Pipe->Properties.Period = Period;
    Pipe->Properties.ScheduleOffset = Offset;
    Pipe->Properties.Direction = In ? 0 : USBPORT_TRANSFER_DIRECTION_OUT;
    if (Speed != UsbHighSpeed)
    {
        Pipe->Properties.HubAddr = 9;
        Pipe->Properties.PortNumber = 5;
        Pipe->Properties.TtPortNumber = 4;
        if (Type == USBPORT_TRANSFER_TYPE_INTERRUPT)
        {
            Pipe->Properties.InterruptScheduleMask = 0x02;
            Pipe->Properties.SplitCompletionMask = 0x38;
        }
    }

    Packet->QueryEndpointRequirements(Extension, &Pipe->Properties, &Requirements);
    HOST_CHECK(Requirements.HeaderBufferSize && Requirements.HeaderBufferSize <= PA_PIPE_SIZE - 0x1000);
    Pipe->Properties.BufferVA = (ULONG_PTR)Memory + PA_PIPES + Pipe->Number * PA_PIPE_SIZE;
    Pipe->Properties.BufferPA = PA_BASE + PA_PIPES + Pipe->Number * PA_PIPE_SIZE;
    /* The port driver allocates pages and has a header of its own in the last one */
    Pipe->Properties.BufferLength = ExactBuffers ? Requirements.HeaderBufferSize : ROUND_TO_PAGES(Requirements.HeaderBufferSize + 0x40) - 0x40;
    Pipe->Properties.MaxTransferSize = Requirements.MaxTransferSize;
    /* After a restart in place the endpoints are opened again with the memory that they have */
    memset((PVOID)Pipe->Properties.BufferVA, 0xCC, PA_PIPE_SIZE);

    Pipe->Hw->Address = (UCHAR)Pipe->Properties.DeviceAddress;
    Pipe->Hw->Endpoint = (UCHAR)Pipe->Properties.EndpointAddress;
    Pipe->Hw->Speed = Speed == UsbHighSpeed ? 2 : Speed == UsbLowSpeed ? 1 : 0;
    Pipe->Hw->In = In;
    Pipe->Hw->MaxPacket = MaxPacket;
    Pipe->Hw->Hub = Speed == UsbHighSpeed ? 0 : 9;
    Pipe->Hw->Port = Speed == UsbHighSpeed ? 0 : 4;
    Pipe->Hw->StartMask = Pipe->Properties.InterruptScheduleMask;
    Pipe->Hw->CompleteMask = Pipe->Properties.SplitCompletionMask;

    Status = Packet->OpenEndpoint(Extension, &Pipe->Properties, Pipe->Endpoint);

    /* The miniport chooses the microframes of a high speed endpoint */
    if (Status == MP_STATUS_SUCCESS && Type == USBPORT_TRANSFER_TYPE_INTERRUPT && Speed == UsbHighSpeed)
        Pipe->Hw->StartMask = (UCHAR)QueueHeadOf(Pipe)[2];
    return Status;
}

/* The queue head is in the schedule at once, or when the controller has answered */
static VOID SetState(PTEST_PIPE Pipe, ULONG State)
{
    ULONG i;

    Packet->SetEndpointState(Extension, Pipe->Endpoint, State);
    for (i = 0; i < 2000 && Packet->GetEndpointState(Extension, Pipe->Endpoint) != State; i++)
        HwRun(1);
    HOST_CHECK_MSG(i < 2000, "the endpoint never gets to state %u", State);
    HwRun(16);
}

static VOID Open(PTEST_PIPE Pipe, ULONG Type, USB_DEVICE_SPEED Speed, BOOLEAN In, ULONG MaxPacket, UCHAR Period, ULONG Offset)
{
    MPSTATUS Status = TryOpen(Pipe, Type, Speed, In, MaxPacket, Period, Offset);

    HOST_CHECK_MSG(Status == MP_STATUS_SUCCESS, "type %u, speed %u: open fails with %u", Type, Speed, Status);
    SetState(Pipe, USBPORT_ENDPOINT_ACTIVE);
}

/* A list of pages in reverse order of their addresses, so that a page that is not looked up shows */
static PUSBPORT_SCATTER_GATHER_LIST MapData(ULONG Data, ULONG Offset, ULONG Length)
{
    ULONG Pages = Length ? (Offset + Length + 0xFFF) / 0x1000 : 0, i, Done = 0, Part;
    PUSBPORT_SCATTER_GATHER_LIST Sg = calloc(1, sizeof(*Sg) + Pages * sizeof(Sg->SgElement[0]));

    HOST_CHECK(Data + Pages * 0x1000 <= PA_SIZE - PA_DATA);
    Sg->SgElementCount = Pages;
    for (i = 0; i < Pages; i++)
    {
        Part = min(Length - Done, 0x1000 - (i ? 0 : Offset));
        Sg->SgElement[i].SgPhysicalAddress.QuadPart = PA_BASE + PA_DATA + Data + (Pages - 1 - i) * 0x1000 + (i ? 0 : Offset);
        Sg->SgElement[i].SgTransferLength = Part;
        Sg->SgElement[i].SgOffset = Done;
        Done += Part;
    }
    return Sg;
}

static PUCHAR DataByte(PTEST_TRANSFER Transfer, ULONG Position)
{
    PUSBPORT_SCATTER_GATHER_LIST Sg = Transfer->Sg;
    ULONG i = Position >= Sg->SgElement[Transfer->LastElement].SgOffset ? Transfer->LastElement : 0;

    for (; Position >= Sg->SgElement[i].SgOffset + Sg->SgElement[i].SgTransferLength; i++);
    Transfer->LastElement = i;
    return Memory + (Sg->SgElement[i].SgPhysicalAddress.LowPart - PA_BASE) + (Position - Sg->SgElement[i].SgOffset);
}

static VOID PrepareTransfer(PTEST_TRANSFER Transfer, BOOLEAN In, ULONG Data, ULONG Offset, ULONG Length)
{
    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->Miniport = malloc(Packet->MiniPortTransferSize);
    memset(Transfer->Miniport, 0xCC, Packet->MiniPortTransferSize);
    Transfer->Data = Data;
    Transfer->Parameters.TransferBufferLength = Length;
    Transfer->Parameters.TransferFlags = In ? USBD_TRANSFER_DIRECTION_IN : USBD_TRANSFER_DIRECTION_OUT;
    Transfer->Sg = MapData(Data, Offset, Length);
}

/* The bytes of an OUT transfer continue the pattern at Position */
static VOID FillData(PTEST_TRANSFER Transfer, PTEST_PIPE Pipe, ULONG Position)
{
    ULONG i;

    for (i = 0; i < Transfer->Parameters.TransferBufferLength; i++)
        *DataByte(Transfer, i) = HwPattern(Pipe->Hw->Address + Pipe->Hw->Endpoint, Position + i);
}

static BOOLEAN DataIs(PTEST_TRANSFER Transfer, PTEST_PIPE Pipe, ULONG Position, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        if (*DataByte(Transfer, i) != HwPattern(Pipe->Hw->Address + Pipe->Hw->Endpoint, Position + i))
            return FALSE;
    }
    return TRUE;
}

static MPSTATUS Submit(PTEST_PIPE Pipe, PTEST_TRANSFER Transfer)
{
    MPSTATUS Status = Packet->SubmitTransfer(Extension, Pipe->Endpoint, &Transfer->Parameters, Transfer->Miniport, Transfer->Sg);

    Transfer->IsQueued = Status == MP_STATUS_SUCCESS;
    return Status;
}

/* What the port driver does: a busy endpoint is asked again after the next interrupt */
static MPSTATUS SubmitLater(PTEST_PIPE Pipe, PTEST_TRANSFER Transfer)
{
    MPSTATUS Status = MP_STATUS_BUSY;
    ULONG i;

    for (i = 0; i < 100 && Status == MP_STATUS_BUSY; i++)
    {
        if (i)
            HwRun(2);
        Status = Submit(Pipe, Transfer);
    }
    return Status;
}

/* The interrupt with its DPC, as the port driver runs them */
static BOOLEAN Interrupt(VOID)
{
    if (!Packet->InterruptService(Extension))
        return FALSE;
    Packet->DisableInterrupts(Extension);
    Packet->InterruptDpc(Extension, TRUE);
    return TRUE;
}

static VOID RunUntilDone(PTEST_PIPE Pipe, PTEST_TRANSFER Transfer)
{
    ULONG i;

    for (i = 0; i < 40000 && !Transfer->Completions; i++)
    {
        HwRun(1);
        Packet->PollEndpoint(Extension, Pipe->Endpoint);
    }
}

static VOID FreeTransfer(PTEST_TRANSFER Transfer)
{
    /* The miniport has no business with it any more */
    memset(Transfer->Miniport, 0xCC, Packet->MiniPortTransferSize);
    free(Transfer->Miniport);
    free(Transfer->Sg);
    Transfer->Miniport = Transfer->Sg = NULL;
}

static ULONG Abort(PTEST_PIPE Pipe, PTEST_TRANSFER Transfer)
{
    ULONG Length = 0;

    Packet->AbortTransfer(Extension, Pipe->Endpoint, Transfer->Miniport, &Length);
    Transfer->IsQueued = FALSE;
    return Length;
}

static ULONG Random(ULONG Limit)
{
    static ULONG64 Seed = 0x9E3779B97F4A7C15ull;

    Seed ^= Seed << 13;
    Seed ^= Seed >> 7;
    Seed ^= Seed << 17;
    return (ULONG)((Seed >> 20) % Limit);
}

/* Every case has a process of its own, a hang ends after a minute. With a number only that case runs */
static int RunCases(VOID (*const Cases[])(VOID), const PCSTR *Names, ULONG Count, int argc, char **argv)
{
    ULONG i;
    pid_t Child;
    int Status;

    for (i = 0; i < Count; i++)
    {
        if (argc > 1 && (ULONG)atoi(argv[1]) != i)
            continue;
        fflush(stdout);
        Child = fork();
        if (!Child)
        {
            alarm(60);
            HostChecks = HostCheckFailures = 0;
            Cases[i]();
            printf("%s: ", Names[i]);
            Status = HOST_CHECK_DONE();
            fflush(stdout);
            _exit(Status);
        }
        waitpid(Child, &Status, 0);
        HOST_CHECK_MSG(WIFEXITED(Status) && !WEXITSTATUS(Status), "case %u, %s, status %#x", i, Names[i], Status);
    }
    return HOST_CHECK_DONE();
}
