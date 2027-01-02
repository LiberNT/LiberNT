/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The registers and the power state of a PCI function when it starts, sleeps and comes back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#include "ntos/bus/pciwindow.c"
#include "ntos/bus/pcirange.c"
#include "ntos/bus/pcicap.c"
#include "pci_remove_power.h"
#include <hostrt.h>

#define MESSAGE_LINE (CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE)

#define PM_OFFSET 0x50
#define PMCSR (PM_OFFSET + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))
#define PMCSR_STATE 3
#define PMCSR_NO_SOFT_RESET 8
#define PMCSR_PME_STATUS 0x8000

static PCI_COMMON_CONFIG Config;
#define EXPRESS 0x80
#define EXPRESS_CONTROL (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl))
#define EXPRESS_LINK (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl))
#define EXPRESS_CONTROL2 (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl2))
#define EXPRESS_LINK2 (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl2))

static ULONG Waited, Written, Firmware, Early, Slept, NotReady, SavedMessages, RestoredMessages;
static BOOLEAN Dark, Held, WentCold;
static BOOLEAN Delayed, PowerPending;
static ULONG RefusedControlOffset;
static USHORT PendingControl, CommandAtD3;
static BOOLEAN FailCommand, LoseControls;
static USHORT Commands[2];
static ULONG CommandWrites;
static ULONG Transitions, NativeWrites;

/* The bridge above the function */
#define PORT_BUS 7
#define EXPRESS_LIMITS (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities))
#define PAYLOAD(Size) ((USHORT)((Size) << 5))
static PCI_COMMON_CONFIG Port;

static PUSHORT
Register(ULONG Offset)
{
    return (PUSHORT)((PUCHAR)&Config + Offset);
}

/* What a function forgets when it loses its power or leaves D3hot with a soft reset */
static VOID
Reset(VOID)
{
    Config.Command = 0;
    if (Config.u.type0.CapabilitiesPtr)
        *Register(EXPRESS_CONTROL) = *Register(EXPRESS_LINK) = *Register(EXPRESS_CONTROL2) = *Register(EXPRESS_LINK2) = 0;
    Config.CacheLineSize = 0;
    Config.u.type0.InterruptLine = 0;
    memset(&Config.u, 0, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr) - FIELD_OFFSET(PCI_COMMON_CONFIG, u));
    Waited = 0;
}

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Offset + Length <= sizeof(Config));
    if (Offset + Length > sizeof(Config))
        return 0;
    if (PowerPending && Bus != PORT_BUS)
        ++Early;
    memcpy(Buffer, (PUCHAR)(Bus == PORT_BUS ? &Port : &Config) + Offset, Length);
    if (Bus == PORT_BUS)
        return Length;
    if (Dark)
        memset(Buffer, 0xFF, Length);
    else if (NotReady && !Offset)
        *(PUSHORT)Buffer = 1;
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    USHORT Before = *Register(PMCSR), Value;

    HOST_CHECK(Offset + Length <= sizeof(Config));
    HOST_CHECK(!Dark && !NotReady);
    HOST_CHECK(Bus != PORT_BUS);
    if (PowerPending)
        ++Early;
    if (Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, Command))
    {
        if (FailCommand)
            return 0;
        if (CommandWrites < RTL_NUMBER_OF(Commands))
            Commands[CommandWrites] = *(PUSHORT)Buffer;
        ++CommandWrites;
    }
    if (Offset == EXPRESS_LINK || Offset == EXPRESS_CONTROL2 || Offset == EXPRESS_LINK2)
    {
        HOST_CHECK(Length == sizeof(USHORT));
        HOST_CHECK(Held);
        ++NativeWrites;
        if (Offset == RefusedControlOffset)
            return 0;
    }
    if (Offset == PMCSR)
    {
        HOST_CHECK(Length == sizeof(USHORT));
        Value = *(PUSHORT)Buffer;
        if ((Value & PMCSR_STATE) == 3)
            CommandAtD3 = Config.Command;
        if (Delayed && ((Before ^ Value) & PMCSR_STATE))
        {
            HOST_CHECK(Held);
            HOST_CHECK(((Before ^ Value) & PMCSR_STATE) == 3);
            HOST_CHECK(!(Value & PMCSR_PME_STATUS));
            PendingControl = Value | (Before & PMCSR_PME_STATUS);
            Waited = 0;
            PowerPending = TRUE;
            return Length;
        }
        *Register(PMCSR) = (USHORT)((Value & ~PMCSR_PME_STATUS) | (Before & ~Value & PMCSR_PME_STATUS));
        if ((Before & PMCSR_STATE) != (Value & PMCSR_STATE))
            Waited = 0;
        if ((Before & PMCSR_STATE) == 3 && !(Value & PMCSR_STATE))
        {
            Waited = 0;
            if (!(Before & PMCSR_NO_SOFT_RESET))
                Reset();
            else if (LoseControls)
                *Register(EXPRESS_CONTROL) = *Register(EXPRESS_LINK) = *Register(EXPRESS_CONTROL2) = *Register(EXPRESS_LINK2) = 0;
        }
        return Length;
    }
    /* A function out of D3hot takes no request for ten milliseconds */
    if (Waited < 10)
        ++Early;
    ++Written;
    memcpy((PUCHAR)&Config + Offset, Buffer, Length);
    return Length;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument) { return Function(Argument); }
ULONG NTAPI KeQueryActiveProcessorCountEx(USHORT Group) { return 1; }

NTSTATUS NTAPI
RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Mode == KernelMode && !Alertable && Interval->QuadPart < 0);
    Waited += (ULONG)(-Interval->QuadPart / 10000);
    Slept += (ULONG)(-Interval->QuadPart / 10000);
    if (PowerPending && Waited >= 10)
    {
        if (!(PendingControl & (PMCSR_STATE | PMCSR_NO_SOFT_RESET)))
        {
            ULONG Elapsed = Waited;

            Reset();
            Waited = Elapsed;
        }
        *Register(PMCSR) = PendingControl;
        PowerPending = FALSE;
        ++Transitions;
    }
    if (NotReady)
        --NotReady;
    return STATUS_SUCCESS;
}

NTSTATUS
LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold)
{
    HOST_CHECK(Device->Node != NULL);
    if (PowerPending)
        ++Early;
    ++Firmware;
    if (State == PowerDeviceD0 && Device->PowerState == PowerDeviceD3 && Dark)
    {
        Dark = FALSE;
        Reset();
        *Register(PMCSR) &= ~PMCSR_STATE;
    }
    if (State == PowerDeviceD3)
    {
        WentCold = Cold;
        Dark = Device->PowerLost = Cold;
    }
    Device->PowerState = State;
    return STATUS_SUCCESS;
}

VOID
LbpQueryIdlePower(PBUS_DEVICE Device, PDEVICE_WAKE_DEPTH Depth, PBOOLEAN Cold)
{
    *Depth = Device->Node ? DeviceWakeDepthD3cold : DeviceWakeDepthNotWakeable;
    *Cold = Device->Node != NULL;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(!Held && !Timeout);
    Held = TRUE;
    ((PKMUTEX)Object)->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Held);
    if (Delayed)
        HOST_CHECK(!PowerPending);
    Held = FALSE;
    Mutex->OwnerThread = NULL;
    return 0;
}

/* The table of the messages lies in the memory of the function; it is not read when the function does not answer */
VOID
LbpSaveMessages(PBUS_DEVICE Device)
{
    HOST_CHECK(Held && (Dark || !(*Register(PMCSR) & PMCSR_STATE)));
    ++SavedMessages;
}

NTSTATUS
LbpRestoreMessages(PBUS_DEVICE Device)
{
    HOST_CHECK(Held && !Dark && !(*Register(PMCSR) & PMCSR_STATE) && (Config.Command & PCI_ENABLE_MEMORY_SPACE));
    ++RestoredMessages;
    return STATUS_SUCCESS;
}

PCM_RESOURCE_LIST LbpResources(ULONG Count, INTERFACE_TYPE Type, ULONG BusNumber) { return NULL; }
NTSTATUS LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child) { return STATUS_NOT_SUPPORTED; }
VOID LbpFindMessages(PBUS_DEVICE Device) { }
VOID LbpReadSlot(PBUS_DEVICE Device) { }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
NTSTATUS LbpFindFunction(AML_NODE *Root, ULONG Address, AML_NODE **Found) { *Found = NULL; return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }

static USHORT
Start(UCHAR Header, USHORT Command, UCHAR Space, UCHAR Interrupt, USHORT Flags)
{
    union { CM_RESOURCE_LIST List; UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    PCM_PARTIAL_RESOURCE_LIST Partial = &Assigned.List.List[0].PartialResourceList;
    BUS_DEVICE Device = {0};

    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x1022;
    Config.HeaderType = Header;
    Config.Command = Command;
    Device.Pci = TRUE;
    Device.PciConfig.HeaderType = Header;
    Assigned.List.Count = 1;
    if (Space != CmResourceTypeNull)
        Partial->PartialDescriptors[Partial->Count++].Type = Space;
    if (Interrupt != CmResourceTypeNull)
    {
        Partial->PartialDescriptors[Partial->Count].Type = Interrupt;
        Partial->PartialDescriptors[Partial->Count++].Flags = Flags;
    }
    HOST_CHECK(LbpConfigurePci(&Device, Partial->Count ? &Assigned.List : NULL, NULL) == STATUS_SUCCESS);
    return Config.Command;
}

/* A memory function at 0xFE000000 that was left in a power state, started again */
static VOID
Wake(UCHAR Header, USHORT Power, DEVICE_POWER_STATE Tracked)
{
    union { CM_RESOURCE_LIST List; UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Assigned = {0};
    const USHORT Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    BUS_DEVICE Device = {0};
    AML_NODE *Node = calloc(1, 4096);
    PPCI_PM_CAPABILITY Capability = (PPCI_PM_CAPABILITY)((PUCHAR)&Config + PM_OFFSET);

    HOST_CHECK(Node != NULL);
    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x1022;
    Config.HeaderType = Header;
    Config.Status = PCI_STATUS_CAPABILITIES_LIST;
    Config.CacheLineSize = 16;
    if (Header == PCI_DEVICE_TYPE)
    {
        Config.u.type0.BaseAddresses[0] = 0xFE000000;
        Config.u.type0.BaseAddresses[2] = 0xD000000C;
        Config.u.type0.BaseAddresses[3] = 1;
    }
    else
    {
        Config.u.type1.PrimaryBus = 1;
        Config.u.type1.SecondaryBus = 2;
        Config.u.type1.SubordinateBus = 5;
        Config.u.type1.MemoryBase = 0xFE00;
        Config.u.type1.MemoryLimit = 0xFE10;
    }
    Config.u.type0.CapabilitiesPtr = PM_OFFSET;
    Config.u.type0.InterruptLine = 11;
    Capability->Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    *Register(PMCSR) = Power;
    Device.Pci = TRUE;
    Device.PciConfig = Config;
    if (Tracked != PowerDeviceUnspecified)
        Device.Node = Node;
    Device.PowerState = Tracked;
    Dark = Device.PowerLost = Tracked == PowerDeviceD3;
    Waited = 10;
    Written = Firmware = Early = 0;
    Assigned.List.Count = 1;
    Assigned.List.List[0].PartialResourceList.Count = 1;
    Assigned.List.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;

    HOST_CHECK(LbpConfigurePci(&Device, &Assigned.List, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!Dark);
    HOST_CHECK(Firmware == (Tracked == PowerDeviceD3));
    HOST_CHECK(!(*Register(PMCSR) & PMCSR_STATE));
    HOST_CHECK((*Register(PMCSR) & ~PMCSR_STATE) == (Power & ~PMCSR_STATE));
    HOST_CHECK(!Early);
    HOST_CHECK(Config.Command == (Command | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Config.CacheLineSize == 16);
    HOST_CHECK(!memcmp(&Config.u, &Device.PciConfig.u, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr) - FIELD_OFFSET(PCI_COMMON_CONFIG, u)));
    HOST_CHECK(Config.u.type0.InterruptLine == 11);
    /* Nothing is written back to a function that kept its registers */
    if (Tracked != PowerDeviceD3 && (!(Power & PMCSR_STATE) || (Power & PMCSR_NO_SOFT_RESET)))
        HOST_CHECK(Written == 1);
    free(Node);
}

/* A function whose driver sends it to a state and back */
static VOID
Sleep(BOOLEAN Node, DEVICE_POWER_STATE State, USHORT Flags, UCHAR Version, BOOLEAN Cold, POWER_ACTION Action)
{
    PPCI_PM_CAPABILITY Capability = (PPCI_PM_CAPABILITY)((PUCHAR)&Config + PM_OFFSET);
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)((PUCHAR)&Config + EXPRESS);
    BOOLEAN Known = State == PowerDeviceD3 || State == PowerDeviceD1, Off;
    PCI_COMMON_CONFIG Before;
    BUS_DEVICE Device = {0};

    memset(&Config, 0, sizeof(Config));
    Config.VendorID = 0x1022;
    Config.Status = PCI_STATUS_CAPABILITIES_LIST;
    Config.Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT;
    Config.CacheLineSize = 16;
    Config.u.type0.BaseAddresses[0] = 0xFE000000;
    Config.u.type0.BaseAddresses[4] = 0xD000000C;
    Config.u.type0.BaseAddresses[5] = 1;
    Config.u.type0.CapabilitiesPtr = PM_OFFSET;
    Config.u.type0.InterruptLine = 11;
    Capability->Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    Capability->Header.Next = EXPRESS;
    Capability->PMC.Capabilities.Support.D1 = 1;
    *Register(PMCSR) = Flags;
    Express->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Express->ExpressCapabilities.CapabilityVersion = Version;
    *Register(EXPRESS_CONTROL) = 0x2937;
    *Register(EXPRESS_LINK) = 0x0143;
    *Register(EXPRESS_CONTROL2) = 0x0406;
    *Register(EXPRESS_LINK2) = 1;
    Before = Config;
    Device.Pci = TRUE;
    Device.NativeExpress = TRUE;
    Device.Node = Node ? calloc(1, 4096) : NULL;
    Device.PowerState = PowerDeviceD0;
    Device.Idle.ColdEnabled = Cold;
    Off = Node && Cold && State == PowerDeviceD3 && Action == PowerActionNone;
    Waited = 10;
    Written = Firmware = Early = Slept = NotReady = SavedMessages = RestoredMessages = 0;
    Dark = WentCold = FALSE;

    HOST_CHECK(LbpSetFunctionPower(&Device, State, Action) == STATUS_SUCCESS);
    HOST_CHECK(!Held && SavedMessages == 1 && Firmware == Node && WentCold == Off && Dark == Off && !Written);
    HOST_CHECK((*Register(PMCSR) & PMCSR_STATE) == (Known ? State - PowerDeviceD0 : 0));
    HOST_CHECK((*Register(PMCSR) & ~PMCSR_STATE) == Flags);
    HOST_CHECK(Slept == (Known ? 10 : 0));
    if (State == PowerDeviceD3)
        HOST_CHECK(Device.Idle.LastTransition == (Off ? LastDStateTransitionD3cold : LastDStateTransitionD3hot));
    /* Asked twice, it keeps what it saved while the function was awake */
    HOST_CHECK(LbpSetFunctionPower(&Device, State, Action) == STATUS_SUCCESS);
    HOST_CHECK(SavedMessages == 1);

    Slept = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Held && !Dark && !Early && RestoredMessages == 1 && !Device.Idle.Saved && !Device.PowerLost);
    HOST_CHECK(Slept == (Off ? 100 : Known ? 10 : 0));
    HOST_CHECK(!memcmp(&Config, &Before, Version < 2 && State == PowerDeviceD3 && !(Flags & PMCSR_NO_SOFT_RESET) ? EXPRESS_CONTROL2 : sizeof(Config)));
    if (Version < 2)
    {
        BOOLEAN Lost = State == PowerDeviceD3 && !(Flags & PMCSR_NO_SOFT_RESET);

        HOST_CHECK(*Register(EXPRESS_CONTROL2) == (Lost ? 0 : 0x0406));
        HOST_CHECK(*Register(EXPRESS_LINK2) == (Lost ? 0 : 1));
    }

    /* A function that is awake is left alone */
    Written = Slept = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Written && !Slept);
    free(Device.Node);
}

/* It comes back late, not at all, or was pulled out before */
static VOID
TestAbsent(VOID)
{
    BUS_DEVICE Device = {0};

    Device.Pci = TRUE;
    Device.Node = calloc(1, 4096);
    Device.PowerState = PowerDeviceD0;
    Device.Idle.ColdEnabled = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS && Dark);
    NotReady = 25;
    Slept = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Slept == 100 + 24 * 10 && !Device.Idle.Saved);

    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS && Dark);
    NotReady = MAXULONG;
    Slept = Written = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Slept == 1100 && !Written && !Held && Device.Idle.Saved);
    NotReady = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS && !Device.Idle.Saved);

    Dark = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS && !Device.Idle.Saved);
    Dark = FALSE;
    HOST_CHECK(LbpSetFunctionPower(&Device, (DEVICE_POWER_STATE)0, PowerActionNone) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LbpSetFunctionPower(&Device, (DEVICE_POWER_STATE)(PowerDeviceD3 + 1), PowerActionNone) == STATUS_INVALID_PARAMETER);
    free(Device.Node);
}

/* Registers of a running function, and what the controls of a PCI Express one hold */
static VOID
Run(PBUS_DEVICE Device, UCHAR Header)
{
    PPCI_PM_CAPABILITY Capability = (PPCI_PM_CAPABILITY)((PUCHAR)&Config + PM_OFFSET);
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)((PUCHAR)&Config + EXPRESS);

    memset(&Config, 0, sizeof(Config));
    memset(Device, 0, sizeof(*Device));
    Config.VendorID = 0x1022;
    Config.HeaderType = Header;
    Config.Status = PCI_STATUS_CAPABILITIES_LIST;
    Config.Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    Config.CacheLineSize = 16;
    if (Header == PCI_DEVICE_TYPE)
        Config.u.type0.BaseAddresses[0] = 0xFE000000;
    else
    {
        Config.u.type1.PrimaryBus = 1;
        Config.u.type1.SecondaryBus = 2;
        Config.u.type1.SubordinateBus = 5;
        Config.u.type1.MemoryBase = 0xFE00;
        Config.u.type1.MemoryLimit = 0xFE10;
    }
    Config.u.type0.CapabilitiesPtr = PM_OFFSET;
    Config.u.type0.InterruptLine = 11;
    Capability->Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    Capability->Header.Next = EXPRESS;
    Express->Header.CapabilityID = PCI_CAPABILITY_ID_PCI_EXPRESS;
    Express->ExpressCapabilities.CapabilityVersion = 2;
    *Register(EXPRESS_CONTROL) = 0x2937;
    *Register(EXPRESS_LINK) = 0x0143;
    *Register(EXPRESS_CONTROL2) = 0x0406;
    *Register(EXPRESS_LINK2) = 1;
    Device->Pci = TRUE;
    Device->NativeExpress = TRUE;
    Device->PciConfig = Config;
    Device->PowerState = PowerDeviceD0;
    Waited = 10;
    Written = Firmware = Early = Slept = NotReady = SavedMessages = RestoredMessages = 0;
    Dark = WentCold = FALSE;
}

static VOID
TestLinkAtStart(USHORT Power, USHORT Expected)
{
    BUS_DEVICE Device;
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)((PUCHAR)&Config + EXPRESS);

    Run(&Device, PCI_DEVICE_TYPE);
    Express->LinkCapabilities.ActiveStatePMSupport = L0sAndL1EntrySupport;
    Express->LinkCapabilities.ClockPowerManagement = 1;
    Express->LinkStatus.AsUSHORT = 0x3011;
    *Register(PMCSR) = Power;
    NativeWrites = 0;
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
    KeReleaseMutex(&Device.Lock, FALSE);
    HOST_CHECK(!Early && !Device.Idle.Saved && !Device.Idle.Slept);
    HOST_CHECK(*Register(PMCSR) == (Power & ~PMCSR_STATE));
    HOST_CHECK(Express->LinkControl.AsUSHORT == Expected);
    HOST_CHECK(Express->LinkStatus.AsUSHORT == 0x3011);
    HOST_CHECK(!NativeWrites);
}

static VOID
TestLinkPower(BOOLEAN Native, USHORT Link)
{
    BUS_DEVICE Device;
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)((PUCHAR)&Config + EXPRESS);

    Run(&Device, PCI_DEVICE_TYPE);
    Device.NativeExpress = Native;
    Express->LinkCapabilities.ActiveStatePMSupport = L0sAndL1EntrySupport;
    Express->LinkCapabilities.ClockPowerManagement = 1;
    Express->LinkControl.AsUSHORT = Link;
    Express->LinkStatus.AsUSHORT = 0x3011;
    *Register(PMCSR) = Native ? 0 : PMCSR_NO_SOFT_RESET;
    NativeWrites = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Device.Idle.Saved && (*Register(PMCSR) & PMCSR_STATE) == 3 && !NativeWrites);
    if (Native)
    {
        static const ULONG Controls[] = {EXPRESS_LINK, EXPRESS_LINK2, EXPRESS_CONTROL2};

        for (ULONG I = 0; I < RTL_NUMBER_OF(Controls); ++I)
        {
            RefusedControlOffset = Controls[I];
            HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_DEVICE_CONFIGURATION_ERROR);
            HOST_CHECK(!Held && Device.Idle.Saved && !*Register(PMCSR) && !*Register(RefusedControlOffset));
        }
        RefusedControlOffset = 0;
    }
    else
    {
        Express->LinkControl.AsUSHORT = 0x0040;
        Express->DeviceControl2.AsUSHORT = 0;
        Express->LinkControl2.AsUSHORT = 2;
    }
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Held && !Device.Idle.Saved && !Early && RestoredMessages == 1);
    HOST_CHECK(Express->LinkControl.AsUSHORT == (Native ? Link : 0x0040));
    HOST_CHECK(Express->DeviceControl2.AsUSHORT == (Native ? 0x0406 : 0));
    HOST_CHECK(Express->LinkControl2.AsUSHORT == (Native ? 1 : 2));
    HOST_CHECK(Express->LinkStatus.AsUSHORT == 0x3011);
    HOST_CHECK(Native || !NativeWrites);
}

static VOID
TestControlVersion(VOID)
{
    BUS_DEVICE Device;
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)((PUCHAR)&Config + EXPRESS);

    Run(&Device, PCI_DEVICE_TYPE);
    Express->ExpressCapabilities.CapabilityVersion = 1;
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    LbpHoldFunction(&Device);
    HOST_CHECK(Device.Idle.Saved);
    Express->ExpressCapabilities.CapabilityVersion = 2;
    Written = 0;
    HOST_CHECK(!LbpMoveControls(&Device, TRUE));
    HOST_CHECK(!Written && Device.Idle.Saved);
    HOST_CHECK(Express->DeviceControl2.AsUSHORT == 0x0406 && Express->LinkControl2.AsUSHORT == 1);
    Express->ExpressCapabilities.CapabilityVersion = 1;
    HOST_CHECK(LbpMoveControls(&Device, TRUE));
    KeReleaseMutex(&Device.Lock, FALSE);
}

static VOID
TestTruncatedControls(VOID)
{
    BUS_DEVICE Device;
    UCHAR At = sizeof(Config) - FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl2);

    Run(&Device, PCI_DEVICE_TYPE);
    Config.u.type0.CapabilitiesPtr = At;
    memcpy((PUCHAR)&Config + At, (PUCHAR)&Config + EXPRESS, sizeof(Config) - At);
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    LbpHoldFunction(&Device);
    HOST_CHECK(!Device.Idle.Saved && !Device.Idle.Slept);
    KeReleaseMutex(&Device.Lock, FALSE);
}

static ULONG PowerReports;

POWER_STATE NTAPI
PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(!Held && Type == DevicePowerState && State.DeviceState == PowerDeviceD3);
    if (Config.Status & PCI_STATUS_CAPABILITIES_LIST)
        HOST_CHECK((*Register(PMCSR) & PMCSR_STATE) == 3 && !PowerPending);
    ++PowerReports;
    return State;
}

static VOID
TestRemovedBridge(VOID)
{
    BUS_DEVICE Device;
    CM_RESOURCE_LIST Assigned = {0};

    Run(&Device, PCI_BRIDGE_TYPE | PCI_MULTIFUNCTION);
    Config.Command |= PCI_ENABLE_IO_SPACE | PCI_DISABLE_LEVEL_INTERRUPT;
    CommandAtD3 = MAXUSHORT;
    *Register(PMCSR) = PMCSR_PME_STATUS;
    LbpDebuggerCount = 1;
    LbpDebuggers[0].Bus = Config.u.type1.SecondaryBus;
    LbpPowerDown(&Device);
    LbpDebuggerCount = 0;
    LbpScreen.Present = TRUE;
    LbpScreen.Bus = Config.u.type1.SubordinateBus;
    LbpPowerDown(&Device);
    LbpScreen.Present = FALSE;
    HOST_CHECK(!PowerReports && !Device.Idle.Saved && !Slept && *Register(PMCSR) == PMCSR_PME_STATUS);
    HOST_CHECK(!Written && Config.Command == (LBP_DECODES | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT));

    Delayed = TRUE;
    Transitions = 0;
    LbpPowerDown(&Device);
    HOST_CHECK(!Held && PowerReports == 1 && Device.Idle.Saved);
    HOST_CHECK(CommandAtD3 == PCI_DISABLE_LEVEL_INTERRUPT);
    HOST_CHECK(Config.Command == PCI_DISABLE_LEVEL_INTERRUPT);
    HOST_CHECK(Written == 1 && !Early);
    HOST_CHECK(Transitions == 1 && *Register(PMCSR) == (PMCSR_PME_STATUS | 3));
    Assigned.Count = 1;
    Assigned.List[0].PartialResourceList.Count = 1;
    Assigned.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpConfigurePci(&Device, &Assigned, NULL) == STATUS_SUCCESS);
    KeReleaseMutex(&Device.Lock, FALSE);
    HOST_CHECK(Transitions == 2 && !Early && !Device.Idle.Saved && !PowerPending);
    HOST_CHECK(*Register(PMCSR) == PMCSR_PME_STATUS);
    Device.PciConfig.Command |= PCI_DISABLE_LEVEL_INTERRUPT;
    HOST_CHECK(!memcmp(&Config, &Device.PciConfig, PCI_COMMON_HDR_LENGTH));
    HOST_CHECK(*Register(EXPRESS_CONTROL) == 0x2937);
    Delayed = FALSE;

    Run(&Device, PCI_BRIDGE_TYPE);
    Config.Status = 0;
    Config.Command |= PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT;
    LbpPowerDown(&Device);
    LbpPowerDown(&Device);
    HOST_CHECK(!Held && Written == 1 && !Slept && PowerReports == 3);
    HOST_CHECK(Config.Command == (PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT));

    Run(&Device, PCI_BRIDGE_TYPE);
    FailCommand = TRUE;
    LbpPowerDown(&Device);
    FailCommand = FALSE;
    HOST_CHECK(!Held && !Device.Idle.Saved && !Slept && PowerReports == 3);
    HOST_CHECK(!*Register(PMCSR) && Config.Command == Device.PciConfig.Command);
}

static VOID
TestBridgeRestart(VOID)
{
    CM_RESOURCE_LIST Assigned = {0};
    BUS_DEVICE Device;
    PCI_COMMON_CONFIG Before;

    Run(&Device, PCI_BRIDGE_TYPE);
    Config.Command |= PCI_DISABLE_LEVEL_INTERRUPT;
    Config.u.type1.IOBase = 0xF0;
    Device.PciConfig = Before = Config;
    Assigned.Count = 1;
    Assigned.List->PartialResourceList.Count = 1;
    Assigned.List->PartialResourceList.PartialDescriptors->Type = CmResourceTypeMemory;
    Assigned.List->PartialResourceList.PartialDescriptors->Flags = CM_RESOURCE_MEMORY_WINDOW_DECODE;
    Assigned.List->PartialResourceList.PartialDescriptors->u.Memory.Start.QuadPart = 0xFE000000;
    Assigned.List->PartialResourceList.PartialDescriptors->u.Memory.Length = 0x200000;
    CommandWrites = 0;
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpConfigurePci(&Device, &Assigned, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!CommandWrites);
    Device.Started = Device.FixedPortWindow = TRUE;
    HOST_CHECK(LbpConfigurePci(&Device, &Assigned, NULL) == STATUS_SUCCESS);
    HOST_CHECK(CommandWrites == 2 && Commands[0] == PCI_DISABLE_LEVEL_INTERRUPT && Commands[1] == Before.Command);
    HOST_CHECK(!memcmp(&Config, &Before, sizeof(Before)));
    KeReleaseMutex(&Device.Lock, FALSE);
}

static VOID
TestNewFunctionInD3(BOOLEAN Native, USHORT Flags, BOOLEAN Restart, BOOLEAN HotPlug)
{
    BUS_DEVICE Device, Bus = {0}, Bridge = {0};

    Run(&Device, PCI_DEVICE_TYPE);
    Device.NativeExpress = Native;
    Bus.Pci = Bus.Fdo = TRUE;
    Bus.Started = HotPlug;
    Bridge.Pci = Bridge.Started = TRUE;
    Bridge.Idle.LastTransition = Restart ? LastDStateTransitionD3hot : LastDStateTransitionStatusUnknown;
    Device.Parent = &Bus;
    Device.Bridge = Bus.Bridge = &Bridge;
    *Register(EXPRESS_CONTROL) = 0x2030;
    *Register(EXPRESS_LINK) = 0;
    *Register(EXPRESS_CONTROL2) = 6;
    *Register(PM_OFFSET + FIELD_OFFSET(PCI_PM_CAPABILITY, PMC)) = 3;
    *Register(PMCSR) = 3 | Flags;
    Device.PciConfig = Config;
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    LbpReadPowerAbility(&Device);
    Bus.Lock.OwnerThread = NULL;
    Device.HotPlugged = HotPlug;
    LoseControls = TRUE;
    HOST_CHECK(!Device.Idle.Saved && Device.PowerAbility == 3);
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    if (Native && Flags && Restart && !HotPlug)
    {
        RefusedControlOffset = EXPRESS_LINK2;
        HOST_CHECK(LbpWakeFunction(&Device) == STATUS_DEVICE_CONFIGURATION_ERROR);
        HOST_CHECK(Device.Idle.Saved && !*Register(EXPRESS_LINK2));
        RefusedControlOffset = 0;
    }
    HOST_CHECK(LbpWakeFunction(&Device) == STATUS_SUCCESS);
    HOST_CHECK(!Device.Idle.Saved && !Early && *Register(PMCSR) == Flags);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == (Restart && !HotPlug ? 0x2030 : 0));
    HOST_CHECK(*Register(EXPRESS_LINK) == 0);
    HOST_CHECK(*Register(EXPRESS_CONTROL2) == (Native && Restart && !HotPlug ? 6 : 0));
    HOST_CHECK(*Register(EXPRESS_LINK2) == (Native && Restart && !HotPlug ? 1 : 0));
    HOST_CHECK(Config.u.type0.BaseAddresses[0] == 0xFE000000);
    HOST_CHECK(LbpWakeFunction(&Device) == STATUS_SUCCESS);
    KeReleaseMutex(&Device.Lock, FALSE);
    LoseControls = FALSE;
}

static VOID
TestImmediateRestart(BOOLEAN FirmwareNode)
{
    BUS_DEVICE Device;
    AML_NODE Node = {0};
    CM_RESOURCE_LIST Assigned = {0};

    Run(&Device, PCI_DEVICE_TYPE);
    if (FirmwareNode)
        Device.Node = &Node;
    *Register(PMCSR) = PMCSR_PME_STATUS;
    Assigned.Count = 1;
    Assigned.List[0].PartialResourceList.Count = 1;
    Assigned.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    Transitions = 0;
    Delayed = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Held && Device.Idle.Saved);
    HOST_CHECK(!PowerPending && Transitions == 1 && (*Register(PMCSR) & PMCSR_STATE) == 3);
    HOST_CHECK(Slept == 10 && !Early && !Written);
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpConfigurePci(&Device, &Assigned, NULL) == STATUS_SUCCESS);
    KeReleaseMutex(&Device.Lock, FALSE);
    HOST_CHECK(!Early && !PowerPending && Transitions == 2);
    HOST_CHECK(Slept == 20 && !Device.Idle.Saved);
    HOST_CHECK(Firmware == (FirmwareNode ? 2 : 0));
    HOST_CHECK(Device.PowerState == PowerDeviceD0 && !Device.PowerLost);
    HOST_CHECK(*Register(PMCSR) == PMCSR_PME_STATUS);
    HOST_CHECK(Config.Command == (Device.PciConfig.Command | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Config.u.type0.BaseAddresses[0] == 0xFE000000);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == 0x2937);
    HOST_CHECK(*Register(EXPRESS_LINK) == 0x0143);
    HOST_CHECK(*Register(EXPRESS_CONTROL2) == 0x0406);
    HOST_CHECK(*Register(EXPRESS_LINK2) == 1);
    Delayed = FALSE;
}

/* The system sleeps while the driver of the function leaves it in D0 */
static VOID
TestSystemSleep(UCHAR Header)
{
    static const SYSTEM_POWER_STATE States[] = {PowerSystemSleeping2, PowerSystemSleeping3, PowerSystemHibernate};
    PCI_COMMON_CONFIG Before;
    BUS_DEVICE Device;
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(States); ++I)
    {
        Run(&Device, Header);
        Before = Config;
        HOST_CHECK(LbpSetFunctionSystem(&Device, States[I]) == STATUS_SUCCESS);
        HOST_CHECK(!Held && !Written && !Slept && !Firmware && SavedMessages == 1 && !(*Register(PMCSR) & PMCSR_STATE));
        Reset();
        Waited = 10;
        HOST_CHECK(memcmp(&Config, &Before, sizeof(Config)));
        HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(!Held && !Early && RestoredMessages == 1 && !Device.Idle.Saved && !Device.Idle.Slept);
        HOST_CHECK(!memcmp(&Config, &Before, sizeof(Config)));
        Written = 0;
        HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_SUCCESS && !Written && RestoredMessages == 1);
    }

    /* Nothing is lost in S1, and nothing comes back after a power-off */
    Run(&Device, Header);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping1) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(!SavedMessages && !Device.Idle.Saved && !Device.Idle.Slept && !Written);
}

/* The driver sends the function to D3 after the system request went by, and back after the wake */
static VOID
TestSystemSleepOfDriver(VOID)
{
    PCI_COMMON_CONFIG Before;
    BUS_DEVICE Device;

    Run(&Device, PCI_DEVICE_TYPE);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping3) == STATUS_SUCCESS && Device.Idle.Slept);
    /* What it changed in between counts */
    Config.CacheLineSize = 32;
    *Register(EXPRESS_CONTROL) = 0x5937;
    Before = Config;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionSleep) == STATUS_SUCCESS);
    HOST_CHECK(SavedMessages == 2 && Device.Idle.Saved && !Device.Idle.Slept && (*Register(PMCSR) & PMCSR_STATE) == 3);
    *Register(PMCSR) &= ~PMCSR_STATE;
    Reset();
    Waited = 10;
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_SUCCESS);
    HOST_CHECK(Device.Idle.Saved && !RestoredMessages && !Config.Command);
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(RestoredMessages == 1 && !Device.Idle.Saved && !memcmp(&Config, &Before, sizeof(Config)));

    /* The device request came first: the function in D3 keeps what was saved then */
    Run(&Device, PCI_DEVICE_TYPE);
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionSleep) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping3) == STATUS_SUCCESS);
    HOST_CHECK(SavedMessages == 1 && Device.Idle.Saved && !Device.Idle.Slept);

    /* A driver that asks for D0 before the system request comes back */
    Run(&Device, PCI_DEVICE_TYPE);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping3) == STATUS_SUCCESS);
    Before = Config;
    Reset();
    Waited = 10;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Device.Idle.Slept && !memcmp(&Config, &Before, sizeof(Config)));
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_SUCCESS && RestoredMessages == 1);

    /* It was pulled out before, or while the system slept */
    Run(&Device, PCI_DEVICE_TYPE);
    Dark = TRUE;
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping3) == STATUS_SUCCESS && !Device.Idle.Saved && !Device.Idle.Slept);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_SUCCESS && !Written);
    Run(&Device, PCI_DEVICE_TYPE);
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemSleeping3) == STATUS_SUCCESS && Device.Idle.Slept);
    Dark = TRUE;
    HOST_CHECK(LbpSetFunctionSystem(&Device, PowerSystemWorking) == STATUS_DEVICE_CONFIGURATION_ERROR && !Written && !Held);
    Dark = FALSE;
}

/* The debugger's device and the bridge above it stay awake */
static VOID
TestDebugger(VOID)
{
    BUS_DEVICE Device = {0};

    *Register(PMCSR) = 0;
    Device.Pci = TRUE;
    Device.BusNumber = 3;
    LbpDebuggers[0].Bus = 3;
    LbpDebuggerCount = 1;
    Firmware = SavedMessages = 0;
    HOST_CHECK(LbpSetFunctionPower(&Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!(*Register(PMCSR) & PMCSR_STATE) && !SavedMessages && !Firmware);
    LbpDebuggerCount = 0;
}

static VOID NTAPI Reference(PVOID Context) { ++((PBUS_DEVICE)Context)->BusNumber; }
static VOID NTAPI Dereference(PVOID Context) { --((PBUS_DEVICE)Context)->BusNumber; }

static VOID
TestInterface(VOID)
{
    D3COLD_LAST_TRANSITION_STATUS Last = LastDStateTransitionD3cold;
    DEVICE_WAKE_DEPTH Depth = DeviceWakeDepthMaximum;
    D3COLD_SUPPORT_INTERFACE Interface;
    IO_STACK_LOCATION Stack = {0};
    BUS_DEVICE Device = {0};
    BOOLEAN Supported = 2;

    Device.Pci = TRUE;
    Stack.Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    Stack.Parameters.QueryInterface.Size = sizeof(Interface);
    HOST_CHECK(LbpQueryCold(&Device, &Stack, Reference, Dereference) == STATUS_NOT_SUPPORTED);
    Stack.Parameters.QueryInterface.Version = D3COLD_SUPPORT_INTERFACE_VERSION + 1;
    Stack.Parameters.QueryInterface.Size = sizeof(Interface) - 1;
    HOST_CHECK(LbpQueryCold(&Device, &Stack, Reference, Dereference) == STATUS_NOT_SUPPORTED && !Device.BusNumber);
    Stack.Parameters.QueryInterface.Size = sizeof(Interface);
    HOST_CHECK(LbpQueryCold(&Device, &Stack, Reference, Dereference) == STATUS_SUCCESS && Device.BusNumber == 1);
    HOST_CHECK(Interface.Version == D3COLD_SUPPORT_INTERFACE_VERSION && Interface.Size == sizeof(Interface));
    Interface.SetD3ColdSupport(Interface.Context, TRUE);
    HOST_CHECK(Device.Idle.ColdEnabled);
    HOST_CHECK(Interface.GetIdleWakeInfo(Interface.Context, PowerSystemWorking, &Depth) == STATUS_SUCCESS && Depth == DeviceWakeDepthNotWakeable);
    HOST_CHECK(Interface.GetIdleWakeInfo(Interface.Context, PowerSystemSleeping3, &Depth) == STATUS_NOT_IMPLEMENTED);
    HOST_CHECK(Interface.GetD3ColdCapability(Interface.Context, &Supported) == STATUS_SUCCESS && !Supported);
    HOST_CHECK(Interface.GetBusDriverD3ColdSupport(Interface.Context, &Supported) == STATUS_SUCCESS && Supported);
    Interface.GetLastTransitionStatus(Interface.Context, &Last);
    HOST_CHECK(Last == LastDStateTransitionStatusUnknown);
    Interface.InterfaceDereference(Interface.Context);
    HOST_CHECK(!Device.BusNumber);
}

static VOID
AddExpress(PPCI_COMMON_CONFIG Function, ULONG Supported, USHORT Control)
{
    PUCHAR Bytes = (PUCHAR)Function;

    memset(Function, 0, sizeof(*Function));
    Function->VendorID = 0x1022;
    Function->Status = PCI_STATUS_CAPABILITIES_LIST;
    Function->u.type0.CapabilitiesPtr = EXPRESS;
    Bytes[EXPRESS] = PCI_CAPABILITY_ID_PCI_EXPRESS;
    memcpy(Bytes + EXPRESS_LIMITS, &Supported, sizeof(Supported));
    memcpy(Bytes + EXPRESS_CONTROL, &Control, sizeof(Control));
}

/*
 * A function that receives a packet larger than its Max_Payload_Size drops it as malformed (PCI Express Base
 * Specification, 2.2.2), so it has to take what the bridge above it may send before a driver uses it.
 */
static VOID
TestPayload(VOID)
{
    const USHORT Others = 0x2010 | 0x0001;
    ULONG Above, Supported, Now, Expected;
    BUS_DEVICE Bridge = {0}, Device;

    Bridge.Pci = TRUE;
    Bridge.BusNumber = PORT_BUS;
    Run(&Device, PCI_DEVICE_TYPE);
    Device.Bridge = &Bridge;
    Device.NativeExpress = FALSE;
    AddExpress(&Port, 5, PAYLOAD(2));
    AddExpress(&Config, 5, PAYLOAD(1));
    LbpMatchPayload(&Device);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == PAYLOAD(2));
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    LbpSaveFunction(&Device);
    HOST_CHECK(Device.Idle.Saved);
    *Register(EXPRESS_CONTROL) = 0;
    HOST_CHECK(LbpMoveControls(&Device, TRUE));
    KeReleaseMutex(&Device.Lock, FALSE);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == PAYLOAD(2));

    for (Above = 0; Above <= 5; ++Above)
        for (Supported = 0; Supported <= 5; ++Supported)
            for (Now = 0; Now <= Supported; ++Now)
            {
                memset(&Device, 0, sizeof(Device));
                Device.Pci = TRUE;
                Device.Bridge = &Bridge;
                AddExpress(&Port, 5, PAYLOAD(Above));
                AddExpress(&Config, Supported, PAYLOAD(Now) | Others);
                Device.PciConfig = Config;
                Expected = Supported >= Above ? Above : Now;
                Written = 0;
                Waited = 10;
                HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
                HOST_CHECK_MSG(*Register(EXPRESS_CONTROL) == (PAYLOAD(Expected) | Others),
                               "bridge %u, function %u of %u: control %x", (unsigned)Above, (unsigned)Now, (unsigned)Supported,
                               *Register(EXPRESS_CONTROL));
                /* One more is the command register */
                HOST_CHECK(Written == 1 + (Expected != Now));
            }

    /* On the root bus, and below a bridge that is not PCI Express, the firmware's value stays */
    AddExpress(&Config, 2, PAYLOAD(1));
    Device.Bridge = NULL;
    HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == PAYLOAD(1));
    AddExpress(&Port, 5, PAYLOAD(2));
    Port.Status = 0;
    Device.Bridge = &Bridge;
    HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == PAYLOAD(1));

    /* A conventional function behind a port has nothing to set */
    AddExpress(&Port, 5, PAYLOAD(2));
    AddExpress(&Config, 0, 0);
    Config.Status = 0;
    HOST_CHECK(LbpConfigurePci(&Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(*Register(EXPRESS_CONTROL) == 0);
}

static ULONG Stopped;

VOID
LbpStopMessages(PBUS_DEVICE Device)
{
    (void)Device;
    ++Stopped;
}

/* A stopped function gives up its ranges and its access to memory, other bits stay */
static USHORT
Stop(PBUS_DEVICE Device, UCHAR Header, USHORT Vendor)
{
    memset(&Config, 0, sizeof(Config));
    Config.VendorID = Vendor;
    Config.HeaderType = Device->PciConfig.HeaderType = Header;
    Config.Command = PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT;
    Stopped = 0;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    LbpQuietFunction(Device);
    LbpQuietFunction(Device);
    KeReleaseMutex(&Device->Lock, FALSE);
    HOST_CHECK(Stopped == 2);
    return Config.Command;
}

static VOID
TestStop(VOID)
{
    const USHORT All = PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT;
    BUS_DEVICE Device = {0};

    Device.Pci = TRUE;
    KeInitializeMutex(&Device.Lock, 0);
    HOST_CHECK(Stop(&Device, PCI_DEVICE_TYPE, 0x1022) == (PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT));
    HOST_CHECK(Stop(&Device, PCI_BRIDGE_TYPE, 0x1022) == All);

    LbpScreen.Present = TRUE;
    LbpScreen.Segment = Device.Segment;
    LbpScreen.Bus = Device.BusNumber;
    LbpScreen.Address = Device.Address;
    HOST_CHECK(Stop(&Device, PCI_DEVICE_TYPE, 0x1022) == All);
    LbpScreen.Address++;
    HOST_CHECK(Stop(&Device, PCI_DEVICE_TYPE, 0x1022) == (PCI_ENABLE_SERR | PCI_DISABLE_LEVEL_INTERRUPT));
    LbpScreen.Present = FALSE;

    LbpDebuggers[0].Bus = Device.BusNumber;
    LbpDebuggers[0].Slot = Device.SlotNumber;
    LbpDebuggerCount = 1;
    HOST_CHECK(Stop(&Device, PCI_DEVICE_TYPE, 0x1022) == All);
    LbpDebuggerCount = 0;
}

int
main(void)
{
    const USHORT Memory = PCI_ENABLE_MEMORY_SPACE, Master = PCI_ENABLE_BUS_MASTER, Quiet = PCI_DISABLE_LEVEL_INTERRUPT;

    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, Quiet, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypePort, CmResourceTypeNull, 0) == (PCI_ENABLE_IO_SPACE | Master | Quiet));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, 0, CmResourceTypeMemory, CmResourceTypeInterrupt, MESSAGE_LINE) == (Memory | Master | Quiet));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, Memory | Master, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, 0, CmResourceTypeNull, CmResourceTypeNull, 0) == (Master | Quiet));
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, Memory, CmResourceTypeMemory, CmResourceTypeNull, 0) == (Memory | Master | Quiet));
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, Quiet, CmResourceTypeMemory, CmResourceTypeInterrupt, 0) == (Memory | Master));
    HOST_CHECK(Start(PCI_BRIDGE_TYPE, 0, CmResourceTypeMemory, CmResourceTypeInterrupt, MESSAGE_LINE) == (Memory | Master | Quiet));
    HOST_CHECK(Start(PCI_DEVICE_TYPE, PCI_ENABLE_SERR, CmResourceTypeMemory, CmResourceTypeNull, 0) == (Memory | Master | Quiet | PCI_ENABLE_SERR));
    TestStop();

    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceD0);
    Wake(PCI_DEVICE_TYPE, 3, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 3 | PMCSR_PME_STATUS, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 3 | PMCSR_NO_SOFT_RESET, PowerDeviceUnspecified);
    Wake(PCI_DEVICE_TYPE, 0, PowerDeviceD3);
    Wake(PCI_DEVICE_TYPE, 3, PowerDeviceD3);
    Wake(PCI_BRIDGE_TYPE, 3, PowerDeviceUnspecified);
    TestLinkAtStart(0, 0x0143);
    TestLinkAtStart(3 | PMCSR_NO_SOFT_RESET, 0x0143);
    TestLinkAtStart(3 | PMCSR_PME_STATUS, 0);
    TestLinkPower(FALSE, 0x0143);
    TestLinkPower(TRUE, 0x0143);
    TestLinkPower(TRUE, 0);
    TestControlVersion();
    TestTruncatedControls();
    TestBridgeRestart();
    TestNewFunctionInD3(TRUE, PMCSR_NO_SOFT_RESET, TRUE, FALSE);
    TestNewFunctionInD3(TRUE, 0, TRUE, FALSE);
    TestNewFunctionInD3(FALSE, 0, TRUE, FALSE);
    TestNewFunctionInD3(TRUE, PMCSR_NO_SOFT_RESET, FALSE, FALSE);
    TestNewFunctionInD3(TRUE, PMCSR_NO_SOFT_RESET, TRUE, TRUE);
    TestImmediateRestart(FALSE);
    TestImmediateRestart(TRUE);
    TestRemovedBridge();

    for (UCHAR Version = 1; Version <= 2; ++Version)
        for (DEVICE_POWER_STATE State = PowerDeviceD1; State <= PowerDeviceD3; ++State)
        {
            Sleep(FALSE, State, 0, Version, TRUE, PowerActionNone);
            Sleep(TRUE, State, PMCSR_PME_STATUS, Version, FALSE, PowerActionNone);
            Sleep(TRUE, State, PMCSR_NO_SOFT_RESET, Version, FALSE, PowerActionNone);
            Sleep(TRUE, State, 0, Version, TRUE, PowerActionNone);
            Sleep(TRUE, State, 0, Version, TRUE, PowerActionSleep);
        }
    TestSystemSleep(PCI_DEVICE_TYPE);
    TestSystemSleep(PCI_BRIDGE_TYPE);
    TestSystemSleepOfDriver();
    TestAbsent();
    TestDebugger();
    TestInterface();
    TestPayload();
    return HOST_CHECK_DONE();
}
