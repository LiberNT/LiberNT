/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects of the driver: devices, pipes, endpoints, transfers and the device extensions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef USBD_STATUS *PUSBD_STATUS;

/* The objects that point to each other */
typedef struct _USBPORT_ROOT_HUB USBPORT_ROOT_HUB, *PUSBPORT_ROOT_HUB;
typedef struct _USBPORT_DEVICE USBPORT_DEVICE, *PUSBPORT_DEVICE;
typedef struct _USBPORT_PIPE USBPORT_PIPE, *PUSBPORT_PIPE;
typedef struct _USBPORT_ENDPOINT USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct _USBPORT_TRANSFER USBPORT_TRANSFER, *PUSBPORT_TRANSFER;
typedef struct _USBPORT_DUMP_CONTEXT USBPORT_DUMP_CONTEXT, *PUSBPORT_DUMP_CONTEXT;

/* ttbudget.h: the time on the buses behind a USB 2.0 controller and its translators */
typedef struct _USB2_TT *PUSB2_TT;
typedef struct _USB2_TT_ENDPOINT *PUSB2_TT_ENDPOINT;
typedef struct _USB2_TT_EXTENSION *PUSB2_TT_EXTENSION;
typedef struct _USB2_HC_EXTENSION *PUSB2_HC_EXTENSION;

/* Memory that the controller reads and writes. The structure is at the end of its block */
typedef struct _USBPORT_DMA_BLOCK
{
    ULONG Length; /* of the whole block */
    SIZE_T BufferLength;
    ULONG_PTR VirtualAddress;
    ULONGLONG PhysicalAddress;
    PHYSICAL_ADDRESS BusAddress; /* of the whole block, as the adapter wants it back */
    LIST_ENTRY KeptLink;
} USBPORT_DMA_BLOCK, *PUSBPORT_DMA_BLOCK;

/* Common buffers without a user, the shortest one first */
typedef struct _USBPORT_KEPT_BUFFERS
{
    LIST_ENTRY List;
    ULONG Count;
} USBPORT_KEPT_BUFFERS, *PUSBPORT_KEPT_BUFFERS;

/* What a miniport has written to a client's buffer */
typedef struct _USBPORT_DOUBLE_BUFFER
{
    LIST_ENTRY Link;
    PVOID Buffer;
    SIZE_T Length;
    UCHAR Data[ANYSIZE_ARRAY];
} USBPORT_DOUBLE_BUFFER, *PUSBPORT_DOUBLE_BUFFER;

/* A pipe is what a driver gets for an endpoint of its device. The streams of a bulk endpoint are pipes of their own */
struct _USBPORT_PIPE
{
    PUSBPORT_ENDPOINT Endpoint;
    ULONG Flags;     /* USBPORT_PIPE_* */
    ULONG PipeFlags; /* USBD_PF_*, from the driver */
    LIST_ENTRY PipeLink;
    USB_ENDPOINT_DESCRIPTOR EndpointDescriptor;

    BOOLEAN SsCompanionValid;
    UCHAR SsCompanionMaxBurst;
    UCHAR SsCompanionAttributes;
    USHORT SsCompanionBytesPerInterval;

    PUSBPORT_PIPE BasePipe;
    ULONG StreamCount;
    LIST_ENTRY StreamList;
    ULONG StreamId;
    LIST_ENTRY StreamLink;
};

typedef struct _USBPORT_INTERFACE
{
    LIST_ENTRY InterfaceLink;
    USB_INTERFACE_DESCRIPTOR InterfaceDescriptor;
    BOOLEAN HasAlternates;
    USBPORT_PIPE PipeHandle[ANYSIZE_ARRAY];
} USBPORT_INTERFACE, *PUSBPORT_INTERFACE;

typedef struct _USBPORT_CONFIGURATION
{
    LIST_ENTRY InterfaceHandleList;
    PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
} USBPORT_CONFIGURATION, *PUSBPORT_CONFIGURATION;

struct _USBPORT_DEVICE
{
    LIST_ENTRY DeviceLink;
    ULONG Flags;      /* USBPORT_DEVICE_* */
    LONG DeviceUsers; /* the end of the device waits for them */
    BOOL IsRootHub;
    ULONG DeviceSpeed;
    USB_DEVICE_DESCRIPTOR DeviceDescriptor;

    /* Where it is. The translators are those of a hub, TtExtension is the one the device is behind */
    PUSBPORT_DEVICE ParentHub;
    USHORT PortNumber;
    USHORT DeviceAddress;
    PUSB2_TT_EXTENSION TtExtension;
    ULONG TtCount;
    LIST_ENTRY TtList;

    PUSBPORT_CONFIGURATION Configured;
    LIST_ENTRY OpenPipes;
    USBPORT_PIPE PipeHandle; /* of endpoint 0 */

    UCHAR SsU1ExitLatency;
    USHORT SsU2ExitLatency;
    BOOLEAN LpmPolicyComputed;
    BOOLEAN LpmAllowU1;
    BOOLEAN LpmAllowU2;
};

/* The miniport's part follows this structure, for a USB 2.0 miniport the USB2_TT_ENDPOINT comes after that */
struct _USBPORT_ENDPOINT
{
    PDEVICE_OBJECT FdoDevice;
    ULONG Flags;          /* USBPORT_ENDPOINT_* */
    ULONG EndpointWorker; /* 0 for the endpoints of a root hub */
    USBPORT_ENDPOINT_PROPERTIES EndpointProperties;
    PUSB2_TT_ENDPOINT TtEndpoint;
    PUSB2_TT_EXTENSION TtExtension;
    PUSBPORT_DEVICE DeviceHandle;
    PUSBPORT_DMA_BLOCK DmaBlock;

    /* EndpointLock is held with LockIrql. Whoever brings one of the counters up from its lowest value works on the endpoint */
    KSPIN_LOCK EndpointLock;
    KIRQL LockIrql;
    LONG LockCounter;
    LONG FlushPendingLock;
    LONG TimeoutPin;

    /* StateNext counts from FrameNumber on */
    KSPIN_LOCK StateLock;
    ULONG StateNext;
    ULONG StateLast;
    ULONG FrameNumber;
    LIST_ENTRY StateLink;

    /* Transfers in the order they go through. All but the first list are guarded by EndpointLock */
    LIST_ENTRY WaitingTransfers;
    LIST_ENTRY MappingTransfers; /* MappingLink, from WaitingTransfers until it is mapped */
    LIST_ENTRY TransferList;
    LIST_ENTRY CancelledTransfers;
    LIST_ENTRY AbortIrps;
    ULONG NextIsoFrame; /* behind the last isochronous transfer */
    PUSBPORT_TRANSFER ReusableTransfer;

    /* The lists of the controller that the endpoint can be on */
    LIST_ENTRY EndpointLink;
    LIST_ENTRY ClosedLink;
    LIST_ENTRY VisitLink;
    LIST_ENTRY ServedLink;
    LIST_ENTRY FlushLink;
    LIST_ENTRY FlushAllLink;
    LIST_ENTRY TimeoutLink;
    LIST_ENTRY TtLink;
    LIST_ENTRY TtClearLink;
    PUSBPORT_DEVICE TtClearHub; /* held while TtClearLink is on the list */
};

struct _USBPORT_TRANSFER
{
    /* The request */
    PUSBPORT_ENDPOINT Endpoint;
    PDEVICE_OBJECT FdoDevice;
    PURB Urb;
    PIRP Irp;
    PRKEVENT Event;
    ULONG Direction;
    ULONG TimeOut;
    ULONG Period;
    LARGE_INTEGER Time;

    /* The block has three parts: this structure, that of the miniport, and the isochronous packets */
    SIZE_T PortTransferLength; /* without the miniport's part */
    SIZE_T FullTransferLength;
    PVOID MiniportTransfer;
    USBPORT_TRANSFER_PARAMETERS TransferParameters;
    PUSBPORT_ISO_BLOCK IsoBlockPtr;
    ULONG LatePackets; /* those at the start of the request that are not in the block any more */

    /* Its progress */
    ULONG Flags; /* USBPORT_TRANSFER_* */
    USBD_STATUS USBDStatus;
    ULONG MovedLength;
    LIST_ENTRY MappingLink; /* MappingTransfers */
    LIST_ENTRY TransferLink;
    LIST_ENTRY DoneLink; /* DoneTransferList, while TransferLink is still on TransferList */

    /* A transfer that is too long for the miniport goes in parts */
    KSPIN_LOCK TransferSpinLock;
    PUSBPORT_TRANSFER ParentTransfer;
    LIST_ENTRY SplitTransfersList;
    LIST_ENTRY SplitLink;

    /* The data */
    PMDL TransferBufferMDL; /* the client's buffer */
    PMDL BounceMdl;
    PUSBPORT_DMA_BLOCK BounceBuffer; /* what the controller gets in place of it, or NULL */
    LIST_ENTRY DoubleBufferList;
    PVOID MapRegisterBase;
    ULONG NumberOfMapRegisters;
    PVOID DumpContext;
    USBPORT_SCATTER_GATHER_LIST SgList; /* the last member, its length varies */
};

typedef struct _USBPORT_MINIPORT_TRANSFER_HEADER
{
    PUSBPORT_TRANSFER Transfer;
} USBPORT_MINIPORT_TRANSFER_HEADER, *PUSBPORT_MINIPORT_TRANSFER_HEADER;

typedef struct _USBPORT_IRP_TABLE
{
    struct _USBPORT_IRP_TABLE *LinkNextTable;
    PIRP irp[0x200];
} USBPORT_IRP_TABLE, *PUSBPORT_IRP_TABLE;

typedef struct _USBPORT_TRANSPORT_REGISTRATION
{
    LIST_ENTRY ListEntry;
    USB_CHANGE_REGISTRATION_HANDLE Handle;
    ULONG Flags;
    PIRP PendingIrp;
} USBPORT_TRANSPORT_REGISTRATION, *PUSBPORT_TRANSPORT_REGISTRATION;

typedef struct _USBPORT_TIMESYNC_CONTEXT
{
    LIST_ENTRY ListEntry;
    HANDLE Handle;
    ULONG GenerationID;
} USBPORT_TIMESYNC_CONTEXT, *PUSBPORT_TIMESYNC_CONTEXT;

/* The endpoint at the head of the list is the one that is being worked on */
typedef struct _USBPORT_TT_CLEAR_QUEUE
{
    PIO_WORKITEM WorkItem;
    EX_RUNDOWN_REF Rundown;
    KSPIN_LOCK Lock;
    LIST_ENTRY Endpoints;
} USBPORT_TT_CLEAR_QUEUE, *PUSBPORT_TT_CLEAR_QUEUE;

/* Ended is signaled while Count, the number of callbacks that still have to run or run now, is 0 */
typedef struct _USBPORT_ASYNC_CALLBACKS
{
    KSPIN_LOCK SpinLock;
    ULONG Count;
    BOOLEAN IsStopped;
    KEVENT Ended;
} USBPORT_ASYNC_CALLBACKS, *PUSBPORT_ASYNC_CALLBACKS;

/* A call of the miniport that a timer makes. Its context begins at CallbackContext and goes on behind the structure */
typedef struct _USBPORT_DELAYED_CALL
{
    KDPC DelayDpc;
    KTIMER DelayTimer;
    PDEVICE_OBJECT FdoDevice;
    ASYNC_TIMER_CALLBACK *CallbackFunction;
    ULONG_PTR CallbackContext;
} USBPORT_DELAYED_CALL, *PUSBPORT_DELAYED_CALL;

typedef struct _USBPORT_ROOT_HUB_CALLBACK_DATA
{
    LONG RefCount;
    KSPIN_LOCK Lock;
    PRH_INIT_CALLBACK Callback;
    PVOID Context;
    PVOID Caller;
    ULONG Sequence;
    ULONGLONG Timestamp;
} USBPORT_ROOT_HUB_CALLBACK_DATA, *PUSBPORT_ROOT_HUB_CALLBACK_DATA;

/* What the extensions of controllers and root hubs begin with */
typedef struct _USBPORT_PNP_OBJECT
{
    ULONG IsPDO; /* a root hub */
    ULONG PnpStateFlags; /* USBPORT_PNP_* */
    PDEVICE_OBJECT SelfDevice;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT LowerPdoDevice;
    DEVICE_POWER_STATE DevicePowerState;
    LONG PagingPathCount; /* of files that are written while the system goes down */
    BOOL IsInterfaceEnabled;
    UNICODE_STRING SymbolicLinkName;
} USBPORT_PNP_OBJECT, *PUSBPORT_PNP_OBJECT;

typedef struct _USBPORT_AUX_EXTENSION
{
    LIST_ENTRY TransportRegistrationList;
    KSPIN_LOCK TransportListSpinLock;
    LIST_ENTRY TimeSyncTrackingList;
    KSPIN_LOCK TimeSyncSpinLock;
    ULONG NextTimeSyncId;
    PVOID DumpContext;
    PVOID KeyboardContext;
} USBPORT_AUX_EXTENSION;

/* The miniport's extension follows this structure and is aligned like a pool block */
typedef struct DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) _USBPORT_CONTROLLER
{
    USBPORT_PNP_OBJECT CommonExtension;
    ULONG Flags; /* USBPORT_HC_* */
    LIST_ENTRY ControllerLink;
    ULONG FdoNameNumber;
    UNICODE_STRING DosDeviceSymbolicName;
    BOOLEAN HasFailed; /* it did not start again after a suspend */

    /* The device on the PCI bus */
    BUS_INTERFACE_STANDARD BusInterface;
    INTERFACE_TYPE BusInterfaceType;
    ULONG BusNumber;
    ULONG PciDeviceNumber;
    ULONG PciFunctionNumber;
    UCHAR BaseClass;
    UCHAR SubClass;
    UCHAR ProgIf;
    UCHAR RevisionID;
    USHORT DeviceID;
    USHORT VendorID;
    DEVICE_CAPABILITIES Capabilities;
    USBPORT_RESOURCES HcResources;
    BOOLEAN IsRegisterSpaceMapped;

    /* Its miniport */
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    PVOID MiniPortExt;
    ULONG MiniPortFlags; /* USBPORT_MPFLAG_* */
    ULONG PassiveCalls;  /* of the miniport without MiniportSpinLock, guarded by EndpointListLock */
    KSPIN_LOCK MiniportSpinLock;
    PUSBPORT_DMA_BLOCK MiniPortCommonBuffer;
    USBPORT_ASYNC_CALLBACKS AsyncCallbacks;

    PUSBPORT_ROOT_HUB RootHubPdoExtension;
    PDEVICE_OBJECT RootHubPdo;
    KSPIN_LOCK RootHubSpinLock; /* held while the miniport works on the ports of the root hub */
    KSPIN_LOCK RootHubCallbackSpinLock;
    PUSBPORT_ROOT_HUB_CALLBACK_DATA RootHubCallbackData;

    PDMA_ADAPTER DmaAdapter;
    ULONG NumberMapRegs;
    KSPIN_LOCK KeptBufferSpinLock;
    USBPORT_KEPT_BUFFERS KeptBuffers[2];

    /* The interrupt, and the timer that takes its place when the controller is polled */
    PKINTERRUPT InterruptObject;
    PIO_INTERRUPT_MESSAGE_INFO InterruptMessageInfo;
    BOOLEAN MessageInterruptsEnabled;
    KSPIN_LOCK InterruptSwitchLock;
    KDPC IsrDpc;
    LONG IsrDpcCounter;
    LONG InterruptWorkCount; /* 0 while somebody handles or excludes state changes */
    volatile LONG IsrDpcRundownState;
    KEVENT IsrDpcRundownEvent;
    KDPC SoftInterruptDpc;
    KTIMER SoftInterruptTimer;

    KDPC PollDpc;
    KTIMER PollTimer;
    ULONG TimerValue; /* in ms */
    ULONG TimerFlags; /* USBPORT_TIMER_* */
    KSPIN_LOCK TimerFlagsLock;

    HANDLE WorkerThreadHandle;
    KEVENT WorkerThreadEvent;
    KDPC WorkerRequestDpc;

    /* The devices, guarded by DeviceListLock. DeviceSemaphore lets one at a time change its configuration */
    KSPIN_LOCK DeviceListLock;
    LIST_ENTRY DeviceList;
    ULONG UsedAddresses[128 / 32];
    KSEMAPHORE DeviceSemaphore;

    /* The time on the bus: what is free of every frame, guarded by DeviceSemaphore */
    ULONG TotalBusBandwidth;
    ULONG Bandwidth[32];
    PUSB2_HC_EXTENSION Usb2Extension;
    KSPIN_LOCK TtSpinLock;
    USBPORT_TT_CLEAR_QUEUE TtClear;

    KSPIN_LOCK EndpointListLock;
    LIST_ENTRY EndpointList;
    LIST_ENTRY VisitList; /* guarded by EndpointListLock */
    ULONG PeriodicEndpoints;
    KSPIN_LOCK ChangingEndpointsLock;
    LIST_ENTRY ChangingEndpoints;
    KSPIN_LOCK ClosedEndpointsLock;
    LIST_ENTRY ClosedEndpoints;

    /* The way of the transfers: started, mapped, done */
    LONG TransferCounter; /* the number of the last transfer */
    KSPIN_LOCK StartLock;
    BOOLEAN PendingTransfersStopped; /* guarded by StartLock */
    PUSBPORT_IRP_TABLE PendingIrpTable;
    PUSBPORT_IRP_TABLE ActiveIrpTable;
    KSPIN_LOCK MapTransferSpinLock;
    LIST_ENTRY MapTransferList;
    volatile LONG MapTransferBusy;
    volatile LONG MapTransferCallbackState;
    KDPC MapTransferDpc;
    KSPIN_LOCK DoneTransferSpinLock;
    LIST_ENTRY DoneTransferList;
    BOOLEAN DoneTransferFlushActive;
    KSPIN_LOCK FlushLock;
    KDPC FlushDpc;

    /* The requests of a hub that has nothing to do */
    IO_CSQ IdleQueue;
    LIST_ENTRY IdleIrps;
    KSPIN_LOCK IdleQueueLock;
    LONG IdleLockCounter;
    ULONGLONG IdleTime; /* the interrupt time of the idle request */

    /* Sleep and wake */
    NTSTATUS PowerUpStatus; /* of the last D0 request that failed, until one succeeds */
    LONG HibernationPathCount;
    KSPIN_LOCK PowerWakeSpinLock;
    PIRP HcWakeIrp;
    volatile LONG HcWakeState; /* USBPORT_HC_WAKE_* */
    KEVENT HcWakeDone;
    KDPC HcWakeDpc;
    BOOLEAN IsSystemWake; /* the request of the controller has ended because it woke up the system */

    USBPORT_AUX_EXTENSION Aux;
} USBPORT_CONTROLLER, *PUSBPORT_CONTROLLER;

/* A hub reads the three in the middle as one configuration, there is nothing between them */
typedef struct _USBPORT_HUB_DESCRIPTORS
{
    USB_DEVICE_DESCRIPTOR Device;
    USB_CONFIGURATION_DESCRIPTOR Configuration;
    USB_INTERFACE_DESCRIPTOR Interface;
    USB_ENDPOINT_DESCRIPTOR StatusChange;
    USB_HUB_DESCRIPTOR Hub; /* the last member, its length varies with the ports */
} USBPORT_HUB_DESCRIPTORS, *PUSBPORT_HUB_DESCRIPTORS;

struct _USBPORT_ROOT_HUB
{
    USBPORT_PNP_OBJECT CommonExtension;
    PDEVICE_OBJECT FdoDevice;
    PIRP WakeIrp;
    DEVICE_CAPABILITIES Capabilities;
    PUSBPORT_HUB_DESCRIPTORS HubDescriptors;
    ULONG ConfigurationValue;
    PUSBPORT_ENDPOINT Endpoint; /* that tells of changes at the ports */
    PUSBPORT_ROOT_HUB_CALLBACK_DATA RootHubCallbackData;
    USBPORT_DEVICE DeviceHandle;
};

struct _USBPORT_DUMP_CONTEXT
{
    PUSBPORT_CONTROLLER FdoExtension;
    PUSBPORT_DEVICE DeviceHandle;
    PUSBPORT_ENDPOINT ControlEndpoint;
    PUSBPORT_ENDPOINT BulkInEndpoint;
    PUSBPORT_ENDPOINT BulkOutEndpoint;
    PUSBPORT_ENDPOINT DataOutEndpoint;
    PUSBPORT_DUMP_CONTEXT StatusContext;
    ULONG StatusStreamId;
    ULONG DataOutStreamId;
    ULONG ActiveStreamId;
    PUSBPORT_TRANSFER Transfer;
    SIZE_T TransferAllocationSize;
    PVOID BounceBuffer;
    PHYSICAL_ADDRESS BouncePhysicalAddress;
    ULONG BounceLength;
    UCHAR InterfaceNumber;
    UCHAR BulkInEndpointAddress;
    UCHAR BulkOutEndpointAddress;
    UCHAR DataOutEndpointAddress;
    volatile BOOLEAN DumpMode;
    volatile LONG Completed;
    USBD_STATUS TransferStatus;
    ULONG CompletedLength;
    BOOLEAN TransferPending;
    BOOLEAN TransferHeld;
    ULONG StashLength;
    UCHAR Stash[ROS_USB_KEYBOARD_BOOT_REPORT_SIZE];
};

FORCEINLINE
BOOLEAN
USBPORT_IsKernelPointer(
    _In_opt_ PVOID Ptr)
{
    return Ptr != NULL;
}

FORCEINLINE
PUSBPORT_ROOT_HUB
USBPORT_GetRootHubExtension(
    _In_opt_ PUSBPORT_CONTROLLER FdoExtension)
{
    if (!FdoExtension)
        return NULL;

    if (!FdoExtension->RootHubPdoExtension && FdoExtension->RootHubPdo)
        return FdoExtension->RootHubPdo->DeviceExtension;

    return FdoExtension->RootHubPdoExtension;
}

/* The miniport tells when such an endpoint has left the schedule, for all others one frame has to pass */
FORCEINLINE
BOOLEAN
USBPORT_EndpointHasAsyncState(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_REGISTRATION_PACKET Packet)
{
    ULONG TransferType = Endpoint->EndpointProperties.TransferType;

    return (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE) &&
           (TransferType == USBPORT_TRANSFER_TYPE_CONTROL || TransferType == USBPORT_TRANSFER_TYPE_BULK);
}

FORCEINLINE
PUSBPORT_MINIPORT_TRANSFER_HEADER
USBPORT_GetMiniportTransferHeader(
    _In_ PVOID MiniportTransfer)
{
    return (PUSBPORT_MINIPORT_TRANSFER_HEADER)MiniportTransfer - 1;
}

FORCEINLINE
VOID
USBPORT_InitializeMiniportTransfer(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_MINIPORT_TRANSFER_HEADER Header = (PVOID)((ULONG_PTR)Transfer + Transfer->PortTransferLength);

    Header->Transfer = Transfer;
    Transfer->MiniportTransfer = Header + 1;
}

FORCEINLINE
PMDL
USBPORT_GetDmaMdl(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    return Transfer->BounceMdl ? Transfer->BounceMdl : Transfer->TransferBufferMDL;
}
