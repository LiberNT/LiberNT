/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the driver know about each other
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <windef.h>
#include <hubbusif.h>
#include <usbbusif.h>
#include <usbdlib.h>
#include <drivers/usbport/usbmport.h>
#include "ehciregs.h"
#include "tdi.h"

#define EHCI_PAGE 0x1000u
#define EHCI_MOST_PORTS 15

/* The frame list repeats itself after so many frames */
#define EHCI_ROUND 32

/* In microseconds */
#define EHCI_MICROFRAME 125

/* Times of the port driver are in milliseconds, those of the system in 100 ns */
#define EHCI_MS(Count) ((Count) * 10000ull)

/* A transfer: some slots one after the other in the ring of its pipe */
typedef struct _EHCI_JOB
{
    LIST_ENTRY Link;
    /* What the port driver knows it by */
    PUSBPORT_TRANSFER_PARAMETERS Ticket;
    ULONG First;
    ULONG Count;
    ULONG Exit;
    ULONG Done;
    ULONG Transferred;
    USBD_STATUS Status;
    BOOLEAN IsOver;
} EHCI_JOB, *PEHCI_JOB;

typedef enum _EHCI_PLACE
{
    EhciOutside,
    EhciScheduled,
    /* Out of the ring, but the controller can still hold it */
    EhciLeaving
} EHCI_PLACE;

/* An endpoint. Its memory holds the slots, the queue head and, for a control endpoint, a setup packet for each slot */
typedef struct _EHCI_PIPE
{
    LIST_ENTRY Link;
    LIST_ENTRY Jobs;
    PEHCI_QH Head;
    PEHCI_QTD Slots;
    PUSB_DEFAULT_PIPE_SETUP_PACKET Setups;
    /* Of the queue head. The slots end there */
    ULONG Address;
    ULONG SlotCount;
    ULONG Fill;
    ULONG PacketSize;
    ULONG Type;
    ULONG Node;
    EHCI_PLACE Place;
    ULONGLONG LeavesSince;
    BOOLEAN IsIn;
    BOOLEAN IsActive;
    BOOLEAN IsRemoved;
} EHCI_PIPE, *PEHCI_PIPE;

typedef enum _EHCI_PHASE
{
    EhciPortQuiet,
    EhciPortInReset,
    EhciPortAfterReset,
    EhciPortInResume,
    EhciPortAfterResume
} EHCI_PHASE;

typedef struct _EHCI_PORT
{
    EHCI_PHASE Phase;
    /* Changes that the register does not know */
    BOOLEAN HasEndedReset;
    BOOLEAN HasEndedSuspend;
    /* Whether the hub driver has heard of the device, and what it was told last */
    BOOLEAN IsDeviceKnown;
    BOOLEAN IsDeviceReported;
    BOOLEAN IsSuspended;
    /* The chirp has shown that its device is a high speed one */
    BOOLEAN IsSorted;
    /* While the controller sleeps */
    BOOLEAN IsHeld;
    BOOLEAN WasAway;
    USBPORT_COMPANION_PORT_INFO Companion;
} EHCI_PORT, *PEHCI_PORT;

typedef struct _EHCI_HOST
{
    PUCHAR Registers;
    volatile ULONG *FrameList;
    ULONG FrameListAddress;

    /* USBCMD as it was written last, and the schedules that it should have on */
    ULONG Command;
    ULONG Needed;
    ULONG NeverOff;
    ULONGLONG LastUse;

    BOOLEAN IsRunning;
    BOOLEAN IsAsleep;
    BOOLEAN IsGone;
    BOOLEAN AreInterruptsOn;
    BOOLEAN IsHubListening;
    BOOLEAN HasTranslator;
    BOOLEAN HasHostPc;
    BOOLEAN HasPortPower;
    volatile LONG Events;
    volatile ULONG LastFrame;

    /* The asynchronous schedule is a ring behind this queue head */
    EHCI_PIPE Ring;
    LIST_ENTRY Waiting;
    LIST_ENTRY Ringing;
    BOOLEAN IsRingGivenUp;

    /* The pipes for every Period-th frame from Offset on are at Period + Offset */
    LIST_ENTRY Nodes[2 * EHCI_ROUND];
    ULONG FramePipes;

    ULONG PortCount;
    ULONG DebugPort;
    EHCI_PORT Ports[EHCI_MOST_PORTS + 1];
} EHCI_HOST, *PEHCI_HOST;

/* What the controller reads for as long as it runs. The frame list needs a page of its own */
typedef struct _EHCI_MEMORY
{
    EHCI_QH Ring;
    UCHAR Unused[EHCI_PAGE - sizeof(EHCI_QH)];
    volatile ULONG Frames[FRAME_LIST_LENGTH];
} EHCI_MEMORY, *PEHCI_MEMORY;

C_ASSERT(FIELD_OFFSET(EHCI_MEMORY, Frames) == EHCI_PAGE);

/* The port driver writes its functions into the packet */
extern USBPORT_REGISTRATION_PACKET EhciPacket;

FORCEINLINE ULONG EhciRead(PEHCI_HOST Host, ULONG Register)
{
    return READ_REGISTER_ULONG((volatile ULONG *)(Host->Registers + Register));
}

FORCEINLINE VOID EhciWrite(PEHCI_HOST Host, ULONG Register, ULONG Value)
{
    WRITE_REGISTER_ULONG((volatile ULONG *)(Host->Registers + Register), Value);
}

/* The controller can follow a link as soon as it is written */
FORCEINLINE VOID EhciSetLink(volatile ULONG *Link, ULONG Value)
{
    if (*Link == Value)
        return;
    KeMemoryBarrier();
    *Link = Value;
}

/* host.c */
BOOLEAN EhciAwait(PEHCI_HOST Host, ULONG Register, ULONG Mask, ULONG Value, ULONG Microframes);
VOID EhciHalt(PEHCI_HOST Host);
MPSTATUS NTAPI EhciStartController(PVOID Extension, PUSBPORT_RESOURCES Resources);
VOID NTAPI EhciStopController(PVOID Extension, BOOLEAN DisableInterrupts);
VOID NTAPI EhciSuspendController(PVOID Extension);
MPSTATUS NTAPI EhciResumeController(PVOID Extension);
VOID NTAPI EhciResetController(PVOID Extension);
VOID NTAPI EhciCheckController(PVOID Extension);

/* events.c */
VOID EhciWriteInterruptMask(PEHCI_HOST Host);
VOID EhciNoteFrame(PEHCI_HOST Host);
VOID EhciComeBack(PEHCI_HOST Host);
BOOLEAN NTAPI EhciInterruptService(PVOID Extension);
VOID NTAPI EhciInterruptDpc(PVOID Extension, BOOLEAN EnableInterrupts);
VOID NTAPI EhciEnableInterrupts(PVOID Extension);
VOID NTAPI EhciDisableInterrupts(PVOID Extension);
VOID NTAPI EhciFlushInterrupts(PVOID Extension);
VOID NTAPI EhciInterruptNextSOF(PVOID Extension);
VOID NTAPI EhciPollController(PVOID Extension);
VOID NTAPI EhciEnableHubInterrupt(PVOID Extension);
VOID NTAPI EhciDisableHubInterrupt(PVOID Extension);
ULONG NTAPI EhciGetFrameNumber(PVOID Extension);

/* ring.c */
VOID EhciMakeRing(PEHCI_HOST Host, PVOID Memory, ULONG Address);
VOID EhciEmptyRing(PEHCI_HOST Host);
VOID EhciEnterRing(PEHCI_HOST Host, PEHCI_PIPE Pipe);
VOID EhciLeaveRing(PEHCI_HOST Host, PEHCI_PIPE Pipe);
VOID EhciForceOut(PEHCI_HOST Host, PEHCI_PIPE Pipe);
VOID EhciUseSchedule(PEHCI_HOST Host, ULONG Schedule);
VOID EhciRestSchedules(PEHCI_HOST Host);
VOID EhciServeSchedules(PEHCI_HOST Host);
BOOLEAN EhciIsServiceDue(PEHCI_HOST Host);

/* frames.c */
VOID EhciMakeFrames(PEHCI_HOST Host);
VOID EhciEmptyFrames(PEHCI_HOST Host);
BOOLEAN EhciPlaceInFrames(PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties, PULONG Schedule);
VOID EhciEnterFrames(PEHCI_HOST Host, PEHCI_PIPE Pipe);
VOID EhciLeaveFrames(PEHCI_HOST Host, PEHCI_PIPE Pipe);
VOID EhciAwaitNextFrame(PEHCI_HOST Host);

/* pipe.c */
VOID NTAPI EhciQueryEndpointRequirements(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PUSBPORT_ENDPOINT_REQUIREMENTS Requirements);
MPSTATUS NTAPI EhciOpenEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint);
MPSTATUS NTAPI EhciReopenEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint);
VOID NTAPI EhciRebalanceEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint);
VOID NTAPI EhciCloseEndpoint(PVOID Extension, PVOID Endpoint, BOOLEAN IsLastPeriodic);
ULONG NTAPI EhciGetEndpointState(PVOID Extension, PVOID Endpoint);
VOID NTAPI EhciSetEndpointState(PVOID Extension, PVOID Endpoint, ULONG State);
ULONG NTAPI EhciGetEndpointStatus(PVOID Extension, PVOID Endpoint);
VOID NTAPI EhciSetEndpointStatus(PVOID Extension, PVOID Endpoint, ULONG Status);
VOID NTAPI EhciSetEndpointDataToggle(PVOID Extension, PVOID Endpoint, ULONG Toggle);

/* job.c */
VOID EhciMakeSlots(PEHCI_PIPE Pipe);
PEHCI_JOB EhciFindCurrentJob(PEHCI_PIPE Pipe);
MPSTATUS NTAPI EhciSubmitTransfer(PVOID Extension, PVOID Endpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID Transfer, PUSBPORT_SCATTER_GATHER_LIST List);
VOID NTAPI EhciAbortTransfer(PVOID Extension, PVOID Endpoint, PVOID Transfer, PULONG Length);
VOID NTAPI EhciPollEndpoint(PVOID Extension, PVOID Endpoint);

/* ports.c */
VOID EhciMakePorts(PEHCI_HOST Host, ULONG Structure, ULONGLONG Route);
VOID EhciPowerPorts(PEHCI_HOST Host);
MPSTATUS EhciSortPorts(PEHCI_HOST Host, ULONG Ports, ULONG PowerTime);
VOID EhciHoldPorts(PEHCI_HOST Host);
BOOLEAN EhciHavePortsKeptPower(PEHCI_HOST Host);
VOID EhciReleasePorts(PEHCI_HOST Host);
VOID EhciNoticeWakeUp(PEHCI_HOST Host);
BOOLEAN EhciHasPortWoken(PEHCI_HOST Host);
VOID NTAPI EhciGetRootHubData(PVOID Extension, PVOID Data);
MPSTATUS NTAPI EhciGetStatus(PVOID Extension, PUSHORT Status);
MPSTATUS NTAPI EhciGetHubStatus(PVOID Extension, PUSB_HUB_STATUS_AND_CHANGE Status);
MPSTATUS NTAPI EhciGetPortStatus(PVOID Extension, USHORT Number, PUSB_PORT_STATUS_AND_CHANGE Status);
MPSTATUS NTAPI EhciResetPort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciPowerPort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciEnablePort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciSuspendPort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciDisablePort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciUnpowerPort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciResumePort(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciClearEnableChange(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciClearConnectChange(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciClearResetChange(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciClearSuspendChange(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciClearOvercurrentChange(PVOID Extension, USHORT Number);
MPSTATUS NTAPI EhciChirpPort(PVOID Extension, USHORT Number);
VOID NTAPI EhciTakePortControl(PVOID Extension);
BOOLEAN NTAPI EhciQueryCompanionPortInfo(PVOID Extension, USHORT Number, PUSBPORT_COMPANION_PORT_INFO Info);
BOOLEAN NTAPI EhciQueryPortAttributes(PVOID Extension, USHORT Number, PULONG Attributes);
