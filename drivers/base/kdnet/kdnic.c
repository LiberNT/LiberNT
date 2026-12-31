/*
 * PROJECT:     LiberNT Network Kernel Debugger Transport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host side of the KDNET extensibility interface and debug device selection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "kdnet.h"
#include <drivers/kdusbshare.h>

typedef NTSTATUS
(NTAPI *PKDNET_INITIALIZE_LIBRARY)(
    _In_ PKDNET_EXTENSIBILITY_IMPORTS ImportTable,
    _In_opt_ PCHAR LoaderOptions,
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device);

UCHAR KdNicAddress[MAC_ADDRESS_SIZE];
static UCHAR KdpSuggestedAddress[MAC_ADDRESS_SIZE];
UCHAR KdNicLinkState;
DEBUG_DEVICE_DESCRIPTOR KdNicDevice;

static CHAR KdpNicPath[KDNET_PATH_SIZE];
static PHYSICAL_ADDRESS KdpNicBase;
static CHAR KdpSavedPath[KDNET_PATH_SIZE];
static PHYSICAL_ADDRESS KdpSavedBase;

static KDNET_EXTENSIBILITY_EXPORTS KdpExports;
static KDNET_EXTENSIBILITY_IMPORTS KdpImports;
static KDNET_SHARED_DATA KdpShared;
static KDNET_EXTENSIBILITY_EXPORTS KdpSavedExports;
static KDNET_SHARED_DATA KdpSavedShared;
static DEBUG_DEVICE_DESCRIPTOR KdpSavedDevice;
static UCHAR KdpSavedAddress[MAC_ADDRESS_SIZE];
static BOOLEAN KdpSavedValid;
static BOOLEAN KdpSavedLink;
static NTSTATUS KdpErrorStatus;
static PWCHAR KdpErrorString;
static PWCHAR KdpShownErrorString;
static ULONG KdpHardwareId;
static BOOLEAN KdpNicStarted;

#define KDNET_POWER_SETTLE      10000
#define KDNET_WAKE_STEP         1000
#define KDNET_WAKE_TRIES        1000
#define KDNET_BRIDGE_COUNT      8

typedef struct _KDNET_BRIDGE
{
    ULONG Bus;
    ULONG Slot;
    PCI_COMMON_HEADER Config;
} KDNET_BRIDGE, *PKDNET_BRIDGE;

/* The way to the adapter as it was while the adapter worked: a system sleep may clear all of it */
static KDNET_BRIDGE KdpBridges[KDNET_BRIDGE_COUNT];
static ULONG KdpBridgeCount;
static PCI_COMMON_HEADER KdpNicConfig;

#ifdef REMOTE_ASSISTANCE
#define KDNET_STANDBY_COUNT     8
#define KDNET_RELEASE_TRIES     200

typedef struct _KDNET_STANDBY
{
    KDNET_EXTENSIBILITY_EXPORTS Exports;
    DEBUG_DEVICE_DESCRIPTOR Device;
    ULONG Bars[PCI_TYPE0_ADDRESSES];
} KDNET_STANDBY, *PKDNET_STANDBY;

/* Everything a crashed machine needs to take these adapters from the system, which no longer runs */
static KDNET_STANDBY KdpStandby[KDNET_STANDBY_COUNT];
static ULONG KdpStandbyCount;
static ULONG KdpStandbyActive = KDNET_STANDBY_COUNT;
static ULONG KdpStandbyNext;

/* A USB adapter taken from the running system; the worker thread prepares it, the debugger's own service starts using it */
typedef enum _KDNET_CLAIM_STATE
{
    KdpClaimNone,
    KdpClaimStarting,
    KdpClaimReady,
    KdpClaimActive,
    KdpClaimLost
} KDNET_CLAIM_STATE;

static KDNET_SHARED_DATA KdpClaimShared;
static DEBUG_DEVICE_DESCRIPTOR KdpClaimDevice;
static UCHAR KdpClaimAddress[MAC_ADDRESS_SIZE];
static UCHAR KdpClaimLink;
static ULONG KdpClaimStandby;
static ULONG KdpBaseStandby;
static BOOLEAN KdpBaseStarted;
static BOOLEAN KdpBaseLost;
static volatile LONG KdpClaimState;
#endif

static PKDNET_EXTENSIBILITY_EXPORTS KdpActiveExports = &KdpExports;
static PKDNET_SHARED_DATA KdpActiveShared = &KdpShared;

static
ULONG
NTAPI
KdpGetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    return HalGetBusDataByOffset(PCIConfiguration, BusNumber, SlotNumber, Buffer, Offset, Length);
}

static
ULONG
NTAPI
KdpSetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    return HalSetBusDataByOffset(PCIConfiguration, BusNumber, SlotNumber, Buffer, Offset, Length);
}

static
PHYSICAL_ADDRESS
NTAPI
KdpGetPhysicalAddress(
    _In_ PVOID Address)
{
    return MmGetPhysicalAddress(Address);
}

static
VOID
NTAPI
KdpStall(
    ULONG Microseconds)
{
    KeStallExecutionProcessor(Microseconds);
}

static UCHAR NTAPI KdpReadRegisterUchar(_In_ PUCHAR Register) { return READ_REGISTER_UCHAR(Register); }
static USHORT NTAPI KdpReadRegisterUshort(_In_ PUSHORT Register) { return READ_REGISTER_USHORT(Register); }
static ULONG NTAPI KdpReadRegisterUlong(_In_ PULONG Register) { return READ_REGISTER_ULONG(Register); }
static VOID NTAPI KdpWriteRegisterUchar(_In_ PUCHAR Register, _In_ UCHAR Value) { WRITE_REGISTER_UCHAR(Register, Value); }
static VOID NTAPI KdpWriteRegisterUshort(_In_ PUSHORT Register, _In_ USHORT Value) { WRITE_REGISTER_USHORT(Register, Value); }
static VOID NTAPI KdpWriteRegisterUlong(_In_ PULONG Register, _In_ ULONG Value) { WRITE_REGISTER_ULONG(Register, Value); }
static UCHAR NTAPI KdpReadPortUchar(_In_ PUCHAR Port) { return READ_PORT_UCHAR(Port); }
static USHORT NTAPI KdpReadPortUshort(_In_ PUSHORT Port) { return READ_PORT_USHORT(Port); }
static ULONG NTAPI KdpReadPortUlong(_In_ PULONG Port) { return READ_PORT_ULONG(Port); }
static VOID NTAPI KdpWritePortUchar(_In_ PUCHAR Port, _In_ UCHAR Value) { WRITE_PORT_UCHAR(Port, Value); }
static VOID NTAPI KdpWritePortUshort(_In_ PUSHORT Port, _In_ USHORT Value) { WRITE_PORT_USHORT(Port, Value); }
static VOID NTAPI KdpWritePortUlong(_In_ PULONG Port, _In_ ULONG Value) { WRITE_PORT_ULONG(Port, Value); }

static
ULONG64
NTAPI
KdpReadRegisterUlong64(
    _In_ ULONG64 *Register)
{
    return READ_REGISTER_ULONG((PULONG)Register) |
           ((ULONG64)READ_REGISTER_ULONG((PULONG)Register + 1) << 32);
}

static
VOID
NTAPI
KdpWriteRegisterUlong64(
    _In_ ULONG64 *Register,
    _In_ ULONG64 Value)
{
    WRITE_REGISTER_ULONG((PULONG)Register, (ULONG)Value);
    WRITE_REGISTER_ULONG((PULONG)Register + 1, (ULONG)(Value >> 32));
}

static
VOID
NTAPI
KdpSetHiberRange(
    _In_opt_ PVOID MemoryMap,
    _In_ ULONG Flags,
    _In_ PVOID Address,
    _In_ ULONG_PTR Length,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(MemoryMap);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Tag);
}

static
VOID
NTAPI
KdpBugCheck(
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR BugCheckParameter1,
    _In_ ULONG_PTR BugCheckParameter2,
    _In_ ULONG_PTR BugCheckParameter3,
    _In_ ULONG_PTR BugCheckParameter4)
{
    KeBugCheckEx(BugCheckCode, BugCheckParameter1, BugCheckParameter2,
                 BugCheckParameter3, BugCheckParameter4);
}

static
PVOID
NTAPI
KdpMapPhysicalMemory(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ ULONG NumberPages,
    _In_ BOOLEAN FlushCurrentTLB)
{
    UNREFERENCED_PARAMETER(FlushCurrentTLB);

    return MmMapIoSpace(PhysicalAddress, (SIZE_T)NumberPages * PAGE_SIZE, MmNonCached);
}

static
VOID
NTAPI
KdpUnmapVirtualAddress(
    _In_ PVOID VirtualAddress,
    _In_ ULONG NumberPages,
    _In_ BOOLEAN FlushCurrentTLB)
{
    UNREFERENCED_PARAMETER(FlushCurrentTLB);

    MmUnmapIoSpace(VirtualAddress, (SIZE_T)NumberPages * PAGE_SIZE);
}

static
ULONG64
NTAPI
KdpReadCycleCounter(
    _Out_opt_ ULONG64 *Frequency)
{
    LARGE_INTEGER Counter, Rate;

    Counter = KeQueryPerformanceCounter(&Rate);
    if (Frequency)
        *Frequency = Rate.QuadPart;

    return Counter.QuadPart;
}

static
VOID
KdpShowExtensionPrompt(
    _In_opt_z_ PWCHAR String)
{
    CHAR Text[KDNET_PROMPT_SIZE];
    ULONG Index;

    if (String == KdpShownErrorString || !KdNetHost.ShowPrompt)
        return;

    KdpShownErrorString = String;
    if (!String)
    {
        KdNetHost.ShowPrompt(NULL);
        return;
    }

    for (Index = 0; Index < sizeof(Text) - 1 && String[Index]; Index++)
        Text[Index] = String[Index] < 0x80 ? (CHAR)String[Index] : '?';

    Text[Index] = ANSI_NULL;
    KdNetHost.ShowPrompt(Text);
}

static
VOID
__cdecl
KdpExtensionPrint(
    _In_ PCHAR Format,
    ...)
{
    va_list Arguments;

    if (KdNetReady)
        return;

    va_start(Arguments, Format);
    vDbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, Format, Arguments);
    va_end(Arguments);
    KdpShowExtensionPrompt(KdpErrorString);
}

static
VOID
KdpBuildImports(VOID)
{
    RtlZeroMemory(&KdpExports, sizeof(KdpExports));
    KdpExports.FunctionCount = KDNET_EXT_EXPORTS;

    RtlZeroMemory(&KdpImports, sizeof(KdpImports));
    KdpImports.FunctionCount = KDNET_EXT_IMPORTS;
    KdpImports.Exports = &KdpExports;
    KdpImports.GetPciDataByOffset = KdpGetPciData;
    KdpImports.SetPciDataByOffset = KdpSetPciData;
    KdpImports.GetPhysicalAddress = KdpGetPhysicalAddress;
    KdpImports.StallExecutionProcessor = KdpStall;
    KdpImports.ReadRegisterUChar = KdpReadRegisterUchar;
    KdpImports.ReadRegisterUShort = KdpReadRegisterUshort;
    KdpImports.ReadRegisterULong = KdpReadRegisterUlong;
    KdpImports.ReadRegisterULong64 = KdpReadRegisterUlong64;
    KdpImports.WriteRegisterUChar = KdpWriteRegisterUchar;
    KdpImports.WriteRegisterUShort = KdpWriteRegisterUshort;
    KdpImports.WriteRegisterULong = KdpWriteRegisterUlong;
    KdpImports.WriteRegisterULong64 = KdpWriteRegisterUlong64;
    KdpImports.ReadPortUChar = KdpReadPortUchar;
    KdpImports.ReadPortUShort = KdpReadPortUshort;
    KdpImports.ReadPortULong = KdpReadPortUlong;
    KdpImports.WritePortUChar = KdpWritePortUchar;
    KdpImports.WritePortUShort = KdpWritePortUshort;
    KdpImports.WritePortULong = KdpWritePortUlong;
    KdpImports.SetHiberRange = KdpSetHiberRange;
    KdpImports.BugCheckEx = KdpBugCheck;
    KdpImports.MapPhysicalMemory64 = KdpMapPhysicalMemory;
    KdpImports.UnmapVirtualAddress = KdpUnmapVirtualAddress;
    KdpImports.ReadCycleCounter = KdpReadCycleCounter;
    KdpImports.KdNetDbgPrintf = KdpExtensionPrint;
    KdpImports.ExecutionEnvironment = KD_ENV_KERNEL;
    KdpImports.KdNetErrorStatus = &KdpErrorStatus;
    KdpImports.KdNetErrorString = &KdpErrorString;
    KdpImports.KdNetHardwareID = &KdpHardwareId;
}

static
PKDNET_INITIALIZE_LIBRARY
KdpFindExtension(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PCWSTR FileName)
{
    UNICODE_STRING Name;
    PLIST_ENTRY Entry;
    PKLDR_DATA_TABLE_ENTRY Module;
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Names, Functions;
    PUSHORT Ordinals;
    ULONG Size, i;

    RtlInitUnicodeString(&Name, FileName);

    for (Entry = LoaderBlock->LoadOrderListHead.Flink;
         Entry != &LoaderBlock->LoadOrderListHead;
         Entry = Entry->Flink)
    {
        Module = CONTAINING_RECORD(Entry, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (!RtlEqualUnicodeString(&Module->BaseDllName, &Name, TRUE))
            continue;

        Exports = RtlImageDirectoryEntryToData(Module->DllBase, TRUE,
                                               IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
        if (!Exports)
            return NULL;

        Names = (PULONG)((PUCHAR)Module->DllBase + Exports->AddressOfNames);
        Ordinals = (PUSHORT)((PUCHAR)Module->DllBase + Exports->AddressOfNameOrdinals);
        Functions = (PULONG)((PUCHAR)Module->DllBase + Exports->AddressOfFunctions);
        for (i = 0; i < Exports->NumberOfNames; i++)
        {
            if (strcmp((PCHAR)Module->DllBase + Names[i], "KdInitializeLibrary") == 0 &&
                Ordinals[i] < Exports->NumberOfFunctions)
            {
                return (PKDNET_INITIALIZE_LIBRARY)((PUCHAR)Module->DllBase + Functions[Ordinals[i]]);
            }
        }

        return NULL;
    }

    return NULL;
}

static
VOID
KdpReleaseDevice(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device)
{
    ULONG i;

    for (i = 0; i < MAXIMUM_DEBUG_BARS; i++)
    {
        if (Device->BaseAddress[i].Valid && Device->BaseAddress[i].Type == CmResourceTypeMemory)
            MmUnmapIoSpace(Device->BaseAddress[i].TranslatedAddress, Device->BaseAddress[i].Length);

        Device->BaseAddress[i].Valid = FALSE;
    }

    if (Device->Memory.VirtualAddress)
    {
        MmFreeContiguousMemorySpecifyCache(Device->Memory.VirtualAddress, Device->Memory.Length,
                                           Device->Memory.Cached ? MmCached : MmNonCached);
        Device->Memory.VirtualAddress = NULL;
    }
}

static
VOID
KdpPowerDevice(
    _In_ ULONG Bus,
    _In_ ULONG Slot,
    _In_ PPCI_COMMON_HEADER Config)
{
    PCI_PM_CAPABILITY Power;
    UCHAR Offset;
    ULONG Count;

    if (!(Config->Status & PCI_STATUS_CAPABILITIES_LIST))
        return;

    Offset = Config->u.type0.CapabilitiesPtr & ~3;
    for (Count = 0; Offset >= PCI_COMMON_HDR_LENGTH && Count < 48; Count++)
    {
        if (KdpGetPciData(Bus, Slot, &Power, Offset, sizeof(Power)) < sizeof(Power))
            return;

        if (Power.Header.CapabilityID == PCI_CAPABILITY_ID_POWER_MANAGEMENT)
        {
            if (Power.PMCSR.ControlStatus.PowerState == 0)
                return;

            Power.PMCSR.ControlStatus.PowerState = 0;
            KdpSetPciData(Bus, Slot, &Power.PMCSR.AsUSHORT,
                          Offset + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR), sizeof(USHORT));
            KdpStall(KDNET_POWER_SETTLE);
            return;
        }

        Offset = Power.Header.Next & ~3;
    }
}

/* The bridges between the processor and a bus, the one next to the processor first */
static
ULONG
KdpFindUpstreamBridges(
    _In_ ULONG TargetBus,
    _Out_writes_to_(KDNET_BRIDGE_COUNT, return) PKDNET_BRIDGE Bridges)
{
    PCI_COMMON_HEADER Config;
    PCI_SLOT_NUMBER Slot;
    ULONG Bus, Device, Function, Length, Count = 0;

    for (Bus = 0; Bus < TargetBus; Bus++)
    {
        for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
        {
            for (Function = 0; Function < PCI_MAX_FUNCTION; Function++)
            {
                Slot.u.AsULONG = 0;
                Slot.u.bits.DeviceNumber = Device;
                Slot.u.bits.FunctionNumber = Function;
                Length = KdpGetPciData(Bus, Slot.u.AsULONG, &Config, 0, PCI_COMMON_HDR_LENGTH);
                if (Length < PCI_COMMON_HDR_LENGTH || Config.VendorID == PCI_INVALID_VENDORID ||
                    Config.VendorID == 0)
                {
                    if (!Function)
                        break;

                    continue;
                }

                if (PCI_CONFIGURATION_TYPE(&Config) == PCI_BRIDGE_TYPE && Count < KDNET_BRIDGE_COUNT &&
                    Config.u.type1.SecondaryBus <= TargetBus && TargetBus <= Config.u.type1.SubordinateBus)
                {
                    Bridges[Count].Bus = Bus;
                    Bridges[Count].Slot = Slot.u.AsULONG;
                    Bridges[Count++].Config = Config;
                }

                if (!Function && !PCI_MULTIFUNCTION_DEVICE(&Config))
                    break;
            }
        }
    }

    return Count;
}

/* A bridge forwards its secondary side's memory requests upstream only with Bus Master set; firmware may leave it clear */
static
VOID
KdpEnableUpstreamBridges(
    _In_ ULONG TargetBus)
{
    KDNET_BRIDGE Bridges[KDNET_BRIDGE_COUNT];
    ULONG Count, i;
    USHORT Command;

    Count = KdpFindUpstreamBridges(TargetBus, Bridges);
    for (i = 0; i < Count; i++)
    {
        if (Bridges[i].Config.Command & PCI_ENABLE_BUS_MASTER)
            continue;

        Command = Bridges[i].Config.Command | PCI_ENABLE_BUS_MASTER;
        KdpSetPciData(Bridges[i].Bus, Bridges[i].Slot, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command),
                      sizeof(Command));
    }
}

static
VOID
KdpMapDevice(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _In_ PPCI_COMMON_HEADER Config)
{
    PHYSICAL_ADDRESS BusAddress, Translated;
    ULONG AddressSpace, Bar, Probe, High, i;
    ULONG64 Base, Length;
    USHORT Command, Disabled;
    BOOLEAN Wide;

    Command = Config->Command;
    Disabled = Command & ~(PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE);
    KdpSetPciData(Device->Bus, Device->Slot, &Disabled, FIELD_OFFSET(PCI_COMMON_HEADER, Command), sizeof(Disabled));

    for (i = 0; i < PCI_TYPE0_ADDRESSES; i++)
    {
        Bar = Config->u.type0.BaseAddresses[i];
        Probe = 0xFFFFFFFF;
        KdpSetPciData(Device->Bus, Device->Slot, &Probe,
                      FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses[i]), sizeof(Probe));
        KdpGetPciData(Device->Bus, Device->Slot, &Probe,
                      FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses[i]), sizeof(Probe));
        KdpSetPciData(Device->Bus, Device->Slot, &Bar,
                      FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses[i]), sizeof(Bar));
        if (!Probe || Probe == 0xFFFFFFFF)
            continue;

        if (Bar & PCI_ADDRESS_IO_SPACE)
        {
            Base = Bar & PCI_ADDRESS_IO_ADDRESS_MASK;
            Length = (~(ULONG64)(Probe & PCI_ADDRESS_IO_ADDRESS_MASK) + 1) & 0xFFFF;
            AddressSpace = 1;
            Wide = FALSE;
        }
        else
        {
            Wide = (Bar & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT && i + 1 < PCI_TYPE0_ADDRESSES;
            Base = Bar & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
            Length = (~(ULONG64)(Probe & PCI_ADDRESS_MEMORY_ADDRESS_MASK) + 1) & 0xFFFFFFFF;
            if (Wide)
            {
                High = Config->u.type0.BaseAddresses[i + 1];
                Base |= (ULONG64)High << 32;
            }

            AddressSpace = 0;
        }

        if (Base && Length)
        {
            BusAddress.QuadPart = Base;
            if (HalTranslateBusAddress(PCIBus, Device->Bus, BusAddress, &AddressSpace, &Translated))
            {
                Device->BaseAddress[i].Length = (ULONG)Length;
                if (AddressSpace)
                {
                    Device->BaseAddress[i].Type = CmResourceTypePort;
                    Device->BaseAddress[i].TranslatedAddress = (PUCHAR)(ULONG_PTR)Translated.QuadPart;
                    Device->BaseAddress[i].Valid = TRUE;
                }
                else
                {
                    Device->BaseAddress[i].Type = CmResourceTypeMemory;
                    Device->BaseAddress[i].TranslatedAddress = MmMapIoSpace(Translated, (SIZE_T)Length, MmNonCached);
                    Device->BaseAddress[i].Valid = Device->BaseAddress[i].TranslatedAddress != NULL;
                }
            }
        }

        if (Wide)
            i++;
    }

    KdpEnableUpstreamBridges(Device->Bus);
    Command |= PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    KdpSetPciData(Device->Bus, Device->Slot, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command), sizeof(Command));
}

static
NTSTATUS
KdpPrepareDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PCWSTR ModuleName)
{
    PKDNET_INITIALIZE_LIBRARY InitializeLibrary;
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    NTSTATUS Status;

    InitializeLibrary = KdpFindExtension(LoaderBlock, ModuleName);
    if (!InitializeLibrary)
        return STATUS_NOT_SUPPORTED;

    KdNicDevice.Memory.Cached = TRUE;
    KdpBuildImports();
    Status = InitializeLibrary(&KdpImports, LoaderBlock->LoadOptions, &KdNicDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!KdpExports.KdInitializeController || !KdpExports.KdGetRxPacket ||
        !KdpExports.KdReleaseRxPacket || !KdpExports.KdGetTxPacket ||
        !KdpExports.KdSendTxPacket || !KdpExports.KdGetPacketAddress ||
        !KdNicDevice.Memory.Length || KdNicDevice.Memory.Length > MAX_HARDWARE_CONTEXT_SIZE)
    {
        return STATUS_NOT_SUPPORTED;
    }

    Lowest.QuadPart = 0;
    Boundary.QuadPart = 0;
    Highest.QuadPart = KdNicDevice.Memory.MaxEnd.QuadPart ? KdNicDevice.Memory.MaxEnd.QuadPart : 0xFFFFFFFF;
    KdNicDevice.Memory.VirtualAddress =
        MmAllocateContiguousMemorySpecifyCache(KdNicDevice.Memory.Length, Lowest, Highest, Boundary,
                                               KdNicDevice.Memory.Cached ? MmCached : MmNonCached);
    if (!KdNicDevice.Memory.VirtualAddress)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(KdNicDevice.Memory.VirtualAddress, KdNicDevice.Memory.Length);
    KdNicDevice.Memory.Start = MmGetPhysicalAddress(KdNicDevice.Memory.VirtualAddress);
    KdNicDevice.Memory.MaxEnd = Highest;
    KdNicDevice.Memory.Aligned = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
KdpChooseAddress(VOID)
{
    if (!(KdpSuggestedAddress[0] & 2))
    {
        KdCryptoRandom(KdpSuggestedAddress, sizeof(KdpSuggestedAddress));
        KdpSuggestedAddress[0] = (KdpSuggestedAddress[0] & 0xFC) | 2;
    }

    RtlCopyMemory(KdNicAddress, KdpSuggestedAddress, sizeof(KdNicAddress));
}

static
NTSTATUS
KdpStartHardware(VOID)
{
    NTSTATUS Status;

    KdNicDevice.Flags = DBG_DEVICE_FLAG_BARS_MAPPED | DBG_DEVICE_FLAG_SCRATCH_ALLOCATED;
    if (!KdNicDevice.Memory.Cached)
        KdNicDevice.Flags |= DBG_DEVICE_FLAG_UNCACHED_MEMORY;

    KdNicDevice.Configured = TRUE;

    RtlZeroMemory(&KdpShared, sizeof(KdpShared));
    KdpShared.Hardware = KdNicDevice.Memory.VirtualAddress;
    KdpShared.Device = &KdNicDevice;
    KdpChooseAddress();
    KdpShared.TargetMacAddress = KdNicAddress;
    KdpShared.LinkState = &KdNicLinkState;

    Status = KdpExports.KdInitializeController(&KdpShared);
    KdpShowExtensionPrompt(NT_SUCCESS(Status) ? KdpErrorString : NULL);
    KdNicDevice.Initialized = NT_SUCCESS(Status);
    return Status;
}

static
NTSTATUS
KdpStartController(VOID)
{
    NTSTATUS Status;

    Status = KdpStartHardware();
    if (!NT_SUCCESS(Status))
        KdpReleaseDevice(&KdNicDevice);

    return Status;
}

static
BOOLEAN
KdpIsUsbController(
    _In_ PPCI_COMMON_HEADER Config)
{
    return Config->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR && Config->SubClass == PCI_SUBCLASS_SB_USB &&
           Config->ProgIf == KDNET_PCI_PROGIF_XHCI;
}

static
BOOLEAN
KdpIsPhone(VOID)
{
    PKD_USB_SHARE Share = KdNicDevice.OemData;

    return Share && KdNicDevice.OemDataLength >= sizeof(*Share) &&
           Share->Signature == KD_USB_SHARE_SIGNATURE && Share->Phone;
}

static
NTSTATUS
KdpPreparePciDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _In_ PPCI_COMMON_HEADER Config)
{
    WCHAR Name[KDNET_MODULE_NAME_SIZE];
    NTSTATUS Status;

    RtlZeroMemory(&KdNicDevice, sizeof(KdNicDevice));
    KdNicDevice.Bus = Bus;
    KdNicDevice.Slot = Slot.u.AsULONG;
    KdNicDevice.VendorID = Config->VendorID;
    KdNicDevice.DeviceID = Config->DeviceID;
    KdNicDevice.BaseClass = Config->BaseClass;
    KdNicDevice.SubClass = Config->SubClass;
    KdNicDevice.ProgIf = Config->ProgIf;
    KdNicDevice.NameSpace = KdNameSpacePCI;

    if (KdpIsUsbController(Config))
        _snwprintf(Name, RTL_NUMBER_OF(Name), L"kd_usbnet.dll");
    else
        _snwprintf(Name, RTL_NUMBER_OF(Name), L"kd_%02x_%04x.dll", Config->BaseClass, Config->VendorID);

    Name[RTL_NUMBER_OF(Name) - 1] = UNICODE_NULL;
    Status = KdpPrepareDevice(LoaderBlock, Name);
    if (!NT_SUCCESS(Status))
        return Status;

    KdpMapDevice(&KdNicDevice, Config);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KdpStartDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _In_ PPCI_COMMON_HEADER Config)
{
    NTSTATUS Status;

    Status = KdpPreparePciDevice(LoaderBlock, Bus, Slot, Config);
    return NT_SUCCESS(Status) ? KdpStartController() : Status;
}

static
VOID
KdpStopDevice(VOID)
{
    if (KdpExports.KdShutdownController)
        KdpExports.KdShutdownController(KdpShared.Hardware);

    KdpReleaseDevice(&KdNicDevice);
}

static
VOID
KdpSaveDevice(VOID)
{
    KdpSavedExports = KdpExports;
    KdpSavedShared = KdpShared;
    KdpSavedDevice = KdNicDevice;
    RtlCopyMemory(KdpSavedAddress, KdNicAddress, sizeof(KdpSavedAddress));
    RtlZeroMemory(KdpSavedPath, sizeof(KdpSavedPath));
    KdpSavedBase.QuadPart = 0;
    KdpSavedValid = TRUE;
}

static
VOID
KdpRestoreDevice(VOID)
{
    KdpExports = KdpSavedExports;
    KdpShared = KdpSavedShared;
    KdNicDevice = KdpSavedDevice;
    KdpShared.Device = &KdNicDevice;
    RtlCopyMemory(KdNicAddress, KdpSavedAddress, sizeof(KdNicAddress));
    RtlCopyMemory(KdpNicPath, KdpSavedPath, sizeof(KdpNicPath));
    KdpNicBase = KdpSavedBase;
    KdpSavedValid = FALSE;
}

static
VOID
KdpDropSavedDevice(VOID)
{
    KDNET_EXTENSIBILITY_EXPORTS Exports = KdpExports;
    KDNET_SHARED_DATA Shared = KdpShared;
    DEBUG_DEVICE_DESCRIPTOR Descriptor = KdNicDevice;
    UCHAR Address[MAC_ADDRESS_SIZE];

    if (!KdpSavedValid)
        return;

    RtlCopyMemory(Address, KdNicAddress, sizeof(Address));
    KdpRestoreDevice();
    KdpStopDevice();
    KdpExports = Exports;
    KdpShared = Shared;
    KdNicDevice = Descriptor;
    KdpShared.Device = &KdNicDevice;
    RtlCopyMemory(KdNicAddress, Address, sizeof(KdNicAddress));
    KdNicLinkState = 1;
}

static
NTSTATUS
KdpStartPlatformController(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKDNET_PLATFORM_DEVICE Platform,
    _In_ BOOLEAN Usb)
{
    PUCHAR Registers;
    NTSTATUS Status;

    RtlZeroMemory(&KdNicDevice, sizeof(KdNicDevice));
    KdNicDevice.Bus = MAXULONG;
    KdNicDevice.Slot = MAXULONG;
    KdNicDevice.VendorID = PCI_INVALID_VENDORID;
    KdNicDevice.DeviceID = 0xFFFF;
    if (Usb)
    {
        KdNicDevice.BaseClass = PCI_CLASS_SERIAL_BUS_CTLR;
        KdNicDevice.SubClass = PCI_SUBCLASS_SB_USB;
        KdNicDevice.ProgIf = KDNET_PCI_PROGIF_XHCI;
    }
    else
    {
        KdNicDevice.BaseClass = PCI_CLASS_NETWORK_CTLR;
    }
    KdNicDevice.NameSpace = Platform->NameSpace;
    KdNicDevice.PortType = Platform->PortType;
    KdNicDevice.PortSubtype = Platform->PortSubtype;
    KdNicDevice.OemData = Platform->OemData;
    KdNicDevice.OemDataLength = Platform->OemDataLength;
    Status = KdpPrepareDevice(LoaderBlock, Platform->ModuleName);
    if (!NT_SUCCESS(Status))
        return Status;

    Registers = MmMapIoSpace(Platform->Base, Platform->Length, MmNonCached);
    if (!Registers)
    {
        KdpReleaseDevice(&KdNicDevice);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    KdNicDevice.BaseAddress[0].Type = CmResourceTypeMemory;
    KdNicDevice.BaseAddress[0].Valid = TRUE;
    KdNicDevice.BaseAddress[0].TranslatedAddress = Registers;
    KdNicDevice.BaseAddress[0].Length = Platform->Length;
    return KdpStartController();
}

static
VOID
KdpSavePlatformDevice(
    _In_ PKDNET_PLATFORM_DEVICE Platform)
{
    KdpSaveDevice();
    RtlCopyMemory(KdpSavedPath, Platform->Path, sizeof(KdpSavedPath));
    KdpSavedBase = Platform->Base;
}

static
BOOLEAN
KdpUsePlatformDevice(
    _In_ PKDNET_PLATFORM_DEVICE Platform)
{
    KdpDropSavedDevice();
    RtlCopyMemory(KdpNicPath, Platform->Path, sizeof(KdpNicPath));
    KdpNicBase = Platform->Base;
    return TRUE;
}

static
BOOLEAN
KdpStartPlatformDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKDNET_PLATFORM_DEVICE Platform)
{
    if (!NT_SUCCESS(KdpStartPlatformController(LoaderBlock, Platform, FALSE)))
        return FALSE;

    if (KdNicLinkState)
        return KdpUsePlatformDevice(Platform);

    if (KdpSavedValid)
    {
        KdpStopDevice();
        return FALSE;
    }

    KdpSavePlatformDevice(Platform);
    return FALSE;
}

static
BOOLEAN
KdpStartPlatformUsbDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ PKDNET_PLATFORM_DEVICE Platform)
{
    if (!KdpFindExtension(LoaderBlock, Platform->ModuleName))
        return FALSE;

    if (!NT_SUCCESS(KdpStartPlatformController(LoaderBlock, Platform, TRUE)))
        return FALSE;

    if (KdNicLinkState && KdpIsPhone())
        return KdpUsePlatformDevice(Platform);

    if (!KdpSavedValid)
    {
        KdpSavedLink = KdNicLinkState != 0;
        KdpSavePlatformDevice(Platform);
    }
    else if (KdNicLinkState && !KdpSavedLink)
    {
        KdpDropSavedDevice();
        KdpSavedLink = TRUE;
        KdpSavePlatformDevice(Platform);
    }
    else
    {
        KdpStopDevice();
    }

    return FALSE;
}

static
VOID
KdpPublishUsbShare(
    _In_ PKD_USB_SHARE Share)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(KD_USB_SHARE_KEY_PATH);
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(KD_USB_SHARE_VALUE);
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Key;

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&Key, KEY_SET_VALUE, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL)))
        return;

    ZwSetValueKey(Key, &ValueName, 0, REG_BINARY, Share, sizeof(*Share));
    ZwClose(Key);
}

static
VOID
KdpReserveDevice(VOID)
{
    UNICODE_STRING Services = RTL_CONSTANT_STRING(
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Services");
    PCWSTR Names[3] = { L"FDT", L"Debug", L"0" };
    UNICODE_STRING Name;
    WCHAR Path[RTL_NUMBER_OF(KdpNicPath)];
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Parent, Key;
    NTSTATUS Status;
    ULONG Value, i;
    PKD_USB_SHARE Share = KdNicDevice.OemData;

    if (Share && KdNicDevice.OemDataLength == sizeof(*Share) && Share->Signature == KD_USB_SHARE_SIGNATURE)
    {
        KdpPublishUsbShare(Share);
        return;
    }

    if (KdNicDevice.NameSpace == KdNameSpacePCI)
        Names[0] = L"PCI";
    else if (KdNicDevice.NameSpace == KdNameSpaceACPI && KdpNicPath[0])
        Names[0] = L"ACPI";
    else if (KdNicDevice.NameSpace != KdNameSpaceNone || !KdpNicBase.QuadPart)
        return;

    InitializeObjectAttributes(&ObjectAttributes, &Services,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Parent, KEY_ALL_ACCESS, &ObjectAttributes)))
        return;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        RtlInitUnicodeString(&Name, Names[i]);
        InitializeObjectAttributes(&ObjectAttributes, &Name,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
        Status = ZwCreateKey(&Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
        ZwClose(Parent);
        if (!NT_SUCCESS(Status))
            return;

        Parent = Key;
    }

    if (KdNicDevice.NameSpace == KdNameSpacePCI)
    {
        Value = KdNicDevice.Bus;
        RtlInitUnicodeString(&Name, L"Bus");
        ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Value, sizeof(Value));
        Value = KdNicDevice.Slot;
        RtlInitUnicodeString(&Name, L"Slot");
        ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Value, sizeof(Value));
    }
    else if (KdNicDevice.NameSpace == KdNameSpaceACPI)
    {
        for (Value = 0; KdpNicPath[Value]; Value++)
            Path[Value] = (UCHAR)KdpNicPath[Value];

        Path[Value] = UNICODE_NULL;
        RtlInitUnicodeString(&Name, L"Path");
        ZwSetValueKey(Key, &Name, 0, REG_SZ, Path, (Value + 1) * sizeof(WCHAR));
    }
    else
    {
        Value = KdpNicBase.LowPart;
        RtlInitUnicodeString(&Name, L"BaseLow");
        ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Value, sizeof(Value));
        Value = KdpNicBase.HighPart;
        RtlInitUnicodeString(&Name, L"BaseHigh");
        ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Value, sizeof(Value));
    }

    ZwClose(Key);
}

static
BOOLEAN
KdpScanPci(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _In_ BOOLEAN Usb,
    _Inout_ PNTSTATUS Status)
{
    PCI_COMMON_HEADER Config;
    PCI_SLOT_NUMBER Slot;
    NTSTATUS Result;
    ULONG Bus, Device, Function, Length;

    for (Bus = 0; Bus < PCI_MAX_BRIDGE_NUMBER + 1; Bus++)
    {
        for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
        {
            for (Function = 0; Function < PCI_MAX_FUNCTION; Function++)
            {
                Slot.u.AsULONG = 0;
                Slot.u.bits.DeviceNumber = Device;
                Slot.u.bits.FunctionNumber = Function;
                Length = KdpGetPciData(Bus, Slot.u.AsULONG, &Config, 0, PCI_COMMON_HDR_LENGTH);
                if (!Length)
                    goto NextBus;

                if (Length < PCI_COMMON_HDR_LENGTH || Config.VendorID == PCI_INVALID_VENDORID ||
                    Config.VendorID == 0)
                {
                    if (!Function)
                        break;

                    continue;
                }

                if (PCI_CONFIGURATION_TYPE(&Config) == PCI_DEVICE_TYPE &&
                    (Usb ? KdpIsUsbController(&Config) : Config.BaseClass == PCI_CLASS_NETWORK_CTLR) &&
                    (!KdNetOptions.HaveLocation ||
                     (KdNetOptions.Bus == Bus && KdNetOptions.Device == Device &&
                      KdNetOptions.Function == Function)))
                {
                    Result = KdpStartDevice(LoaderBlock, Bus, Slot, &Config);
                    if (NT_SUCCESS(Result) && KdNicLinkState && (!Usb || KdpIsPhone()))
                    {
                        KdpDropSavedDevice();
                        KdpNicStarted = TRUE;
                        KdpReserveDevice();
                        return TRUE;
                    }

                    if (NT_SUCCESS(Result))
                    {
                        if (!KdpSavedValid)
                        {
                            KdpSavedLink = KdNicLinkState != 0;
                            KdpSaveDevice();
                        }
                        else if (KdNicLinkState && !KdpSavedLink)
                        {
                            KdpDropSavedDevice();
                            KdpSavedLink = TRUE;
                            KdpSaveDevice();
                        }
                        else
                        {
                            KdpStopDevice();
                        }
                    }
                    else
                    {
                        *Status = Result;
                    }
                }

                if (!Function && !PCI_MULTIFUNCTION_DEVICE(&Config))
                    break;
            }
        }
NextBus:
        NOTHING;
    }

    return FALSE;
}

#ifdef REMOTE_ASSISTANCE
static
VOID
KdpAddStandby(
    _In_ PPCI_COMMON_HEADER Config)
{
    PKDNET_STANDBY Standby = &KdpStandby[KdpStandbyCount++];
    ULONG i;

    Standby->Exports = KdpExports;
    Standby->Device = KdNicDevice;
    for (i = 0; i < PCI_TYPE0_ADDRESSES; i++)
        Standby->Bars[i] = Config->u.type0.BaseAddresses[i];
}

/* Maps the other adapters and allocates their memory now: a crashed machine can do neither */
static
VOID
KdpPrepareStandby(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    KDNET_EXTENSIBILITY_EXPORTS Exports = KdpExports;
    DEBUG_DEVICE_DESCRIPTOR Active = KdNicDevice;
    PCI_COMMON_HEADER Config;
    PCI_SLOT_NUMBER Slot;
    ULONG Bus, Device, Function;
    USHORT Command;

    /* TODO: adapters the firmware tables describe outside PCI */
    for (Bus = 0; Bus < PCI_MAX_BRIDGE_NUMBER + 1; Bus++)
    {
        for (Device = 0; Device < PCI_MAX_DEVICES; Device++)
        {
            for (Function = 0; Function < PCI_MAX_FUNCTION && KdpStandbyCount < KDNET_STANDBY_COUNT; Function++)
            {
                Slot.u.AsULONG = 0;
                Slot.u.bits.DeviceNumber = Device;
                Slot.u.bits.FunctionNumber = Function;
                if (KdpGetPciData(Bus, Slot.u.AsULONG, &Config, 0, PCI_COMMON_HDR_LENGTH) < PCI_COMMON_HDR_LENGTH ||
                    Config.VendorID == PCI_INVALID_VENDORID || Config.VendorID == 0)
                {
                    if (!Function)
                        break;

                    continue;
                }

                if (PCI_CONFIGURATION_TYPE(&Config) == PCI_DEVICE_TYPE &&
                    (KdpIsUsbController(&Config) || Config.BaseClass == PCI_CLASS_NETWORK_CTLR))
                {
                    if (KdpNicStarted && Active.NameSpace == KdNameSpacePCI && Active.Bus == Bus &&
                        Active.Slot == Slot.u.AsULONG)
                    {
                        KdpExports = Exports;
                        KdNicDevice = Active;
                        KdpStandbyActive = KdpStandbyCount;
                        KdpAddStandby(&Config);
                    }
                    else if (NT_SUCCESS(KdpPreparePciDevice(LoaderBlock, Bus, Slot, &Config)))
                    {
                        KdpAddStandby(&Config);
                        Command = Config.Command;
                        KdpSetPciData(Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command),
                                      sizeof(Command));
                    }
                }

                if (!Function && !PCI_MULTIFUNCTION_DEVICE(&Config))
                    break;
            }
        }
    }

    KdpExports = Exports;
    KdNicDevice = Active;
}

static
BOOLEAN
KdpTakeStandby(
    _In_ PKDNET_STANDBY Standby)
{
    PDEBUG_DEVICE_DESCRIPTOR Device = &Standby->Device;
    PCI_COMMON_HEADER Config;
    USHORT Command;

    /* The mapping made at boot is good only while the registers are where they were */
    if (KdpGetPciData(Device->Bus, Device->Slot, &Config, 0, PCI_COMMON_HDR_LENGTH) < PCI_COMMON_HDR_LENGTH ||
        Config.VendorID != Device->VendorID || Config.DeviceID != Device->DeviceID ||
        RtlCompareMemory(Config.u.type0.BaseAddresses, Standby->Bars, sizeof(Standby->Bars)) != sizeof(Standby->Bars))
    {
        return FALSE;
    }

    KdpPowerDevice(Device->Bus, Device->Slot, &Config);
    KdpSetPciData(Device->Bus, Device->Slot, Standby->Bars,
                  FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses), sizeof(Standby->Bars));
    Command = Config.Command | PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    KdpSetPciData(Device->Bus, Device->Slot, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command), sizeof(Command));

    KdpExports = Standby->Exports;
    KdNicDevice = *Device;
    if (!NT_SUCCESS(KdpStartHardware()))
        return FALSE;

    KdpNicStarted = TRUE;
    return TRUE;
}

/* Only a crashed machine may call this: it takes the next adapter from whoever was using it */
BOOLEAN
KdNicTakeNext(VOID)
{
    ULONG Index;

    if (!KdpStandbyCount)
        return FALSE;

    if (KdpNicStarted && KdpStandbyActive == KDNET_STANDBY_COUNT)
        return FALSE;

    if (KdpNicStarted)
    {
        ASSERT(KdpStandbyActive < KdpStandbyCount);
        KdpNicStarted = FALSE;
        KdNicLinkState = 0;
        if (KdpActiveExports->KdShutdownController)
            KdpActiveExports->KdShutdownController(KdpActiveShared->Hardware);
    }

    KdpActiveExports = &KdpExports;
    KdpActiveShared = &KdpShared;
    KdpClaimState = KdpClaimNone;

    Index = KdpStandbyNext++ % KdpStandbyCount;
    if (Index == KdpStandbyActive && KdpStandbyCount > 1)
        Index = KdpStandbyNext++ % KdpStandbyCount;

    KdpStandbyActive = Index;
    if (!KdpTakeStandby(&KdpStandby[Index]))
        KdNicLinkState = 0;

    return KdpNicStarted;
}

static
ULONG
KdpFindUsbStandby(
    _In_ ULONG64 Registers)
{
    PDEBUG_DEVICE_DESCRIPTOR Device;
    ULONG i;

    for (i = 0; i < KdpStandbyCount; i++)
    {
        Device = &KdpStandby[i].Device;
        if (Device->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR && KdpStandby[i].Exports.KdDeviceControl &&
            MmGetPhysicalAddress(Device->BaseAddress[0].TranslatedAddress).QuadPart == (LONGLONG)Registers)
        {
            return i;
        }
    }

    return KDNET_STANDBY_COUNT;
}

static
BOOLEAN
KdpStartClaim(
    _Inout_ PKD_USB_OFFER Offer)
{
    KD_USB_ADOPT Adopt;
    ULONG Index;

    Index = KdpFindUsbStandby(Offer->Registers);
    if (Index == KDNET_STANDBY_COUNT || !KdNetWantsAdapter() ||
        InterlockedCompareExchange(&KdpClaimState, KdpClaimStarting, KdpClaimNone) != KdpClaimNone)
    {
        return FALSE;
    }

    /* A started adapter of this controller is one whose device is still there */
    if (KdpBaseStarted && Index == KdpBaseStandby)
    {
        InterlockedExchange(&KdpClaimState, KdpClaimNone);
        return FALSE;
    }

    KdpClaimStandby = Index;
    KdpClaimDevice = KdpStandby[Index].Device;
    RtlZeroMemory(&KdpClaimShared, sizeof(KdpClaimShared));
    KdpClaimShared.Hardware = KdpClaimDevice.Memory.VirtualAddress;
    KdpClaimShared.Device = &KdpClaimDevice;
    KdpClaimShared.TargetMacAddress = KdpClaimAddress;
    KdpClaimShared.LinkState = &KdpClaimLink;
    KdpClaimLink = 0;
    Adopt.KdNet = &KdpClaimShared;
    Adopt.Offer = Offer;
    if (!NT_SUCCESS(KdpStandby[Index].Exports.KdDeviceControl(KdpClaimShared.Hardware, KD_USB_ADOPT_PORT,
                                                              &Adopt, sizeof(Adopt), NULL, 0)))
    {
        InterlockedExchange(&KdpClaimState, KdpClaimNone);
        return FALSE;
    }

    InterlockedExchange(&KdpClaimState, KdpClaimReady);
    return TRUE;
}

static
BOOLEAN
KdpEndClaim(
    _In_ PKD_USB_OFFER Offer)
{
    LARGE_INTEGER Interval;
    ULONG Index, i;
    LONG State;

    Index = KdpFindUsbStandby(Offer->Registers);
    for (;;)
    {
        State = ReadAcquire(&KdpClaimState);
        if (State == KdpClaimReady || State == KdpClaimActive)
        {
            if (Index != KdpClaimStandby)
                return FALSE;
        }
        else if (State != KdpClaimNone || !KdpBaseStarted || Index != KdpBaseStandby)
        {
            return FALSE;
        }

        /* The debugger's service may have started using the adapter in between */
        KdpBaseLost = State == KdpClaimNone;
        if (InterlockedCompareExchange(&KdpClaimState, KdpClaimLost, State) == State)
            break;
    }

    /* The debugger's service runs from the clock; until it lets go, the controller must keep the device's memory */
    Interval.QuadPart = -10 * 10000LL;
    for (i = 0; i < KDNET_RELEASE_TRIES; i++)
    {
        if (ReadAcquire(&KdpClaimState) == KdpClaimNone)
            return TRUE;

        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }

    return FALSE;
}

static
VOID
NTAPI
KdpUsbOfferCallback(
    _In_opt_ PVOID CallbackContext,
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2)
{
    PKD_USB_OFFER Offer = Argument1;

    UNREFERENCED_PARAMETER(CallbackContext);
    UNREFERENCED_PARAMETER(Argument2);

    if (!Offer || Offer->Signature != KD_USB_OFFER_SIGNATURE || Offer->Size != sizeof(*Offer))
        return;

    switch (Offer->Request)
    {
        case KdUsbAskWanted:
            Offer->Accepted = KdNetWantsAdapter() && ReadAcquire(&KdpClaimState) == KdpClaimNone &&
                              KdpFindUsbStandby(Offer->Registers) != KDNET_STANDBY_COUNT;
            break;

        case KdUsbOfferPort:
            Offer->Accepted = KdpStartClaim(Offer);
            break;

        case KdUsbPortLost:
            Offer->Accepted = KdpEndClaim(Offer);
            break;
    }
}

/* Runs with the debugger port held. Returns TRUE when the network is no longer the one the address came from */
BOOLEAN
KdNicService(VOID)
{
    LONG State = ReadAcquire(&KdpClaimState);

    if (State == KdpClaimReady &&
        InterlockedCompareExchange(&KdpClaimState, KdpClaimActive, KdpClaimReady) == KdpClaimReady)
    {
        KdpClaimShared.LinkState = &KdNicLinkState;
        KdpActiveExports = &KdpStandby[KdpClaimStandby].Exports;
        KdpActiveShared = &KdpClaimShared;
        KdpStandbyActive = KdpClaimStandby;
        KdNicLinkState = KdpClaimLink;
        KdpNicStarted = TRUE;
        return TRUE;
    }

    if (State != KdpClaimLost)
        return FALSE;

    /* The claimed adapter goes back to the one from boot; without a claim it is the one from boot that is gone */
    if (KdpBaseLost)
        KdpBaseStarted = FALSE;

    KdpActiveExports = &KdpExports;
    KdpActiveShared = &KdpShared;
    KdpStandbyActive = KdpBaseStandby;
    KdpNicStarted = KdpBaseStarted;
    KdNicLinkState = 0;
    WriteRelease(&KdpClaimState, KdpClaimNone);
    return TRUE;
}

/* A phone or a USB network card may come while the system runs */
BOOLEAN
KdNicMayAppear(VOID)
{
    ULONG i;

    if (KdNetOptions.Broadcast)
        return FALSE;

    for (i = 0; i < KdpStandbyCount; i++)
    {
        if (KdpStandby[i].Device.BaseClass == PCI_CLASS_SERIAL_BUS_CTLR)
            return TRUE;
    }

    return FALSE;
}

static
VOID
KdpListenForAdapters(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(KD_USB_OFFER_CALLBACK);
    OBJECT_ATTRIBUTES ObjectAttributes;
    PCALLBACK_OBJECT Callback;

    InitializeObjectAttributes(&ObjectAttributes, &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_PERMANENT | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ExCreateCallback(&Callback, &ObjectAttributes, TRUE, FALSE)))
        ExRegisterCallback(Callback, KdpUsbOfferCallback, NULL);
}
#endif

BOOLEAN
KdNicStarted(VOID)
{
    return KdpNicStarted;
}

static
NTSTATUS
KdpSelectDevice(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status = STATUS_NO_SUCH_DEVICE;

    if (KdpScanPci(LoaderBlock, TRUE, &Status))
        return STATUS_SUCCESS;

    if (!KdNetOptions.HaveLocation && KdPlatformEnumerateUsbControllers(LoaderBlock, KdpStartPlatformUsbDevice))
    {
        KdpNicStarted = TRUE;
        KdpReserveDevice();
        return STATUS_SUCCESS;
    }

    if (KdpSavedValid && KdpSavedLink)
    {
        KdpRestoreDevice();
        KdNicLinkState = 1;
        KdpNicStarted = TRUE;
        KdpReserveDevice();
        return STATUS_SUCCESS;
    }

    if (KdpScanPci(LoaderBlock, FALSE, &Status))
        return STATUS_SUCCESS;

    if (KdpSavedValid)
    {
        KdpRestoreDevice();
        KdNicLinkState = 0;
        KdpNicStarted = TRUE;
        KdpReserveDevice();
        return STATUS_SUCCESS;
    }

    if (!KdNetOptions.HaveLocation &&
        (KdPlatformEnumerate(LoaderBlock, KdpStartPlatformDevice) || KdpSavedValid))
    {
        if (KdpSavedValid)
        {
            KdpRestoreDevice();
            KdNicLinkState = 0;
        }

        KdpNicStarted = TRUE;
        KdpReserveDevice();
        return STATUS_SUCCESS;
    }

    return Status;
}

NTSTATUS
KdNicInitialize(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status;

    Status = KdpSelectDevice(LoaderBlock);
    if (!NT_SUCCESS(Status))
        KdNicLinkState = 0;
    else if (KdNicDevice.NameSpace == KdNameSpacePCI)
        KdpGetPciData(KdNicDevice.Bus, KdNicDevice.Slot, &KdpNicConfig, 0, PCI_COMMON_HDR_LENGTH);

#ifdef REMOTE_ASSISTANCE
    /* A chosen location is the only adapter the person allows */
    if ((KdNetOptions.CrashRelay || !KdNetOptions.Broadcast) && !KdNetNative && !KdNetOptions.HaveLocation)
        KdpPrepareStandby(LoaderBlock);

    KdpBaseStandby = KdpStandbyActive;
    KdpBaseStarted = KdpNicStarted;
    if (KdNicMayAppear())
    {
        KdpListenForAdapters();

        /* The system's adapter needs an address before there is one to lend */
        if (!KdpNicStarted)
            KdpChooseAddress();
    }

    if (KdpStandbyCount)
        return STATUS_SUCCESS;
#endif
    return Status;
}

/* Whether a sleep takes away what the debugger set up itself */
static
BOOLEAN
KdpOwnsAdapter(VOID)
{
    /* TODO: a USB adapter is lost after a sleep; its controller has to be shared with the system's driver again */
    return KdpNicStarted && KdpActiveShared == &KdpShared && KdNicDevice.BaseClass != PCI_CLASS_SERIAL_BUS_CTLR;
}

/* Runs with the debugger port held. The adapter's own configuration is known since the boot: its bridge may be in D3 already */
VOID
KdNicSave(VOID)
{
    KdpBridgeCount = 0;
    if (KdpOwnsAdapter() && KdNicDevice.NameSpace == KdNameSpacePCI)
        KdpBridgeCount = KdpFindUpstreamBridges(KdNicDevice.Bus, KdpBridges);
}

static
VOID
KdpRestoreBridge(
    _In_ PKDNET_BRIDGE Bridge)
{
    const ULONG First = FIELD_OFFSET(PCI_COMMON_HEADER, u.type1.BaseAddresses);
    PCI_COMMON_HEADER Config;

    if (KdpGetPciData(Bridge->Bus, Bridge->Slot, &Config, 0, PCI_COMMON_HDR_LENGTH) < PCI_COMMON_HDR_LENGTH ||
        Config.VendorID != Bridge->Config.VendorID || Config.DeviceID != Bridge->Config.DeviceID)
    {
        return;
    }

    KdpPowerDevice(Bridge->Bus, Bridge->Slot, &Config);
    KdpSetPciData(Bridge->Bus, Bridge->Slot, (PUCHAR)&Bridge->Config + First, First, PCI_COMMON_HDR_LENGTH - First);
    KdpSetPciData(Bridge->Bus, Bridge->Slot, &Bridge->Config.Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command),
                  sizeof(Bridge->Config.Command));
}

static
BOOLEAN
KdpRestoreConfiguration(VOID)
{
    PCI_COMMON_HEADER Config;
    ULONG i;

    for (i = 0; i < KdpBridgeCount; i++)
        KdpRestoreBridge(&KdpBridges[i]);

    /* A device has up to a second after its link is back before it has to answer */
    for (i = 0; i < KDNET_WAKE_TRIES; i++)
    {
        if (KdpGetPciData(KdNicDevice.Bus, KdNicDevice.Slot, &Config, 0, PCI_COMMON_HDR_LENGTH) ==
                PCI_COMMON_HDR_LENGTH &&
            Config.VendorID != PCI_INVALID_VENDORID)
        {
            break;
        }

        KdpStall(KDNET_WAKE_STEP);
    }

    if (i == KDNET_WAKE_TRIES || Config.VendorID != KdNicDevice.VendorID || Config.DeviceID != KdNicDevice.DeviceID)
        return FALSE;

    KdpPowerDevice(KdNicDevice.Bus, KdNicDevice.Slot, &Config);
    KdpSetPciData(KdNicDevice.Bus, KdNicDevice.Slot, KdpNicConfig.u.type0.BaseAddresses,
                  FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses), sizeof(KdpNicConfig.u.type0.BaseAddresses));
    KdpSetPciData(KdNicDevice.Bus, KdNicDevice.Slot, &KdpNicConfig.Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command),
                  sizeof(KdpNicConfig.Command));
    return TRUE;
}

/* Runs with the debugger port held. The adapter keeps the address the network knows it by */
VOID
KdNicRestore(VOID)
{
    if (!KdpOwnsAdapter())
        return;

    if ((KdNicDevice.NameSpace != KdNameSpacePCI || KdpRestoreConfiguration()) &&
        NT_SUCCESS(KdpExports.KdInitializeController(&KdpShared)))
    {
        return;
    }

    KdpNicStarted = FALSE;
    KdNicLinkState = 0;
#ifdef REMOTE_ASSISTANCE
    KdpBaseStarted = FALSE;
#endif
}

PUCHAR
KdNicGetTxBuffer(
    _Out_ PULONG Handle)
{
    if (!KdpNicStarted || !NT_SUCCESS(KdpActiveExports->KdGetTxPacket(KdpActiveShared->Hardware, Handle)))
        return NULL;

    return KdpActiveExports->KdGetPacketAddress(KdpActiveShared->Hardware, *Handle);
}

PUCHAR
KdNicGetTxBufferAddress(
    _In_ ULONG Handle)
{
    return KdpActiveExports->KdGetPacketAddress(KdpActiveShared->Hardware, Handle);
}

BOOLEAN
KdNicSend(
    _In_ ULONG Handle,
    _In_ ULONG Length)
{
    return NT_SUCCESS(KdpActiveExports->KdSendTxPacket(KdpActiveShared->Hardware, Handle, Length));
}

BOOLEAN
KdNicReceive(
    _Out_ PUCHAR *Frame,
    _Out_ PULONG Length,
    _Out_ PULONG Handle)
{
    PVOID Packet;

    if (!KdpNicStarted ||
        !NT_SUCCESS(KdpActiveExports->KdGetRxPacket(KdpActiveShared->Hardware, Handle, &Packet, Length)))
    {
        return FALSE;
    }

    *Frame = Packet;
    return TRUE;
}

VOID
KdNicRelease(
    _In_ ULONG Handle)
{
    KdpActiveExports->KdReleaseRxPacket(KdpActiveShared->Hardware, Handle);
}

ULONG
KdNicLinkSpeed(VOID)
{
    return KdpActiveShared->LinkSpeed;
}

UCHAR
KdNicLinkDuplex(VOID)
{
    return KdpActiveShared->LinkDuplex != 0;
}
