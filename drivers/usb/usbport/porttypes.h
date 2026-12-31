/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects of the driver: devices, pipes, endpoints, transfers and the device extensions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef USBD_STATUS *PUSBD_STATUS;

typedef struct _USBPORT_PIPE_HANDLE USBPORT_PIPE_HANDLE, *PUSBPORT_PIPE_HANDLE;
typedef struct _USBPORT_DEVICE_HANDLE USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct _USBPORT_ENDPOINT USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct _USBPORT_TRANSFER USBPORT_TRANSFER, *PUSBPORT_TRANSFER;
typedef struct _USBPORT_RHDEVICE_EXTENSION USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct _USBPORT_DUMP_CONTEXT USBPORT_DUMP_CONTEXT, *PUSBPORT_DUMP_CONTEXT;
typedef struct _USB2_HC_EXTENSION *PUSB2_HC_EXTENSION;
typedef struct _USB2_TT_EXTENSION *PUSB2_TT_EXTENSION;
typedef struct _USB2_TT *PUSB2_TT;
typedef struct _USB2_TT_ENDPOINT *PUSB2_TT_ENDPOINT;

typedef struct _USBPORT_COMMON_BUFFER_HEADER
{
    ULONG Length; /* of the whole block, the header is at its end */
    LIST_ENTRY KeptLink;
    PHYSICAL_ADDRESS LogicalAddress;
    SIZE_T BufferLength;
    ULONG_PTR VirtualAddress;
    ULONGLONG PhysicalAddress;
} USBPORT_COMMON_BUFFER_HEADER, *PUSBPORT_COMMON_BUFFER_HEADER;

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

struct _USBPORT_PIPE_HANDLE
{
    ULONG Flags;
    ULONG PipeFlags;
    USB_ENDPOINT_DESCRIPTOR EndpointDescriptor;
    UCHAR Padded;
    BOOLEAN SsCompanionValid;
    UCHAR SsCompanionMaxBurst;
    UCHAR SsCompanionAttributes;
    USHORT SsCompanionBytesPerInterval;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG StreamId;
    ULONG StreamCount;
    PUSBPORT_PIPE_HANDLE BasePipe;
    LIST_ENTRY StreamList;
    LIST_ENTRY StreamLink;
    LIST_ENTRY PipeLink;
};

typedef struct _USBPORT_INTERFACE_HANDLE
{
    LIST_ENTRY InterfaceLink;
    UCHAR AlternateSetting;
    UCHAR Pad1[3];
    USB_INTERFACE_DESCRIPTOR InterfaceDescriptor;
    UCHAR Pad2[3];
    USBPORT_PIPE_HANDLE PipeHandle[1];
} USBPORT_INTERFACE_HANDLE, *PUSBPORT_INTERFACE_HANDLE;

typedef struct _USBPORT_CONFIGURATION_HANDLE
{
    PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
    LIST_ENTRY InterfaceHandleList;
} USBPORT_CONFIGURATION_HANDLE, *PUSBPORT_CONFIGURATION_HANDLE;

struct _USBPORT_DEVICE_HANDLE
{
    ULONG Flags;
    USHORT DeviceAddress;
    USHORT PortNumber;
    USBPORT_PIPE_HANDLE PipeHandle;
    ULONG DeviceSpeed;
    BOOL IsRootHub;
    LIST_ENTRY PipeHandleList;
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle;
    PUSBPORT_DEVICE_HANDLE HubDeviceHandle;
    USB_DEVICE_DESCRIPTOR DeviceDescriptor;
    LIST_ENTRY DeviceHandleLink;
    LONG DeviceHandleLock;
    ULONG TtCount;
    PUSB2_TT_EXTENSION TtExtension;
    LIST_ENTRY TtList;

    BOOLEAN HasBosDescriptor;
    BOOLEAN HasUsb20Extension;
    BOOLEAN Usb20LpmCapable;
    BOOLEAN Usb20BeslSupported;
    UCHAR Usb20BaselineBesl;
    UCHAR Usb20DeepBesl;
    BOOLEAN HasSsCapability;
    USHORT SsSpeedsSupported;
    UCHAR SsFunctionalitySupport;
    UCHAR SsU1ExitLatency;
    USHORT SsU2ExitLatency;
    BOOLEAN HasContainerId;
    UCHAR ContainerId[16];
    BOOLEAN LpmPolicyComputed;
    BOOLEAN LpmAllowU1;
    BOOLEAN LpmAllowU2;
};

/* The miniport's part follows this structure, for a USB 2.0 miniport the USB2_TT_ENDPOINT comes after that */
struct _USBPORT_ENDPOINT
{
    ULONG Flags;
    PDEVICE_OBJECT FdoDevice;
    PUSBPORT_COMMON_BUFFER_HEADER HeaderBuffer;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PUSB2_TT_EXTENSION TtExtension;
    PUSB2_TT_ENDPOINT TtEndpoint;
    USBPORT_ENDPOINT_PROPERTIES EndpointProperties;
    ULONG EndpointWorker;
    ULONG FrameNumber;

    KSPIN_LOCK EndpointSpinLock;
    KIRQL EndpointOldIrql;
    KIRQL EndpointStateOldIrql;
    UCHAR Padded[2];
    LONG LockCounter;
    LONG FlushPendingLock;
    LONG TimeoutPin;

    ULONG StateLast;
    ULONG StateNext;
    LIST_ENTRY StateChangeLink;
    KSPIN_LOCK StateChangeSpinLock;

    LIST_ENTRY PendingTransferList;
    LIST_ENTRY MappingTransferList; /* MappingLink, from PendingTransferList until it is mapped */
    LIST_ENTRY TransferList;
    LIST_ENTRY CancelList;
    LIST_ENTRY AbortList;
    PUSBPORT_TRANSFER ReusableTransfer; /* guarded by EndpointSpinLock */

    LIST_ENTRY EndpointLink;
    LIST_ENTRY WorkerLink;
    LIST_ENTRY CloseLink;
    LIST_ENTRY DispatchLink;
    LIST_ENTRY FlushLink;
    LIST_ENTRY FlushControllerLink;
    LIST_ENTRY TtLink;
    LIST_ENTRY RebalanceLink;
    LIST_ENTRY TimeoutLink;
    LIST_ENTRY TtClearLink;
    PUSBPORT_DEVICE_HANDLE TtClearHub; /* held while TtClearLink is on the list */
};

struct _USBPORT_TRANSFER
{
    ULONG Flags;
    PIRP Irp;
    PURB Urb;
    PRKEVENT Event;
    PVOID MiniportTransfer;
    SIZE_T PortTransferLength; /* without the miniport's part */
    SIZE_T FullTransferLength;
    PUSBPORT_ENDPOINT Endpoint;
    PDEVICE_OBJECT FdoDevice;
    USBPORT_TRANSFER_PARAMETERS TransferParameters;
    PMDL TransferBufferMDL; /* the client's buffer */
    PUSBPORT_COMMON_BUFFER_HEADER BounceBuffer; /* what the controller gets in place of it, or NULL */
    PMDL BounceMdl;
    LIST_ENTRY DoubleBufferList;
    ULONG Direction;
    LIST_ENTRY TransferLink;
    USBD_STATUS USBDStatus;
    ULONG CompletedTransferLen;
    ULONG NumberOfMapRegisters;
    PVOID MapRegisterBase;
    ULONG TimeOut;
    LARGE_INTEGER Time;
    PUSBPORT_TRANSFER ParentTransfer;
    KSPIN_LOCK TransferSpinLock;
    LIST_ENTRY SplitTransfersList; /* SplitLink of the parts of a parent transfer */
    LIST_ENTRY SplitLink;
    ULONG Period;
    PUSBPORT_ISO_BLOCK IsoBlockPtr;
    LIST_ENTRY MappingLink; /* MappingTransferList, guarded by EndpointSpinLock */
    LIST_ENTRY DoneLink; /* DoneTransferList, while TransferLink is still on TransferList */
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

/* CallbackContext is the start of the miniport's context, the rest follows the structure */
typedef struct _USBPORT_ASYNC_CALLBACK_DATA
{
    ULONG Reserved;
    PDEVICE_OBJECT FdoDevice;
    KTIMER AsyncTimer;
    KDPC AsyncTimerDpc;
    ASYNC_TIMER_CALLBACK *CallbackFunction;
    ULONG CallbackContext;
} USBPORT_ASYNC_CALLBACK_DATA, *PUSBPORT_ASYNC_CALLBACK_DATA;

C_ASSERT(sizeof(USBPORT_ASYNC_CALLBACK_DATA) == 4 * sizeof(PVOID) + sizeof(KTIMER) + sizeof(KDPC));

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

typedef struct _USBPORT_COMMON_DEVICE_EXTENSION
{
    PDEVICE_OBJECT SelfDevice;
    PDEVICE_OBJECT LowerPdoDevice;
    PDEVICE_OBJECT LowerDevice;
    ULONG IsPDO;
    UNICODE_STRING SymbolicLinkName;
    BOOL IsInterfaceEnabled;
    DEVICE_POWER_STATE DevicePowerState;
    ULONG PnpStateFlags;
} USBPORT_COMMON_DEVICE_EXTENSION, *PUSBPORT_COMMON_DEVICE_EXTENSION;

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
typedef struct DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) _USBPORT_DEVICE_EXTENSION
{
    USBPORT_COMMON_DEVICE_EXTENSION CommonExtension;
    ULONG Flags;
    PDEVICE_OBJECT RootHubPdo;
    PUSBPORT_RHDEVICE_EXTENSION RootHubPdoExtension;
    PUSBPORT_ROOT_HUB_CALLBACK_DATA RootHubCallbackData;
    KSPIN_LOCK RootHubCallbackSpinLock;
    KSPIN_LOCK RootHubSpinLock; /* held while the miniport works on the ports of the root hub */
    LONG ChirpRootPortLock;
    ULONG FdoNameNumber;
    UNICODE_STRING DosDeviceSymbolicName;
    ULONG UsbBIOSx;
    LIST_ENTRY ControllerLink;
    ULONG CommonBufferLimit;

    ULONG MiniPortFlags;
    PVOID MiniPortExt;
    PUSBPORT_MINIPORT_INTERFACE MiniPortInterface;
    USBPORT_RESOURCES UsbPortResources;
    PHYSICAL_ADDRESS MemoryBasePhysical;
    INTERFACE_TYPE BusInterfaceType;
    PUSBPORT_COMMON_BUFFER_HEADER MiniPortCommonBuffer;
    KSPIN_LOCK MiniportSpinLock;
    USBPORT_ASYNC_CALLBACKS AsyncCallbacks;

    BUS_INTERFACE_STANDARD BusInterface;
    USHORT VendorID;
    USHORT DeviceID;
    UCHAR RevisionID;
    UCHAR ProgIf;
    UCHAR SubClass;
    UCHAR BaseClass;

    PDMA_ADAPTER DmaAdapter;
    ULONG NumberMapRegs;
    USBPORT_KEPT_BUFFERS KeptBuffers[2];
    KSPIN_LOCK KeptBufferSpinLock;

    PKINTERRUPT InterruptObject;
    PIO_INTERRUPT_MESSAGE_INFO InterruptMessageInfo;
    BOOLEAN MessageInterruptsEnabled;
    UCHAR MessageInterruptCount;
    UCHAR ReservedInterruptPad[2];
    KDPC IsrDpc;
    LONG IsrDpcCounter;
    LONG IsrDpcHandlerCounter; /* 0 while somebody handles or excludes state changes */
    KEVENT IsrDpcRundownEvent;
    volatile LONG IsrDpcRundownState;
    KSPIN_LOCK MiniportInterruptsSpinLock;
    KTIMER TimerSoftInterrupt;
    KDPC SoftInterruptDpc;

    ULONG PeriodicEndpoints;
    ULONG PassiveCalls; /* of the miniport without MiniportSpinLock, guarded by EndpointListSpinLock */
    LIST_ENTRY EndpointList;
    KSPIN_LOCK EndpointListSpinLock;
    LIST_ENTRY EpStateChangeList;
    KSPIN_LOCK EpStateChangeSpinLock;
    LIST_ENTRY EndpointClosedList;
    KSPIN_LOCK EndpointClosedSpinLock;
    LIST_ENTRY WorkerList; /* guarded by EndpointListSpinLock */

    LONG TransferCounter; /* the number of the last transfer */
    LIST_ENTRY MapTransferList;
    KSPIN_LOCK MapTransferSpinLock;
    volatile LONG MapTransferBusy;
    volatile LONG MapTransferCallbackState;
    KDPC MapTransferDpc;
    LIST_ENTRY DoneTransferList;
    KSPIN_LOCK DoneTransferSpinLock;
    BOOLEAN DoneTransferFlushActive;
    KDPC TransferFlushDpc;
    KSPIN_LOCK FlushTransferSpinLock;
    KSPIN_LOCK FlushPendingTransferSpinLock;
    BOOLEAN PendingTransfersStopped; /* guarded by FlushPendingTransferSpinLock */

    ULONG TimerValue; /* in ms */
    ULONG TimerFlags;
    KTIMER TimerObject;
    KDPC TimerDpc;
    KSPIN_LOCK TimerFlagsSpinLock;

    /* TODO: remove WorkerThread and WorkerThreadEventSpinLock together with the initialization in pnp.c */
    PRKTHREAD WorkerThread;
    HANDLE WorkerThreadHandle;
    KEVENT WorkerThreadEvent;
    KSPIN_LOCK WorkerThreadEventSpinLock;

    ULONG UsbAddressBitMap[4];
    LIST_ENTRY DeviceHandleList;
    KSPIN_LOCK DeviceHandleSpinLock;
    KSEMAPHORE DeviceSemaphore;

    DEVICE_CAPABILITIES Capabilities;
    ULONG BusNumber;
    ULONG PciDeviceNumber;
    ULONG PciFunctionNumber;
    ULONG TotalBusBandwidth;

    ULONGLONG IdleTime; /* the interrupt time of the idle request */
    IO_CSQ IdleIoCsq;
    KSPIN_LOCK IdleIoCsqSpinLock;
    LIST_ENTRY IdleIrpList;
    LONG IdleLockCounter;

    IO_CSQ BadRequestIoCsq;
    KSPIN_LOCK BadRequestIoCsqSpinLock;
    LIST_ENTRY BadRequestList;
    LONG BadRequestLockCounter;

    PUSBPORT_IRP_TABLE PendingIrpTable;
    PUSBPORT_IRP_TABLE ActiveIrpTable;

    LONG SetPowerLockCounter;
    LONG HibernationPathCount;
    KSPIN_LOCK PowerWakeSpinLock;
    volatile LONG HcWakeState;
    PIRP HcWakeIrp;
    KEVENT HcWakeDone;
    KSPIN_LOCK SetPowerD0SpinLock;
    KDPC WorkerRequestDpc;
    KDPC HcWakeDpc;

    PUSB2_HC_EXTENSION Usb2Extension;
    ULONG Bandwidth[32]; /* the free bus time of every frame, guarded by DeviceSemaphore */
    KSPIN_LOCK TtSpinLock;
    USBPORT_TT_CLEAR_QUEUE TtClear;

    union
    {
#if !defined(_M_X64)
        ULONG Padded[58];
#endif
        USBPORT_AUX_EXTENSION Aux;
    };
} USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;

typedef struct _USBPORT_RH_DESCRIPTORS
{
    USB_DEVICE_DESCRIPTOR DeviceDescriptor;
    USB_CONFIGURATION_DESCRIPTOR ConfigDescriptor;
    USB_INTERFACE_DESCRIPTOR InterfaceDescriptor;
    USB_ENDPOINT_DESCRIPTOR EndPointDescriptor;
    USB_HUB_DESCRIPTOR Descriptor; /* the last member, its length varies with the ports */
} USBPORT_RH_DESCRIPTORS, *PUSBPORT_RH_DESCRIPTORS;

struct _USBPORT_RHDEVICE_EXTENSION
{
    USBPORT_COMMON_DEVICE_EXTENSION CommonExtension;
    ULONG Flags;
    PDEVICE_OBJECT FdoDevice;
    ULONG PdoNameNumber;
    USBPORT_DEVICE_HANDLE DeviceHandle;
    PUSBPORT_RH_DESCRIPTORS RootHubDescriptors;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG ConfigurationValue;
    PRH_INIT_CALLBACK RootHubInitCallback;
    PVOID RootHubInitContext;
    PVOID RootHubCallbackData;
    DEVICE_CAPABILITIES Capabilities;
    PIRP WakeIrp;
};

struct _USBPORT_DUMP_CONTEXT
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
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
PUSBPORT_RHDEVICE_EXTENSION
USBPORT_GetRootHubExtension(
    _In_opt_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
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
