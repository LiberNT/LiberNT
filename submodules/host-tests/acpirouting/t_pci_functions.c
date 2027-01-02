/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A quiet link, a reset and the ROM of a PCI function, and what the function keeps through them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"
#include <initguid.h>
#undef __WDMGUID_H
#include "ntos/bus/pcifunc.c"
#include "ntos/bus/pcicap.c"
#include <hostrt.h>

#define FUNCTIONS 3
#define EXPRESS 0x80
#define PM 0x50
#define PMCSR_OFFSET (PM + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))
#define REG(Field) FIELD_OFFSET(PCI_COMMON_CONFIG, Field)
#define EXPRESS_REG(Field) (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, Field))
#define COMMAND (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER)
#define ROM_SIZE 0x20000
#define RANGE 0xF0000000

HAL_DISPATCH HalDispatchTable;
static BUS_DEVICE Bus, Port, Devices[FUNCTIONS];
static UCHAR Space[FUNCTIONS][256];
static UCHAR Rom[ROM_SIZE];
static ULONG Resets, Waited, Completions, Saves, Restores, FailAt, Failures;
static ULONG CommandStops, PoweredDown, NativeWrites;
static BOOLEAN FailWrite;
static NTSTATUS Completed;

static ULONG
Index(PBUS_DEVICE Device)
{
    HOST_CHECK(Device >= Devices && Device < Devices + FUNCTIONS);
    return (ULONG)(Device - Devices);
}

#define WORD(I, Offset) (*(PUSHORT)&Space[I][Offset])
#define LONGWORD(I, Offset) (*(PULONG)&Space[I][Offset])

/* What a reset takes from a function */
static VOID
Forget(ULONG I)
{
    WORD(I, REG(Command)) = 0;
    memset(&Space[I][REG(u.type0.BaseAddresses)], 0, 6 * sizeof(ULONG));
    WORD(I, EXPRESS_REG(DeviceControl)) = 0;
    WORD(I, EXPRESS_REG(DeviceControl2)) = 0;
    WORD(I, EXPRESS_REG(LinkControl2)) = 0;
    Waited = 0;
}

BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    ULONG I;

    if (Device == &Port)
    {
        HOST_CHECK(!Write);
        memset(Data, 0, Size);
        if (Offset == EXPRESS_REG(ExpressCapabilities))
            *(PUSHORT)Data = (USHORT)(2 | PciExpressRootPort << 4);
        else if (Offset == REG(Status))
            *(PUSHORT)Data = PCI_STATUS_CAPABILITIES_LIST;
        else if (Offset == REG(u.type1.CapabilitiesPtr))
            *(PUCHAR)Data = EXPRESS;
        else if (Offset == EXPRESS)
            *(PUCHAR)Data = PCI_CAPABILITY_ID_PCI_EXPRESS;
        return TRUE;
    }
    I = Index(Device);
    HOST_CHECK(Offset + Size <= sizeof(Space[I]));
    if (Failures && Offset == FailAt && (!FailWrite || Write))
    {
        --Failures;
        return FALSE;
    }
    if (!Write)
    {
        memcpy(Data, &Space[I][Offset], Size);
        return TRUE;
    }
    if (Offset == REG(Command) && *(PUSHORT)Data == PCI_DISABLE_LEVEL_INTERRUPT)
        ++CommandStops;
    if (Offset == EXPRESS_REG(LinkControl) || Offset == EXPRESS_REG(DeviceControl2) || Offset == EXPRESS_REG(LinkControl2))
    {
        HOST_CHECK(Size == sizeof(USHORT));
        HOST_CHECK(Device->Lock.OwnerThread == KeGetCurrentThread());
        ++NativeWrites;
    }
    if (Offset == PMCSR_OFFSET)
    {
        PCI_PMCSR State = ((PPCI_PM_CAPABILITY)&Space[I][PM])->PMCSR.ControlStatus;

        if (State.PowerState == 3 && !State.NoSoftReset && !(*(PUSHORT)Data & 3))
            WORD(I, EXPRESS_REG(LinkControl)) = 0;
        if ((*(PUSHORT)Data & 3) == 3 && WORD(I, REG(Command)) == PCI_DISABLE_LEVEL_INTERRUPT)
            ++PoweredDown;
    }
    if (Offset == EXPRESS_REG(DeviceControl) && (*(PUSHORT)Data & 0x8000))
    {
        HOST_CHECK(WORD(I, REG(Command)) == PCI_DISABLE_LEVEL_INTERRUPT);
        ++Resets;
        Forget(I);
        return TRUE;
    }
    HOST_CHECK(!Resets || Waited >= PCI_RESET_SETTLE_MS);
    memcpy(&Space[I][Offset], Data, Size);
    if (Offset == REG(u.type0.ROMBaseAddress))
        LONGWORD(I, Offset) &= ~(ROM_SIZE - 1) | PCI_ROMADDRESS_ENABLED;
    return TRUE;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Mode == KernelMode && !Alertable && Interval->QuadPart < 0);
    Waited += (ULONG)(-Interval->QuadPart / 10000);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKMUTEX Mutex = Object;

    HOST_CHECK(!Mutex->OwnerThread && !Timeout);
    Mutex->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex->OwnerThread == KeGetCurrentThread());
    Mutex->OwnerThread = NULL;
    return 0;
}

VOID LbpSaveMessages(PBUS_DEVICE Device) { ++Saves; }
NTSTATUS LbpRestoreMessages(PBUS_DEVICE Device) { ++Restores; return STATUS_SUCCESS; }
NTSTATUS LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold) { return STATUS_NOT_SUPPORTED; }
VOID LbpQueryIdlePower(PBUS_DEVICE Device, PDEVICE_WAKE_DEPTH Depth, PBOOLEAN Cold) { *Cold = FALSE; }
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return FALSE; }
ULONG PciIdsSubsystem(PPCI_DEVICE Device) { return 0; }
static VOID NTAPI Reference(PVOID Context) { }

BOOLEAN NTAPI
HalTranslateBusAddress(INTERFACE_TYPE Type, ULONG Number, PHYSICAL_ADDRESS Address, PULONG AddressSpace, PPHYSICAL_ADDRESS Translated)
{
    HOST_CHECK(Type == PCIBus && Number == 0x123405 && !*AddressSpace);
    *Translated = Address;
    return TRUE;
}

/* The ROM answers alone, or the read is lost */
PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Caching)
{
    ULONG Base = LONGWORD(0, REG(u.type0.ROMBaseAddress)), I;
    ULONGLONG Range;

    HOST_CHECK((Base & PCI_ROMADDRESS_ENABLED) && (WORD(0, REG(Command)) & PCI_ENABLE_MEMORY_SPACE));
    Base &= ~PCI_ROMADDRESS_ENABLED;
    HOST_CHECK(Address.QuadPart >= Base && Address.QuadPart + Size <= (ULONGLONG)Base + ROM_SIZE);
    for (I = 0; I < 6; ++I)
    {
        Range = LONGWORD(0, REG(u.type0.BaseAddresses) + I * 4);
        if ((Range & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
            Range |= (ULONGLONG)LONGWORD(0, REG(u.type0.BaseAddresses) + ++I * 4) << 32;
        HOST_CHECK((Range & ~0xFULL) != Base);
    }
    return Rom + (Address.QuadPart - Base);
}

VOID NTAPI MmUnmapIoSpace(PVOID Base, SIZE_T Size) { }

/* A display and its sound function below a root port; the display has a range above 4 GB whose low half is the one of the range below it */
static VOID
Prepare(VOID)
{
    static union { CM_RESOURCE_LIST List; UCHAR Bytes[sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)]; } Ranges;
    PCM_PARTIAL_RESOURCE_LIST Partial = &Ranges.List.List[0].PartialResourceList;
    PPCI_COMMON_CONFIG Config;
    ULONG I;

    memset(&Bus, 0, sizeof(Bus));
    memset(&Port, 0, sizeof(Port));
    memset(Devices, 0, sizeof(Devices));
    memset(Space, 0, sizeof(Space));
    CommandStops = PoweredDown = NativeWrites = 0;
    FailWrite = FALSE;
    Resets = Waited = Completions = Saves = Restores = Failures = 0;
    Bus.Fdo = Bus.Pci = Port.Pci = TRUE;
    Bus.Bridge = &Port;
    InitializeListHead(&Bus.Children);
    IoInitializeRemoveLock(&Bus.RemoveLock, 0, 0, 0);
    for (I = 0; I < FUNCTIONS; ++I)
    {
        Config = (PPCI_COMMON_CONFIG)Space[I];
        Config->VendorID = 0x1002;
        Config->DeviceID = (USHORT)(0x1000 + I);
        Config->Command = COMMAND;
        Config->Status = PCI_STATUS_CAPABILITIES_LIST;
        Config->BaseClass = I ? PCI_CLASS_MULTIMEDIA_DEV : PCI_CLASS_DISPLAY_CTLR;
        Config->u.type0.CapabilitiesPtr = PM;
        Config->u.type0.BaseAddresses[0] = I ? 0xE0000000 + I * 0x10000 : RANGE | PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE;
        Config->u.type0.BaseAddresses[1] = I ? 0 : 2;
        Config->u.type0.BaseAddresses[2] = I ? 0 : RANGE;
        Space[I][PM] = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
        Space[I][PM + 1] = EXPRESS;
        Space[I][EXPRESS] = PCI_CAPABILITY_ID_PCI_EXPRESS;
        WORD(I, EXPRESS_REG(ExpressCapabilities)) = 2 | PciExpressEndpoint << 4;
        LONGWORD(I, EXPRESS_REG(DeviceCapabilities)) = 1 << 28;
        WORD(I, EXPRESS_REG(DeviceControl)) = 0x2810;
        Devices[I].Pci = Devices[I].Started = TRUE;
        Devices[I].NativeExpress = TRUE;
        Devices[I].Parent = &Bus;
        Devices[I].Bridge = &Port;
        memcpy(&Devices[I].PciConfig, Config, sizeof(Devices[I].PciConfig));
        IoInitializeRemoveLock(&Devices[I].RemoveLock, 0, 0, 0);
        InsertTailList(&Bus.Children, &Devices[I].Link);
    }
    Ranges.List.Count = 1;
    Partial->Count = 2;
    Partial->PartialDescriptors[0].Type = CmResourceTypeMemory;
    Partial->PartialDescriptors[0].u.Memory.Start.QuadPart = 0x200000000LL | RANGE;
    Partial->PartialDescriptors[0].u.Memory.Length = 0x10000000;
    Partial->PartialDescriptors[1].Type = CmResourceTypeMemory;
    Partial->PartialDescriptors[1].u.Memory.Start.QuadPart = RANGE;
    Partial->PartialDescriptors[1].u.Memory.Length = 0x1000000;
    Devices[0].Resources = &Ranges.List;
}

static NTSTATUS
Query(const GUID *Type, PVOID Interface, USHORT Size)
{
    IO_STACK_LOCATION Stack = {0};

    Stack.Parameters.QueryInterface.InterfaceType = Type;
    Stack.Parameters.QueryInterface.Size = Size;
    Stack.Parameters.QueryInterface.Version = 1;
    Stack.Parameters.QueryInterface.Interface = Interface;
    return LbpQueryFunction(&Devices[0], &Stack, Reference, Reference);
}

static VOID
CheckAwake(ULONG I, const UCHAR *Before)
{
    HOST_CHECK(!memcmp(Space[I], Before, sizeof(Space[I])));
    HOST_CHECK(!Devices[I].Idle.Saved && !Devices[I].Idle.Slept && !Devices[I].Quiet && !Devices[I].Lock.OwnerThread);
    HOST_CHECK(Devices[I].RemoveLock.Common.IoCount == 1);
}

static VOID
TestQuietLink(VOID)
{
    PCI_EXPRESS_LINK_QUIESCENT_INTERFACE Link;
    UCHAR Before[FUNCTIONS][256];
    ULONG I;

    Prepare();
    memcpy(Before, Space, sizeof(Before));
    HOST_CHECK(Query(&LbpQuietLinkInterface, &Link, sizeof(Link)) == STATUS_SUCCESS);
    HOST_CHECK(Link.PciExpressExitLinkQuiescentMode(Link.Context) == STATUS_INVALID_DEVICE_STATE);

    /* The driver resets the link, and every function below it */
    HOST_CHECK(Link.PciExpressEnterLinkQuiescentMode(Link.Context) == STATUS_SUCCESS);
    HOST_CHECK(Link.PciExpressEnterLinkQuiescentMode(Link.Context) == STATUS_UNSUCCESSFUL);
    for (I = 0; I < FUNCTIONS; ++I)
    {
        HOST_CHECK(Devices[I].Quiet && Devices[I].Idle.Slept && Devices[I].RemoveLock.Common.IoCount == 2);
        Forget(I);
    }
    HOST_CHECK(Link.PciExpressExitLinkQuiescentMode(Link.Context) == STATUS_SUCCESS && !Bus.QuietOwner);
    HOST_CHECK(Saves == FUNCTIONS && Restores == FUNCTIONS);
    for (I = 0; I < FUNCTIONS; ++I)
        CheckAwake(I, Before[I]);

    /* The driver powers its function down after the reset: what is kept is from before it */
    HOST_CHECK(Link.PciExpressEnterLinkQuiescentMode(Link.Context) == STATUS_SUCCESS);
    Forget(0);
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Devices[0].Idle.Saved && !Devices[0].Idle.Slept);
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!memcmp(Space[0], Before[0], sizeof(Space[0])));
    HOST_CHECK(Link.PciExpressExitLinkQuiescentMode(Link.Context) == STATUS_SUCCESS);
    for (I = 0; I < FUNCTIONS; ++I)
        CheckAwake(I, Before[I]);

    /* A function that is being removed keeps the link busy, and the others are given back */
    Devices[2].RemoveLock.Common.Removed = TRUE;
    HOST_CHECK(!NT_SUCCESS(Link.PciExpressEnterLinkQuiescentMode(Link.Context)) && !Bus.QuietOwner);
    CheckAwake(0, Before[0]);
    CheckAwake(1, Before[1]);
    HOST_CHECK(!Devices[2].Quiet && !Devices[2].Idle.Saved);
    Devices[2].RemoveLock.Common.Removed = FALSE;

    Devices[0].Started = FALSE;
    HOST_CHECK(Link.PciExpressEnterLinkQuiescentMode(Link.Context) == STATUS_INVALID_DEVICE_STATE && !Bus.QuietOwner);
    Devices[0].Started = TRUE;

    /* The function sleeps already */
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Link.PciExpressEnterLinkQuiescentMode(Link.Context) == STATUS_INVALID_DEVICE_STATE && !Bus.QuietOwner);
    HOST_CHECK(Devices[0].Idle.Saved && !Devices[0].Quiet);
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    for (I = 0; I < FUNCTIONS; ++I)
        CheckAwake(I, Before[I]);
}

static VOID NTAPI
Complete(NTSTATUS Status, PVOID Context)
{
    HOST_CHECK(Context == &Completions && !Devices[0].Lock.OwnerThread);
    ++Completions;
    Completed = Status;
}

static VOID
TestReset(VOID)
{
    FUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters = {0};
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    UCHAR Before[256];
    NTSTATUS Status;

    Prepare();
    WORD(0, EXPRESS_REG(DeviceControl)) |= 7;
    memcpy(Before, Space[0], sizeof(Before));
    Parameters.Size = sizeof(Parameters);
    Parameters.DeviceResetCompletion = (PVOID)Complete;
    Parameters.CompletionContext = &Completions;
    HOST_CHECK(Query(&GUID_DEVICE_RESET_INTERFACE_STANDARD, &Interface, sizeof(Interface)) == STATUS_SUCCESS);
    HOST_CHECK(Interface.SupportedResetTypes == 1UL << FunctionLevelDeviceReset);
    HOST_CHECK(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters) == STATUS_SUCCESS);
    HOST_CHECK(Resets == 1 && Completions == 1 && Completed == STATUS_SUCCESS && Restores == 1);
    CheckAwake(0, Before);

    /* An access that is lost before the reset leaves the function as it was */
    Resets = 0;
    FailAt = REG(Command);
    Failures = 1;
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters);
    HOST_CHECK(!NT_SUCCESS(Status) && !Failures && !Resets && Completions == 2 && Completed == Status);
    CheckAwake(0, Before);
    FailAt = EXPRESS_REG(DeviceControl);
    Failures = 1;
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters);
    HOST_CHECK(!NT_SUCCESS(Status) && !Failures && !Resets && Completions == 3 && Completed == Status);
    CheckAwake(0, Before);

    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, NULL) == STATUS_INVALID_DEVICE_STATE && !Resets);
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    CheckAwake(0, Before);
}

static VOID
TestResetPaths(BOOLEAN Started, BOOLEAN Native, BOOLEAN Flr, BOOLEAN Power)
{
    PPCI_EXPRESS_CAPABILITY Express = (PPCI_EXPRESS_CAPABILITY)&Space[0][EXPRESS];
    FUNCTION_LEVEL_DEVICE_RESET_PARAMETERS Parameters = {0};
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    UCHAR Before[256];
    NTSTATUS Status;

    Prepare();
    Devices[0].Started = Started;
    Devices[0].NativeExpress = Native;
    if (!Native)
        ((PPCI_PM_CAPABILITY)&Space[0][PM])->PMCSR.ControlStatus.NoSoftReset = 1;
    Express->LinkCapabilities.ActiveStatePMSupport = L0sAndL1EntrySupport;
    Express->LinkCapabilities.ClockPowerManagement = 1;
    Express->LinkControl.AsUSHORT = 0x0143;
    Express->LinkStatus.AsUSHORT = 0x3011;
    Express->DeviceControl2.AsUSHORT = 6;
    Express->LinkControl2.AsUSHORT = 1;
    Express->LinkStatus2.AsUSHORT = 0x1E;
    if (!Flr)
        LONGWORD(0, EXPRESS_REG(DeviceCapabilities)) = 0;
    if (!Power)
        Space[0][REG(u.type0.CapabilitiesPtr)] = 0;
    memcpy(Before, Space[0], sizeof(Before));
    Parameters.Size = sizeof(Parameters);
    Parameters.DeviceResetCompletion = (PVOID)Complete;
    Parameters.CompletionContext = &Completions;
    HOST_CHECK(Query(&GUID_DEVICE_RESET_INTERFACE_STANDARD, &Interface, sizeof(Interface)) == STATUS_SUCCESS);
    HOST_CHECK(Interface.SupportedResetTypes == (Native && Flr ? 1UL << FunctionLevelDeviceReset : 0));
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 1, &Parameters);
    HOST_CHECK(Status == STATUS_SUCCESS && Completions == 1 && Completed == Status);
    HOST_CHECK(CommandStops == 1 && Saves == 1 && Restores == 1);
    HOST_CHECK(Resets == (Native && Flr) && PoweredDown == (Power && !(Native && Flr)));
    HOST_CHECK(Devices[0].Started == Started);
    HOST_CHECK(Express->DeviceControl2.AsUSHORT == 6);
    HOST_CHECK(Express->LinkControl2.AsUSHORT == 1);
    HOST_CHECK(Express->LinkStatus2.AsUSHORT == 0x1E);
    HOST_CHECK(Native || !NativeWrites);
    CheckAwake(0, Before);

    NativeWrites = 0;
    FailAt = !Power ? REG(Command) : Native && Flr ? EXPRESS_REG(DeviceControl) : PMCSR_OFFSET;
    Failures = 1;
    FailWrite = TRUE;
    Status = Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, &Parameters);
    HOST_CHECK(!Failures && !NT_SUCCESS(Status) && Completions == 2 && Completed == Status);
    HOST_CHECK(Native || !NativeWrites);
    HOST_CHECK(Resets == (Native && Flr) && PoweredDown == (Power && !(Native && Flr)));
    CheckAwake(0, Before);
}

static ULONG Scans;

VOID NTAPI
IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(Object == Devices[0].Self && Type == BusRelations && !Devices[0].Lock.OwnerThread);
    ++Scans;
}

/* A scan that came too early is made up for once, as soon as the bridge is back */
static VOID
TestSkippedScan(VOID)
{
    Prepare();
    Scans = 0;
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemSleeping3) == STATUS_SUCCESS);
    Devices[0].Idle.ScanSkipped = TRUE;
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemSleeping3) == STATUS_SUCCESS && !Scans);
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemWorking) == STATUS_SUCCESS && Scans == 1);
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemWorking) == STATUS_SUCCESS && Scans == 1);
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    Devices[0].Idle.ScanSkipped = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS && Scans == 2);
    HOST_CHECK(!Devices[0].Idle.ScanSkipped);
}

static VOID
TestHeldReset(VOID)
{
    DEVICE_RESET_INTERFACE_STANDARD Interface;
    UCHAR Before[256];

    Prepare();
    memcpy(Before, Space[0], sizeof(Before));
    HOST_CHECK(Query(&GUID_DEVICE_RESET_INTERFACE_STANDARD, &Interface, sizeof(Interface)) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemSleeping3) == STATUS_SUCCESS);
    HOST_CHECK(Interface.DeviceReset(Interface.Context, FunctionLevelDeviceReset, 0, NULL) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Devices[0].Idle.Slept && !Resets && !Restores);
    HOST_CHECK(LbpSetFunctionSystem(&Devices[0], PowerSystemWorking) == STATUS_SUCCESS);
    CheckAwake(0, Before);
}

static VOID
TestRom(VOID)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Range;
    UCHAR Before[256], Read[64];
    ULONG I, Register, Value;

    Prepare();
    Devices[0].Segment = 0x1234;
    Devices[0].BusNumber = 5;
    for (I = 0; I < sizeof(Rom); ++I)
        Rom[I] = (UCHAR)(I ^ I >> 8);
    LONGWORD(0, REG(u.type0.ROMBaseAddress)) = 0;
    memcpy(Before, Space[0], sizeof(Before));
    HOST_CHECK(LbpReadRom(&Devices[0], Read, 0, sizeof(Read)) == sizeof(Read) && !memcmp(Read, Rom, sizeof(Read)));
    CheckAwake(0, Before);
    HOST_CHECK(LbpReadRom(&Devices[0], Read, ROM_SIZE - 16, sizeof(Read)) == 16 && !memcmp(Read, Rom + ROM_SIZE - 16, 16));
    HOST_CHECK(!LbpReadRom(&Devices[0], Read, ROM_SIZE, sizeof(Read)));
    CheckAwake(0, Before);
    Devices[0].Resources->List[0].PartialResourceList.Count = 1;
    HOST_CHECK(!LbpReadRom(&Devices[0], Read, 0, sizeof(Read)));
    CheckAwake(0, Before);
    Devices[0].Resources->List[0].PartialResourceList.Count = 2;
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!LbpReadRom(&Devices[0], Read, 0, sizeof(Read)));
    HOST_CHECK(LbpSetFunctionPower(&Devices[0], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    CheckAwake(0, Before);

    /* What a bridge forwards to others is no place for its own ROM, and it need not lie at a multiple of the ROM's size */
    Range = &Devices[0].Resources->List[0].PartialResourceList.PartialDescriptors[0];
    Range->Type = CmResourceTypeMemory;
    Range->Flags = CM_RESOURCE_MEMORY_READ_WRITE | CM_RESOURCE_MEMORY_WINDOW_DECODE;
    Range->u.Memory.Start.QuadPart = RANGE + 0x100000;
    Range->u.Memory.Length = 0x300000;
    Devices[0].Resources->List[0].PartialResourceList.Count = 1;
    HOST_CHECK(!LbpFindRomWindow(&Devices[0], 0x200000, &Register, &Value));
}

static VOID
TestFirmwareControl(VOID)
{
    PCI_EXPRESS_LINK_QUIESCENT_INTERFACE Link;
    PCI_EXPRESS_ROOT_PORT_INTERFACE Root;
    DEVICE_RESET_INTERFACE_STANDARD Reset;

    Prepare();
    Devices[0].NativeExpress = FALSE;
    Space[0][REG(u.type0.CapabilitiesPtr)] = EXPRESS;
    HOST_CHECK(Query(&LbpRootPortInterface, &Root, sizeof(Root)) == STATUS_SUCCESS);
    HOST_CHECK(Query(&LbpQuietLinkInterface, &Link, sizeof(Link)) == STATUS_SUCCESS);
    HOST_CHECK(Query(&GUID_DEVICE_RESET_INTERFACE_STANDARD, &Reset, sizeof(Reset)) == STATUS_SUCCESS);
    HOST_CHECK(!Reset.SupportedResetTypes);
    HOST_CHECK(Reset.DeviceReset(Reset.Context, FunctionLevelDeviceReset, 0, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Resets && !Saves && !Restores);
}

static VOID
TestErrorBus(VOID)
{
    BUS_DEVICE Root = {0};
    PBUS_DEVICE Found;

    Prepare();
    LbpInitializeBusList();
    InitializeListHead(&Bus.Link);
    KeInitializeMutex(&Bus.Lock, 0);
    Bus.BusNumber = 3;
    Root.Wake.ExpressType = PciExpressRootPort;
    Root.NativeAer = Bus.NativeAer = TRUE;
    LbpListBus(&Bus, TRUE);
    HOST_CHECK(!LbpReferenceErrorBus(&Root, 3));
    Port.Bridge = &Root;
    HOST_CHECK(!LbpReferenceErrorBus(&Root, 2));
    Bus.Segment = 1;
    HOST_CHECK(!LbpReferenceErrorBus(&Root, 3));
    Bus.Segment = 0;
    Found = LbpReferenceErrorBus(&Root, 3);
    HOST_CHECK(Found == &Bus && Bus.RemoveLock.Common.IoCount == 2);
    if (Found)
        IoReleaseRemoveLock(&Found->RemoveLock, &Root);
    Bus.NativeAer = FALSE;
    HOST_CHECK(!LbpReferenceErrorBus(&Root, 3));
    HOST_CHECK(Bus.RemoveLock.Common.IoCount == 1);
    LbpListBus(&Bus, FALSE);
}

int
main(void)
{
    TestErrorBus();
    TestFirmwareControl();
    TestQuietLink();
    TestReset();
    TestResetPaths(FALSE, TRUE, TRUE, TRUE);
    TestResetPaths(TRUE, TRUE, TRUE, TRUE);
    TestResetPaths(FALSE, TRUE, FALSE, FALSE);
    TestResetPaths(FALSE, TRUE, FALSE, TRUE);
    TestResetPaths(FALSE, FALSE, TRUE, TRUE);
    TestResetPaths(TRUE, FALSE, TRUE, TRUE);
    TestHeldReset();
    TestSkippedScan();
    TestRom();
    return HOST_CHECK_DONE();
}
