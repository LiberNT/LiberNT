/*
 * PROJECT:     ReactOS USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBEHCI declarations
 * COPYRIGHT:   Copyright 2017-2018 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <windef.h>
#include <hubbusif.h>
#include <usbbusif.h>
#include <usbdlib.h>
#include <drivers/usbport/usbmport.h>
#include "hardware.h"
#include "tdi.h"

#define EHCI_MAX_CONTROL_TRANSFER   0x10000
#define EHCI_MAX_INTERRUPT_TRANSFER 0x10000
#define EHCI_MAX_BULK_TRANSFER      0x400000

/* A block of the memory that the port driver gives to an endpoint: the queue head, and behind it the descriptors */
#define EHCI_BLOCK_SIZE 0x80

/* Including the one behind the last transfer. A descriptor carries 15 KB at least, at any offset and packet size */
#define EHCI_SHORT_QUEUE_TDS 15
#define EHCI_BULK_QUEUE_TDS  319

C_ASSERT(EHCI_BULK_QUEUE_TDS > EHCI_MAX_BULK_TRANSFER / 0x3C00 + 1);
C_ASSERT(EHCI_SHORT_QUEUE_TDS > EHCI_MAX_CONTROL_TRANSFER / 0x3C00 + 3);

/* The controller reads the hardware part, the rest is that of the driver */
typedef union _EHCI_TD
{
    struct
    {
        EHCI_QUEUE_TD Hw;
        ULONG PhysicalAddress;
        union _EHCI_TD *Next;
        ULONG Length;
        USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    };
    UCHAR Block[EHCI_BLOCK_SIZE];
} EHCI_TD, *PEHCI_TD;

C_ASSERT(sizeof(EHCI_TD) == EHCI_BLOCK_SIZE);

typedef union _EHCI_QH
{
    struct
    {
        EHCI_QUEUE_HEAD Hw;
        ULONG PhysicalAddress;
        union _EHCI_QH *Next;
        union _EHCI_QH *Previous;
        struct _EHCI_ENDPOINT *Endpoint;
    };
    UCHAR Block[EHCI_BLOCK_SIZE];
} EHCI_QH, *PEHCI_QH;

C_ASSERT(sizeof(EHCI_QH) == EHCI_BLOCK_SIZE);

/* The periodic schedule is a tree: a frame starts at one of the 32 leaves, and twice as many share every level up */
#define EHCI_PERIODIC_LEAVES 32
#define EHCI_PERIODIC_HEADS  (2 * EHCI_PERIODIC_LEAVES - 1)

typedef struct _EHCI_HC_RESOURCES
{
    ULONG FrameList[EHCI_FRAME_LIST_LENGTH];
    EHCI_QH AsyncHead;
    EHCI_QH PeriodicHeads[EHCI_PERIODIC_HEADS];
} EHCI_HC_RESOURCES, *PEHCI_HC_RESOURCES;

C_ASSERT(FIELD_OFFSET(EHCI_HC_RESOURCES, AsyncHead) == PAGE_SIZE);

/* How far the controller is with the queue heads that were taken out of the asynchronous schedule */
typedef enum _EHCI_RECLAIM_STATE
{
    EhciReclaimIdle,
    EhciReclaimWaiting,
    EhciReclaimDoorbell,
    EhciReclaimStopping
} EHCI_RECLAIM_STATE;

/* The hold of the port driver's miniport lock covers everything but what the interrupt service routine changes */
typedef struct _EHCI_EXTENSION
{
    PEHCI_CAPABILITY_REGISTERS CapabilityRegisters;
    PEHCI_OPERATIONAL_REGISTERS Registers;
    PHYSICAL_ADDRESS RegisterBase;
    ULONG Structure;
    USHORT NumberOfPorts;
    BOOLEAN IsStarted;
    BOOLEAN IsSuspended;
    BOOLEAN HasIntegratedTt;
    BOOLEAN HasHostPc;
    BOOLEAN StopsIdleSchedule;
    UCHAR FrameLengthAdjustment;
    ULONG InterruptMask;

    /* The interrupt service routine */
    volatile LONG InterruptStatus;
    volatile LONG IsResetNeeded;
    ULONG FrameHighPart;

    /* Schedules. The enable bits of the command register that are wanted, and the queue heads in each schedule */
    PEHCI_HC_RESOURCES Resources;
    ULONG ResourcesPA;
    ULONG WantedSchedules;
    BOOLEAN IsScheduleLate;
    ULONG AsyncEndpoints;
    ULONG PeriodicEndpoints;
    EHCI_RECLAIM_STATE ReclaimState;
    ULONG ReclaimRequested;
    ULONG ReclaimRung;
    ULONG ReclaimDone;
    ULONGLONG ReclaimDeadline;

    /* Ports, a bit for each. Requests and callbacks change them side by side */
    volatile LONG ConnectChanges;
    volatile LONG ResetChanges;
    volatile LONG SuspendChanges;
    volatile LONG LastConnected;
    volatile LONG PortsChirped;
    volatile LONG PortsInReset;
    volatile LONG PortsInResume;
    volatile LONG PortsSuspended;

    /* What EHCI_SuspendController has found and done */
    BOOLEAN IsHaltedBySuspend;
    ULONG PortsAtCompanion;
    ULONG PortsToResume;
} EHCI_EXTENSION, *PEHCI_EXTENSION;

typedef struct _EHCI_ENDPOINT EHCI_ENDPOINT, *PEHCI_ENDPOINT;
struct _EHCI_ENDPOINT
{
    USBPORT_ENDPOINT_PROPERTIES Properties;
    PEHCI_QH QH;
    PEHCI_QH PeriodicHead;

    /* The queue ends with a descriptor that is not active. The next transfer starts with it and brings a new one */
    LIST_ENTRY Transfers;
    PEHCI_TD EndTD;
    PEHCI_TD FreeTDs;

    ULONG State;
    ULONG WantedState;
    ULONG ReclaimTicket;
    BOOLEAN IsInSchedule;
    BOOLEAN IsHalted;
};

/* CurrentTD is the first one that is not known to be done, CompletedLength counts those before it */
typedef struct _EHCI_TRANSFER EHCI_TRANSFER, *PEHCI_TRANSFER;
struct _EHCI_TRANSFER
{
    LIST_ENTRY Link;
    PUSBPORT_TRANSFER_PARAMETERS Parameters;
    PEHCI_TD FirstTD;
    PEHCI_TD CurrentTD;
    PEHCI_TD LastTD;
    ULONG CompletedLength;
};

extern USBPORT_REGISTRATION_PACKET EHCI_Port;

FORCEINLINE
BOOLEAN
EHCI_IsPeriodicEndpoint(
    _In_ PEHCI_ENDPOINT Endpoint)
{
    return Endpoint->Properties.TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT;
}

FORCEINLINE
BOOLEAN
EHCI_IsControlEndpoint(
    _In_ PEHCI_ENDPOINT Endpoint)
{
    return Endpoint->Properties.TransferType == USBPORT_TRANSFER_TYPE_CONTROL;
}

FORCEINLINE
ULONG
EHCI_ReverseBits(
    _In_ ULONG Value,
    _In_ ULONG Count)
{
    ULONG Result = 0;

    while (Count--)
    {
        Result = (Result << 1) | (Value & 1);
        Value >>= 1;
    }

    return Result;
}

/* A register of a controller that is gone reads as ones */
FORCEINLINE
BOOLEAN
EHCI_IsPresent(
    _In_ PEHCI_EXTENSION Extension)
{
    return READ_REGISTER_ULONG(&Extension->Registers->Command) != MAXULONG;
}

FORCEINLINE
VOID
EHCI_RequestSoftInterrupt(
    _In_ PEHCI_EXTENSION Extension)
{
    EHCI_Port.UsbPortInvalidateController(Extension, USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT);
}

#define EHCI_PORT_BIT(Port) ((LONG)(1u << ((Port) - 1)))

FORCEINLINE
PULONG
EHCI_GetPortRegister(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port)
{
    return &Extension->Registers->PortControl[Port - 1];
}

/* Returns the value that was read. A change bit is only written back, which clears it, when it is among the set ones */
FORCEINLINE
ULONG
EHCI_ChangePort(
    _In_ PEHCI_EXTENSION Extension,
    _In_ USHORT Port,
    _In_ ULONG ClearBits,
    _In_ ULONG SetBits)
{
    PULONG Register = EHCI_GetPortRegister(Extension, Port);
    ULONG Value = READ_REGISTER_ULONG(Register);

    if (Value != MAXULONG)
        WRITE_REGISTER_ULONG(Register, (Value & ~(EHCI_PORT_CHANGES | ClearBits)) | SetBits);

    return Value;
}

/* start.c */
VOID
EHCI_HaltController(
    _In_ PEHCI_EXTENSION Extension);

VOID
EHCI_RunController(
    _Inout_ PEHCI_EXTENSION Extension);

MPSTATUS
NTAPI
EHCI_StartController(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_RESOURCES Resources);

VOID
NTAPI
EHCI_StopController(
    _In_ PVOID MiniportExtension,
    _In_ BOOLEAN DisableInterrupts);

VOID
NTAPI
EHCI_ResetController(
    _In_ PVOID MiniportExtension);

/* power.c */
VOID
NTAPI
EHCI_SuspendController(
    _In_ PVOID MiniportExtension);

MPSTATUS
NTAPI
EHCI_ResumeController(
    _In_ PVOID MiniportExtension);

/* schedule.c */
VOID
EHCI_InitializeSchedule(
    _Inout_ PEHCI_EXTENSION Extension);

VOID
EHCI_WriteScheduleRegisters(
    _In_ PEHCI_EXTENSION Extension);

VOID
EHCI_UpdateSchedules(
    _Inout_ PEHCI_EXTENSION Extension);

/* The endpoints can be closed in any order after it, the controller must be halted */
VOID
EHCI_EmptySchedule(
    _Inout_ PEHCI_EXTENSION Extension);

VOID
EHCI_InsertEndpoint(
    _Inout_ PEHCI_EXTENSION Extension,
    _Inout_ PEHCI_ENDPOINT Endpoint);

VOID
EHCI_RemoveEndpoint(
    _Inout_ PEHCI_EXTENSION Extension,
    _Inout_ PEHCI_ENDPOINT Endpoint);

VOID
EHCI_ContinueReclaim(
    _Inout_ PEHCI_EXTENSION Extension);

BOOLEAN
EHCI_IsReclaimed(
    _Inout_ PEHCI_EXTENSION Extension,
    _In_ PEHCI_ENDPOINT Endpoint);

/* endpoint.c */
VOID
NTAPI
EHCI_QueryEndpointRequirements(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Out_ PUSBPORT_ENDPOINT_REQUIREMENTS Requirements);

MPSTATUS
NTAPI
EHCI_OpenEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Out_ PVOID MiniportEndpoint);

MPSTATUS
NTAPI
EHCI_ReopenEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Inout_ PVOID MiniportEndpoint);

VOID
NTAPI
EHCI_CloseEndpoint(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ BOOLEAN DisablePeriodic);

VOID
NTAPI
EHCI_RebalanceEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Inout_ PVOID MiniportEndpoint);

ULONG
NTAPI
EHCI_GetEndpointState(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint);

VOID
NTAPI
EHCI_SetEndpointState(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG State);

ULONG
NTAPI
EHCI_GetEndpointStatus(
    _In_ PVOID MiniportExtension,
    _In_ PVOID MiniportEndpoint);

VOID
NTAPI
EHCI_SetEndpointStatus(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG Status);

VOID
NTAPI
EHCI_SetEndpointDataToggle(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG DataToggle);

/* queue.c */
VOID
EHCI_InitializeQueue(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ ULONG TdCount);

VOID
EHCI_RestartQueue(
    _Inout_ PEHCI_ENDPOINT Endpoint);

MPSTATUS
NTAPI
EHCI_SubmitTransfer(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ PUSBPORT_TRANSFER_PARAMETERS Parameters,
    _Out_ PVOID MiniportTransfer,
    _In_ PUSBPORT_SCATTER_GATHER_LIST SgList);

VOID
NTAPI
EHCI_AbortTransfer(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _Inout_ PVOID MiniportTransfer,
    _Out_ PULONG CompletedLength);

VOID
NTAPI
EHCI_PollEndpoint(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint);

/* interrupt.c */
BOOLEAN
NTAPI
EHCI_InterruptService(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_InterruptDpc(
    _In_ PVOID MiniportExtension,
    _In_ BOOLEAN EnableInterrupts);

VOID
NTAPI
EHCI_EnableInterrupts(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_DisableInterrupts(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_FlushInterrupts(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_InterruptNextSOF(
    _In_ PVOID MiniportExtension);

ULONG
NTAPI
EHCI_Get32BitFrameNumber(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_CheckController(
    _In_ PVOID MiniportExtension);

VOID
NTAPI
EHCI_PollController(
    _In_ PVOID MiniportExtension);

/* companion.c */
BOOLEAN
NTAPI
EHCI_QueryCompanionPortInfo(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port,
    _Out_ PUSBPORT_COMPANION_PORT_INFO PortInfo);

BOOLEAN
NTAPI
EHCI_QueryPortAttributes(
    _In_ PVOID MiniportExtension,
    _In_ USHORT Port,
    _Out_ PULONG Attributes);

VOID
NTAPI
EHCI_TakePortControl(
    _In_ PVOID MiniportExtension);

/* roothub.c */
VOID
EHCI_RegisterRootHub(
    _Out_ PUSBPORT_REGISTRATION_PACKET Packet);

/* A device that wakes up has begun to resume its port */
VOID
EHCI_RH_NoticeResume(
    _Inout_ PEHCI_EXTENSION Extension);

/* Finds out which devices are not for this controller, the caller waits at PASSIVE_LEVEL */
VOID
EHCI_RH_ChirpAllPorts(
    _Inout_ PEHCI_EXTENSION Extension);
