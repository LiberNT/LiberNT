/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internal ACPI and PCI bus contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntoskrnl.h>
#include <poclass.h>
#include <acpiioct.h>
#include <ntstrsafe.h>
#include <libernt/hal/pciconfig.h>
#include <libernt/drivers/acpi/acpisystem.h>
#include <libernt/drivers/acpi/acpipci.h>
#include <libernt/drivers/acpigpio.h>
#include "aml.h"
#include <debug.h>

#define BUS_TAG 'suBL'

#define PCI_READY_MS        1000
#define PCI_READY_POLL_MS   10
#define PCI_RETRY_VENDORID  0x0001

/* A bridge has one window for I/O, one for memory and one for prefetchable memory */
#define LBP_MAX_WINDOWS 3
#define LBP_MEMORY_WINDOW_UNIT 0x100000

typedef struct _BUS_DEVICE BUS_DEVICE, *PBUS_DEVICE;
typedef struct _BUS_POWER_SET
{
    ULONG Count;
    AML_NODE *Nodes[ANYSIZE_ARRAY];
} BUS_POWER_SET, *PBUS_POWER_SET;
typedef BUS_DEVICE *PPCI_DEVICE;
typedef struct _BUS_BUTTON
{
    LIST_ENTRY Irps;
    ULONG Caps, Events;
    BOOLEAN Removed;
} BUS_BUTTON;
typedef struct _BUS_THERMAL
{
    LIST_ENTRY Irps, Coolers;
    volatile LONG Stamp;
    ULONG Temperature;
    BOOLEAN Present, Removed, Unread;
} BUS_THERMAL;
typedef struct _BUS_CONTROLLER_INFO
{
    ULONGLONG Address[2];
    UCHAR Space[2];
    AML_NODE *GpeDevice;
    USHORT Gpe;
    BOOLEAN Locked;
} BUS_CONTROLLER_INFO;
typedef struct _BUS_CONNECTION
{
    struct _BUS_CONNECTION *Next;
    LARGE_INTEGER Id;
    HANDLE Hub;
    BOOLEAN Unbound;
    ULONG Index, Source, SourceLength, Size;
    UCHAR Bytes[ANYSIZE_ARRAY];
} BUS_CONNECTION;

typedef struct _BUS_MESSAGES
{
    USHORT Msi, Msix, Root;
    ULONG MsiCount, Entries, Bar, Offset, Active;
    BOOLEAN Extended, Offered, SavedValid;
    PCI_EXPRESS_SLOT_CAPABILITIES_REGISTER Slot;
    PVOID Routes, Table, Saved;
    PULONG Numbers;
} BUS_MESSAGES;
/* What a function has to get back when it returns to D0 */
typedef struct _BUS_FUNCTION_POWER
{
    BOOLEAN Saved, Slept, ColdEnabled, Rediscovered, ScanSkipped;
    UCHAR ControlCount;
    USHORT Express, Controls[4];
    UCHAR Header[PCI_COMMON_HDR_LENGTH];
    D3COLD_LAST_TRANSITION_STATUS LastTransition;
} BUS_FUNCTION_POWER;
/* What _PRW says about the event of a device; Method: the firmware names the device itself */
typedef struct _BUS_WAKE_EVENT
{
    AML_NODE *GpeDevice;
    USHORT Gpe;
    BOOLEAN Method;
    SYSTEM_POWER_STATE State;
} BUS_WAKE_EVENT;
/* Signals: the function has a PME signal of its own. Source: the device whose event stands for it, itself or a bridge */
typedef struct _BUS_WAKE
{
    LIST_ENTRY Irps, Ended, Link, Sleeper;
    WORK_QUEUE_ITEM Work;
    BOOLEAN Queued, Signalled, Removed, Reset, Prepared, Signals, Armed, Sleeping;
    PBUS_DEVICE Source;
    PBUS_DEVICE Port;
    USHORT Pmcsr, ProxyId, SecondaryId;
    UCHAR ExpressType;
    BOOLEAN PmePending, Proxy;
    SYSTEM_POWER_STATE PmeSleep;
    BUS_WAKE_EVENT Event, Mask;
    DEVICE_POWER_STATE State;
    PBUS_POWER_SET Power;
} BUS_WAKE;
typedef struct _BUS_POWER_REQUEST
{
    PBUS_DEVICE Device;
    PIRP Irp;
    WORK_QUEUE_ITEM Work;
} BUS_POWER_REQUEST;
typedef struct _BUS_HEAP
{
    SINGLE_LIST_ENTRY Blocks;
    SIZE_T Bytes;
} BUS_HEAP;

/* What ACPI calls a device; each list of identifiers ends with an empty string */
typedef struct _BUS_NAMES
{
    PWSTR Ids[BusQueryInstanceID + 1], Plain;
    ULONG Length[BusQueryInstanceID + 1];
    ULONG Number;
    BOOLEAN Unique, Raw, Processor;
} BUS_NAMES, *PBUS_NAMES;

/* What a base address register of a PCI function stands for */
typedef struct _BUS_RANGE
{
    ULONGLONG Length, Maximum;
    ULONGLONG Start; /* 0 until the range has a place */
    ULONGLONG Home;  /* Where the firmware put it, 0 if it did not */
    UCHAR Index;
    BOOLEAN Port, Prefetchable, Wide;
} BUS_RANGE, *PBUS_RANGE;

/* How many descriptors one range takes in a list of requirements */
#define LBP_RANGE_REQUESTS 3
#define LBP_WINDOW_REQUESTS 3
#define LBP_PRIVATE_RANGE 1
#define LBP_FIRST_WINDOW 7
#define LBP_DECODES (PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE)

enum { WindowMemory, WindowPrefetch, WindowPort };

typedef struct _BUS_WINDOW
{
    ULONGLONG Length, Alignment, Maximum;
} BUS_WINDOW, *PBUS_WINDOW;

typedef struct _BUS_LINK_LIMIT
{
    ULONG L1Us;
    UCHAR L0s;
    BOOLEAN Endpoint, Blocked, Held, Online;
} BUS_LINK_LIMIT;

struct _BUS_DEVICE
{
    PDEVICE_OBJECT Self, Lower, Physical;
    PBUS_DEVICE Parent, PciRoot, Bridge, NextFunction;
    struct _BUS_PME_PORT *Pme;
    volatile LONG NativeSlot;
    BOOLEAN SlotBlocked, NativeEject, HotPlugged;
    enum { SlotEjectIdle, SlotEjectRequested, SlotEjectQueued } SlotEject;
    BOOLEAN Fdo, Pci, NativeExpress, NativePme, NativeAer, Started, Absent, Reported, Missing, Rescan, AmlStopping;
    IO_REMOVE_LOCK RemoveLock;
    KMUTEX Lock;
    LIST_ENTRY Children, Link;
    UNICODE_STRING Interface, SystemInterface;
    AML_NODE *Node, *PciScope;
    ULONG ScopeAddress, DeclarationOrder;
    PDEVICE_OBJECT PciOwner;
    PACPI_GPIO_REGION_ACCESS GpioAccess;
    PVOID GpioContext;
    PVOID SerialThread;
    ULONGLONG SerialEpoch;
    BOOLEAN SerialReady, PowerBusy;
    PBUS_POWER_SET Power, Retiring;
    DEVICE_POWER_STATE PowerState;
    BUS_FUNCTION_POWER Idle;
    BUS_LINK_LIMIT LinkLimit;
    USHORT SavedLink;
    BOOLEAN RestoreLink, RetrainLink;
    BUS_WAKE Wake;
    USHORT PowerAbility; /* The PMC register, 0 without the capability */
    BOOLEAN PowerLost, Quiet;
    PBUS_DEVICE QuietOwner;
    BUS_POWER_REQUEST PowerRequests[DevicePowerState + 1];
    USHORT Segment;
    ULONG BusNumber, LastBus, Address;
    PCI_SLOT_NUMBER SlotNumber;
    PCI_COMMON_CONFIG PciConfig;
    BUS_RANGE Ranges[PCI_TYPE0_ADDRESSES];
    ULONG RangeCount;
    NTSTATUS BridgeStatus;
    BUS_WINDOW Windows[LBP_MAX_WINDOWS];
    ULONG WindowCount;
    BOOLEAN FixedPortWindow, EmptyPortWindow, EmptyPrefetchWindow, WindowChanged, RestartEmpty;
    ULONG SlotName; /* The number the user knows the slot by, MAXULONG without one */
    PBUS_NAMES Names;
    BOOLEAN Ejectable, Removable, Hidden, FirmwareDisabled;
    PCM_RESOURCE_LIST Resources;
    PIO_RESOURCE_REQUIREMENTS_LIST FirmwareRequirements;
    BUS_CONNECTION *Connections;
    BOOLEAN ConnectionWarning, AwaitsController;
    BUS_MESSAGES Messages;
    BUS_BUTTON Button;
    BUS_THERMAL Thermal;
    LIST_ENTRY Coolers;
    BOOLEAN Fan, CoolingAsked;
    PBUS_DEVICE FixedButton;
    KSPIN_LOCK NotifyLock;
    PDEVICE_NOTIFY_CALLBACK NotifyCallback;
    PVOID NotifyContext, NotifyThread;
};

FORCEINLINE BOOLEAN
LbpIsWindow(UCHAR Type, USHORT Flags)
{
    if (Type == CmResourceTypePort)
        return !!(Flags & CM_RESOURCE_PORT_WINDOW_DECODE);
    return (Type == CmResourceTypeMemory || Type == CmResourceTypeMemoryLarge) && (Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE);
}

FORCEINLINE BOOLEAN
LbpIsRange(UCHAR Type, USHORT Flags)
{
    return (Type == CmResourceTypePort || Type == CmResourceTypeMemory || Type == CmResourceTypeMemoryLarge) && !LbpIsWindow(Type, Flags);
}

DRIVER_INITIALIZE LntAcpiDriverEntry;
DRIVER_INITIALIZE LntPciDriverEntry;
NTSTATUS LbpQueryText(PBUS_DEVICE Device, DEVICE_TEXT_TYPE Type, PULONG_PTR Information);

NTSTATUS PciCreateDeviceIDString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateInstanceIDString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateHardwareIDsString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateCompatibleIDsString(PUNICODE_STRING Id, PPCI_DEVICE Device);
ULONG PciIdsSubsystem(PPCI_DEVICE Device);

BOOLEAN LbpId(const AML_VALUE *Value, PWSTR Text, SIZE_T Capacity);
NTSTATUS LbpReadNames(AML_CONTEXT *Context, AML_NODE *Node, PBUS_NAMES *Names);
NTSTATUS LbpFixedNames(PCWSTR Id, PBUS_NAMES *Names);
VOID LbpAssignNames(PBUS_DEVICE Device, PBUS_NAMES Names);
NTSTATUS LbpCopyNames(const BUS_NAMES *Names, BUS_QUERY_ID_TYPE Type, PULONG_PTR Information);
BOOLEAN LbpNodeHasId(AML_CONTEXT *Context, AML_NODE *Node, PCWSTR Id);
BOOLEAN LbpHasId(const BUS_NAMES *Names, PCWSTR Id);
BOOLEAN LbpPciRoot(PBUS_DEVICE Device);
VOID LbpNameProcessor(PDEVICE_OBJECT Physical);
BOOLEAN LbpValue(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, AML_VALUE *Result);
NTSTATUS LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child);
VOID LbpDeleteChild(PBUS_DEVICE Child);
NTSTATUS LbpDiscoverPci(PBUS_DEVICE Bus);
VOID LbpRefreshPci(PBUS_DEVICE Bus);
NTSTATUS LbpListRanges(PBUS_DEVICE Device);
NTSTATUS LbpOfferRanges(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Requests, PULONG Count);
NTSTATUS LbpPlaceRanges(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PUSHORT Command);
VOID LbpRequestCheck(PBUS_DEVICE Bus);
VOID LbpReadSlot(PBUS_DEVICE Device);
VOID LbpAnnounceSlot(PBUS_DEVICE Bus);
VOID LbpNotifySlot(AML_NODE *Node, ULONGLONG Code);
NTSTATUS LbpEject(PBUS_DEVICE Device);
BOOLEAN LbpAwake(PBUS_DEVICE Device);
NTSTATUS LbpDiscoverAcpi(PBUS_DEVICE Bus, PCM_RESOURCE_LIST Resources);
NTSTATUS LbpRefreshAcpi(PBUS_DEVICE Bus);
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger);
VOID LbpLocateDebugger(VOID);
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device);
BOOLEAN LbpBootPath(PBUS_DEVICE Device);
BOOLEAN LbpWriteCommand(PBUS_DEVICE Device, USHORT Command, USHORT Check);
NTSTATUS LbpReadRanges(PBUS_DEVICE Device);
VOID LbpPrepareBridges(PBUS_DEVICE Bus, PLIST_ENTRY Last);
NTSTATUS LbpGrowWindows(PBUS_DEVICE Bus);
BOOLEAN LbpFilterEmptyWindow(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST Requirements);
NTSTATUS LbpOfferWindows(PBUS_DEVICE Device, PIO_RESOURCE_DESCRIPTOR Request, PULONG Count);
NTSTATUS LbpPlaceWindows(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PUSHORT Command);
BOOLEAN LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write);
NTSTATUS LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PCM_RESOURCE_LIST Translated);
VOID LbpQuietFunction(PBUS_DEVICE Device);
BOOLEAN LbpFindCapability(PBUS_DEVICE Device, UCHAR Id, PUSHORT Offset);
VOID LbpWaitForFunction(ULONG Milliseconds);
NTSTATUS LbpWakeFunction(PBUS_DEVICE Device);
BOOLEAN LbpWriteState(PBUS_DEVICE Device, DEVICE_POWER_STATE State, PBOOLEAN Changed);
VOID LbpHoldFunction(PBUS_DEVICE Device);
NTSTATUS LbpReturnFunction(PBUS_DEVICE Device);
VOID LbpLimitPayload(PBUS_DEVICE Bus);
VOID LbpMatchPayload(PBUS_DEVICE Device);
NTSTATUS LbpSetFunctionPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, POWER_ACTION Action);
NTSTATUS LbpSetFunctionSystem(PBUS_DEVICE Device, SYSTEM_POWER_STATE State);
VOID LbpAddWindows(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST List);
VOID LbpInitializeBusList(VOID);
VOID LbpUpdateLinkPower(PBUS_DEVICE Device);

FORCEINLINE BOOLEAN
LbpLinkPort(PBUS_DEVICE Device)
{
    return Device && (Device->Wake.ExpressType == PciExpressRootPort || Device->Wake.ExpressType == PciExpressDownstreamSwitchPort);
}

FORCEINLINE BOOLEAN
LbpPhysicalLink(PBUS_DEVICE Device)
{
    return Device->NativeExpress && Device->Parent && Device->Parent->NativeExpress &&
           (LbpLinkPort(Device) || LbpLinkPort(Device->Bridge));
}

VOID LbpListBus(PBUS_DEVICE Bus, BOOLEAN Listed);
ULONG LbpReadRom(PBUS_DEVICE Device, PVOID Buffer, ULONG Offset, ULONG Length);
NTSTATUS LbpQueryFunction(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference);
NTSTATUS LbpQueryCold(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference);
VOID LbpPublishExpressType(PBUS_DEVICE Device);

static inline USHORT
LbpRequester(PBUS_DEVICE Device)
{
    return (USHORT)((Device->BusNumber << 8) | (Device->SlotNumber.u.bits.DeviceNumber << 3) |
                    Device->SlotNumber.u.bits.FunctionNumber);
}

VOID LbpFindMessages(PBUS_DEVICE Device);
BOOLEAN LbpOwnsPort(PBUS_DEVICE Device);
BOOLEAN LbpMessagesChanged(PBUS_DEVICE Device);
NTSTATUS LbpFilterMessages(PBUS_DEVICE Device, PULONG_PTR Information);
NTSTATUS LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requirements);
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated);
VOID LbpStopMessages(PBUS_DEVICE Device);
VOID LbpFreeMessages(PBUS_DEVICE Device);
VOID LbpSaveMessages(PBUS_DEVICE Device);
NTSTATUS LbpRestoreMessages(PBUS_DEVICE Device);
NTSTATUS LbpQueryMessageTable(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference);
NTSTATUS LbpAcpiControl(PBUS_DEVICE Device, PIRP Irp);
NTSTATUS LbpRegister(PBUS_DEVICE Device, const GUID *Class, PUNICODE_STRING Name);
ULONGLONG LbpLittle(const uint8_t *Bytes, unsigned Width);
BOOLEAN LbpDescriptor(const uint8_t **At, const uint8_t *End, UCHAR *Type, ULONG *Length, const uint8_t **Data);
BOOLEAN LbpInterrupt(UCHAR Type, const uint8_t *Data, ULONG Size, HAL_ACPI_PCI_ROUTE_ENTRY *Route);
#define LBP_TEMPLATE_LIMIT 4096u
#define LBP_REQUEST_HEADER FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors)

typedef struct
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requests;
    ULONG Count, Capacity;
    BUS_CONNECTION **Tail;
} BUS_TEMPLATE;

FORCEINLINE BOOLEAN
LbpConfigPorts(UCHAR Type, const uint8_t *Data, ULONG Size)
{
    return Type == 0x40 && Size == 7 && LbpLittle(Data + 1, 2) == 0xcf8 && LbpLittle(Data + 3, 2) == 0xcf8 && Data[6] == 8;
}

BOOLEAN LbpDecodeItem(BUS_TEMPLATE *List, UCHAR Type, const uint8_t *Data, ULONG Size, HAL_ACPI_PCI_ROOT_INFO *Root, PBUS_DEVICE Device, ULONG Index);
NTSTATUS LbpDecodeChoices(const AML_VALUE *Template, PBUS_DEVICE Device);
NTSTATUS LbpPreferBoot(PBUS_DEVICE Device, PULONG_PTR Information);
NTSTATUS LbpAssignResources(PBUS_DEVICE Device, PCM_RESOURCE_LIST Assigned);
VOID LbpIdentifyConnection(BUS_CONNECTION *Entry, PIO_RESOURCE_DESCRIPTOR Request);
VOID LbpFreeConnections(PBUS_DEVICE Device);
NTSTATUS LbpPublishConnections(PBUS_DEVICE Device);
VOID LbpResumeWaiting(PBUS_DEVICE Bus);
NTSTATUS LbpDecodeResources(AML_VALUE *Template, PBUS_DEVICE Device, HAL_ACPI_PCI_ROOT_INFO *Root);
PCM_RESOURCE_LIST LbpResources(ULONG Count, INTERFACE_TYPE Type, ULONG BusNumber);
VOID LbpFreeHeap(BUS_HEAP *Heap);
VOID LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap);
BOOLEAN LbpRegionRegistration(PBUS_DEVICE Bus, AML_NODE *Node, ULONG Space, BOOLEAN Available);
VOID LbpPlatformOsc(AML_CONTEXT *Context);
VOID LbpPciOsc(AML_CONTEXT *Context, AML_NODE *Node, HAL_ACPI_PCI_OSC_INFO *Osc);
VOID LbpAcquireAml(VOID);
VOID LbpReleaseAml(VOID);
VOID LbpStopAml(PBUS_DEVICE Device, BOOLEAN Stopping);
int LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value);
NTSTATUS LbpTransferSerial(PDEVICE_OBJECT Pdo, const uint8_t *Descriptor, unsigned Size, const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In);
NTSTATUS LbpWatchSerial(PDRIVER_OBJECT Driver);
BOOLEAN LbpSerialAvailable(PDEVICE_OBJECT Pdo);
PBUS_DEVICE LbpController(AML_NODE *Node);
VOID LbpSerialChanged(VOID);
BOOLEAN LbpBridgeBus(AML_NODE *Node, PUCHAR Bus);
NTSTATUS LbpFindFunction(AML_NODE *Root, ULONG Address, AML_NODE **Found);
NTSTATUS LbpTableControl(PIRP Irp);
PVOID LbpFirmwareTable(ULONG Index);
PBUS_DEVICE LbpScopeFunction(PBUS_DEVICE Child);
VOID LbpBindFunction(PBUS_DEVICE Device);
VOID LbpUnbindFunction(PBUS_DEVICE Device);
NTSTATUS NTAPI LbpGpioConnect(PVOID Context, PACPI_GPIO_REGION_ACCESS Access, PVOID AccessContext);
VOID NTAPI LbpGpioDisconnect(PVOID Context);
NTSTATUS NTAPI LbpQueryGpioEvents(PVOID Context, ULONG TotalPins, PACPI_GPIO_EVENT *Events);
NTSTATUS NTAPI LbpDispatchGpioEvent(PVOID Context, USHORT Pin, BOOLEAN Edge);
VOID LbpDetachNode(PBUS_DEVICE Device);
NTSTATUS LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold);
ULONGLONG LbpInteger(AML_CONTEXT *Context, AML_NODE *Scope, PCSTR Name, ULONGLONG Default);
NTSTATUS LbpHoldPower(AML_CONTEXT *Context, PBUS_DEVICE Device, PBUS_POWER_SET *Pointer);
BOOLEAN LbpDropPower(AML_CONTEXT *Context, PBUS_POWER_SET *Pointer, BOOLEAN Final);
KIRQL LbpLockPme(VOID);
VOID LbpUnlockPme(KIRQL Irql);
BOOLEAN LbpPmeAllowed(PBUS_DEVICE Device);
VOID LbpStartAer(PBUS_DEVICE Device);
VOID LbpPowerAer(PBUS_DEVICE Device, BOOLEAN Powered);
VOID LbpConnectPme(PBUS_DEVICE Device, PCM_RESOURCE_LIST Translated);
VOID LbpPowerPme(PBUS_DEVICE Device, BOOLEAN Powered);
VOID LbpInitializeWake(VOID);
VOID LbpCreateWake(PBUS_DEVICE Device);
VOID LbpStartWake(PBUS_DEVICE Device);
VOID LbpStopWake(PBUS_DEVICE Device);
BOOLEAN LbpWakeStopped(PBUS_DEVICE Device);
VOID LbpResetWake(PBUS_DEVICE Device);
VOID LbpQueryPower(PBUS_DEVICE Device, PDEVICE_CAPABILITIES Caps);
NTSTATUS LbpWaitWake(PBUS_DEVICE Device, PIRP Irp);
VOID LbpCheckSignal(PBUS_DEVICE Device, BOOLEAN Named);
VOID LbpSignalWake(PBUS_DEVICE Device);
VOID LbpArmSleep(SYSTEM_POWER_STATE State);
VOID LbpDisarmSleep(VOID);
VOID LbpReadPowerAbility(PBUS_DEVICE Device);
VOID LbpSwitchSignal(PBUS_DEVICE Device, BOOLEAN Enable, BOOLEAN Clear);
BOOLEAN LbpTakeSignal(PBUS_DEVICE Device, BOOLEAN Named);
BOOLEAN LbpWakeEventExists(AML_NODE *GpeDevice, USHORT Gpe);
BOOLEAN LbpPrepareWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, AML_NODE *Node);
VOID LbpSwitchWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable);
VOID LbpMaskWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable);
BOOLEAN LbpSleepOffered(SYSTEM_POWER_STATE State);
VOID LbpQueryIdlePower(PBUS_DEVICE Device, PDEVICE_WAKE_DEPTH Depth, PBOOLEAN Cold);
VOID LbpReleasePower(PBUS_DEVICE Device);
VOID LbpInitializeAml(VOID);
AML_NODE *LbpFirmwareRoot(VOID);
AML_NODE *LbpNextNode(AML_NODE *Node);
VOID LbpRegisterSleepStates(PBUS_DEVICE Bus);
NTSTATUS LbpSetSystemState(PBUS_DEVICE Bus, SYSTEM_POWER_STATE State);
BOOLEAN LbpTellFirmware(PBUS_DEVICE Bus, AML_NODE *Method, AML_VALUE *Input);
BOOLEAN LbpPlanLink(AML_CONTEXT *Context, AML_NODE *Node, ULONG Index, HAL_ACPI_PCI_ROUTE_ENTRY *Route);
NTSTATUS LbpConnectLink(PBUS_DEVICE Device, PCM_RESOURCE_LIST Assigned);
VOID LbpRestoreLinks(PBUS_DEVICE Bus);
VOID LbpDiscardLinks(VOID);
VOID LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings);
VOID LbpRestorePower(AML_CONTEXT *Context);
VOID LbpForgetPower(PBUS_DEVICE Device);
PBUS_DEVICE LbpOurDevice(PDEVICE_OBJECT Object);
BOOLEAN LbpAmlOwned(VOID);
ULONG LbpSuspendAml(VOID);
VOID LbpResumeAml(ULONG Depth);
VOID LbpAccessRegister(PUCHAR Register, unsigned Width, int Write, uint64_t *Value);
PUCHAR LbpMapRegister(PHYSICAL_ADDRESS Address, ULONG Width);
VOID LbpAccessPort(PUCHAR Port, unsigned Width, int Write, uint64_t *Value);
int LbpSpaceAvailable(const AML_NODE *Region, unsigned Space);
VOID LbpInitializeEvents(VOID);
VOID LbpMapFirmwareControl(VOID);
PVOID LbpFirmwareControl(VOID);
NTSTATUS LbpStartEvents(PBUS_DEVICE Bus, AML_NODE *Root, PCM_RESOURCE_LIST Resources);
VOID LbpEnableEvents(VOID);
VOID LbpStopEvents(PBUS_DEVICE Bus);
VOID LbpPowerEvents(SYSTEM_POWER_STATE State);
VOID LbpRestoreAcpiMode(VOID);
BOOLEAN LbpNotificationsPending(VOID);
void LbpTablesChanged(AML_TABLE *Table, int Loaded);
VOID LbpSendNotify(AML_NODE *Node, ULONGLONG Code);
AML_WAIT_RESULT LbpFirmwareLock(AML_CONTEXT *Context, int Acquire, unsigned Timeout);
VOID LbpAddController(AML_NODE *Node, const BUS_CONTROLLER_INFO *Info);
unsigned LbpRegionLock(const AML_NODE *Region);
BOOLEAN LbpControllerAvailable(const AML_NODE *Region);
int LbpAccessController(AML_NODE *Region, uint64_t Address, unsigned Width, int Write, uint64_t *Value);
NTSTATUS LbpQueryAcpiInterface(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack);
VOID LbpCreateButton(PBUS_DEVICE Device, ULONG Caps);
NTSTATUS LbpCreateFixedButton(PBUS_DEVICE Bus);
NTSTATUS LbpButtonControl(PBUS_DEVICE Device, PIRP Irp);
VOID LbpStartButton(PBUS_DEVICE Device);
VOID LbpStopButton(PBUS_DEVICE Device, BOOLEAN Removed);
VOID LbpInitializeCooling(VOID);
VOID LbpAcquireCooling(VOID);
VOID LbpReleaseCooling(VOID);
VOID LbpForgetCooling(PBUS_DEVICE Device);
VOID LbpCoolerPowered(PBUS_DEVICE Device);
VOID LbpWakeThermal(PBUS_DEVICE Bus);
NTSTATUS LbpQueryCooling(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference);
VOID LbpCreateThermal(PBUS_DEVICE Zone);
VOID LbpStopThermal(PBUS_DEVICE Zone, BOOLEAN Removed);
VOID LbpNotifyThermal(PBUS_DEVICE Zone, ULONG Code);
NTSTATUS LbpThermalControl(PBUS_DEVICE Zone, PIRP Irp);
