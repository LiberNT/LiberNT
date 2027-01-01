/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network debugger moves to a USB adapter the system offers, gives it back, takes any adapter after a crash,
 *              and has its adapter working again after a system sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/kdnet/kdnic.c"
#include <hostrt.h>

enum { Card, Usb, Moved, Adapters };

#define BRIDGE_BUS    0
#define BRIDGE_SLOT   5
#define BEHIND_BUS    2
#define CARD_BASE     0x80400000
#define CARD_SIZE     0x1000
#define WINDOW        0x80408040
#define NOT_ANSWERED  0xFFFFFFFF

ULONG KdIpAddress;
KD_TERMINAL_HOST KdNetHost;
static BOOLEAN AdoptWorks = TRUE, Present[Adapters];
static ULONG Started[Adapters], Stopped[Adapters], Received[Adapters], Power[Adapters], Commands[Adapters], WrittenBars[Adapters];
static UCHAR Hardware[Adapters], Registers[Adapters];
static PCI_COMMON_HEADER Config[Adapters];
static PKD_USB_OFFER Adopted;
static int ServiceDuringWait;

/* A card behind a bridge; both forget everything while the system sleeps */
static struct
{
    BOOLEAN InUse, Dead, Rings, Known;
    PCI_COMMON_HEADER Bridge, Card;
    ULONG BridgePower, CardPower, Silent, Starts, Stalled, Early;
} Sleeper;
static ULONG NetworksStarted;

VOID KdCryptoRandom(PUCHAR Data, ULONG Length) { RtlFillMemory(Data, Length, 0x42); }
BOOLEAN KdPlatformEnumerate(PLOADER_PARAMETER_BLOCK LoaderBlock, PKDNET_PLATFORM_CALLBACK Callback) { return FALSE; }
BOOLEAN KdPlatformEnumerateUsbControllers(PLOADER_PARAMETER_BLOCK LoaderBlock, PKDNET_PLATFORM_CALLBACK Callback) { return FALSE; }
VOID KdIpInitialize(VOID) { NetworksStarted++; }

VOID NTAPI KeStallExecutionProcessor(ULONG Microseconds) { Sleeper.Stalled += Microseconds; }

static BOOLEAN SleeperReached(void)
{
    return Sleeper.BridgePower == 0 && Sleeper.Bridge.u.type1.PrimaryBus == BRIDGE_BUS &&
           Sleeper.Bridge.u.type1.SecondaryBus == BEHIND_BUS && Sleeper.Bridge.u.type1.SubordinateBus >= BEHIND_BUS;
}

static ULONG SleeperAccess(ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Length, BOOLEAN Write)
{
    BOOLEAN IsBridge = Bus == BRIDGE_BUS && Slot == BRIDGE_SLOT, IsCard = Bus == BEHIND_BUS && Slot == 0;
    PCI_COMMON_HEADER *Header = IsBridge ? &Sleeper.Bridge : &Sleeper.Card;
    ULONG *State = IsBridge ? &Sleeper.BridgePower : &Sleeper.CardPower;
    PCI_PM_CAPABILITY Capability;

    if (IsCard && Write && !SleeperReached())
        Sleeper.Early++;
    if (IsCard && SleeperReached() && Sleeper.Silent && !Write)
    {
        Sleeper.Silent -= Sleeper.Silent != NOT_ANSWERED;
        IsCard = FALSE;
    }
    if (!IsBridge && (!IsCard || !SleeperReached() || Sleeper.Dead))
    {
        if (!Write)
            RtlFillMemory(Data, Length, 0xFF);
        return Length;
    }

    if (Offset >= 0x40)
    {
        if (Write)
        {
            HOST_CHECK(Offset == 0x40 + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR));
            *State = *(PUSHORT)Data & 3;
            return Length;
        }
        RtlZeroMemory(&Capability, sizeof(Capability));
        Capability.Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
        Capability.PMCSR.ControlStatus.PowerState = *State;
        RtlCopyMemory(Data, &Capability, Length);
        return Length;
    }

    HOST_CHECK(Offset + Length <= PCI_COMMON_HDR_LENGTH);
    if (!Write)
        RtlCopyMemory(Data, (PUCHAR)Header + Offset, Length);
    else if (*State == 0)
        RtlCopyMemory((PUCHAR)Header + Offset, Data, Length);
    Sleeper.Card.u.type0.BaseAddresses[0] &= ~(CARD_SIZE - 1);
    RtlZeroMemory(&Sleeper.Card.u.type0.BaseAddresses[1], (PCI_TYPE0_ADDRESSES - 1) * sizeof(ULONG));
    return Length;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    if (ServiceDuringWait && --ServiceDuringWait == 0)
        HOST_CHECK(KdNicService());
    return STATUS_SUCCESS;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Length)
{
    PCI_PM_CAPABILITY Capability;

    if (Sleeper.InUse)
        return SleeperAccess(Bus, Slot, Data, Offset, Length, FALSE);
    if (Slot >= Adapters)
        return 0;
    if (Offset == 0x40)
    {
        RtlZeroMemory(&Capability, sizeof(Capability));
        Capability.Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
        Capability.PMCSR.ControlStatus.PowerState = Power[Slot];
        RtlCopyMemory(Data, &Capability, Length);
        return Length;
    }
    RtlCopyMemory(Data, (PUCHAR)&Config[Slot] + Offset, Length);
    return Length;
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Length)
{
    if (Sleeper.InUse)
        return SleeperAccess(Bus, Slot, Data, Offset, Length, TRUE);
    if (Offset == 0x40 + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))
        Power[Slot] = *(PUSHORT)Data & 3;
    else if (Offset == FIELD_OFFSET(PCI_COMMON_HEADER, Command))
    {
        HOST_CHECK(Power[Slot] == 0);
        Commands[Slot] = *(PUSHORT)Data;
    }
    else if (Offset == FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses))
        WrittenBars[Slot]++;
    return Length;
}

static ULONG Which(PVOID Adapter) { return (ULONG)((PUCHAR)Adapter - Hardware); }

static NTSTATUS NTAPI Initialize(PKDNET_SHARED_DATA KdNet)
{
    ULONG Index = Which(KdNet->Hardware);

    Started[Index]++;
    *KdNet->LinkState = Present[Index];
    return Present[Index] ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}

static VOID NTAPI Shutdown(PVOID Adapter) { Stopped[Which(Adapter)]++; }

static NTSTATUS NTAPI Receive(PVOID Adapter, PULONG Handle, PVOID *Packet, PULONG Length)
{
    Received[Which(Adapter)]++;
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS NTAPI Control(PVOID Adapter, ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    PKD_USB_ADOPT Adopt = In;

    HOST_CHECK(Code == KD_USB_ADOPT_PORT && InLength == sizeof(*Adopt) && Which(Adapter) == Usb);
    /* The debugger still uses the other adapter while this one starts, so nothing of it may change yet */
    HOST_CHECK(Adopt->KdNet != KdpActiveShared && Adopt->KdNet->LinkState != &KdNicLinkState);
    HOST_CHECK(Adopt->KdNet->TargetMacAddress != KdNicAddress);
    Adopted = Adopt->Offer;
    if (!AdoptWorks)
        return STATUS_NOT_SUPPORTED;
    *Adopt->KdNet->LinkState = 1;
    return STATUS_SUCCESS;
}

static ULONG Poll(void)
{
    PUCHAR Frame;
    ULONG Length, Handle, Before[Adapters], i;

    RtlCopyMemory(Before, Received, sizeof(Before));
    KdNicReceive(&Frame, &Length, &Handle);
    for (i = 0; i < Adapters; i++)
    {
        if (Received[i] != Before[i])
            return i;
    }
    return Adapters;
}

static BOOLEAN Offer(KD_USB_REQUEST Request)
{
    KD_USB_OFFER Text;

    RtlZeroMemory(&Text, sizeof(Text));
    Text.Signature = KD_USB_OFFER_SIGNATURE;
    Text.Size = sizeof(Text);
    Text.Request = Request;
    Text.Registers = (ULONG64)(ULONG_PTR)&Registers[Usb];
    KdpUsbOfferCallback(NULL, &Text, NULL);
    return Text.Accepted;
}

static BOOLEAN SleeperDecodes(void)
{
    return SleeperReached() && !Sleeper.Dead && Sleeper.CardPower == 0 &&
           (Sleeper.Bridge.Command & (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER)) ==
           (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER) &&
           Sleeper.Bridge.u.type1.MemoryBase == (WINDOW & 0xFFFF) && Sleeper.Bridge.u.type1.MemoryLimit == WINDOW >> 16 &&
           (Sleeper.Card.Command & (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER)) ==
           (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER) && Sleeper.Card.u.type0.BaseAddresses[0] == CARD_BASE;
}

static NTSTATUS NTAPI SleeperStart(PKDNET_SHARED_DATA KdNet)
{
    static const UCHAR Address[MAC_ADDRESS_SIZE] = { 2, 1, 2, 3, 4, 5 };

    HOST_CHECK(KdNet->Hardware == &Hardware[Card] && KdNet->Device == &KdNicDevice && KdNet->TargetMacAddress == KdNicAddress);
    /* A card that lost its own address takes the suggested one: it has to be the one the network knows already */
    if (Sleeper.Known)
        HOST_CHECK(RtlCompareMemory(KdNet->TargetMacAddress, Address, sizeof(Address)) == sizeof(Address));
    RtlCopyMemory(KdNet->TargetMacAddress, Address, sizeof(Address));
    Sleeper.Known = TRUE;
    Sleeper.Starts++;
    if (!SleeperDecodes())
        return STATUS_NO_SUCH_DEVICE;
    Sleeper.Rings = TRUE;
    *KdNet->LinkState = 1;
    return STATUS_SUCCESS;
}

/* The module of the card, as the boot loader leaves it in memory */
static IMAGE_EXPORT_DIRECTORY ModuleExports;
#define MODULE_BASE   ((ULONG_PTR)&ModuleExports - 0x40000000)
#define MODULE_RVA(p) ((ULONG)((ULONG_PTR)(p) - MODULE_BASE))

PVOID NTAPI RtlImageDirectoryEntryToData(PVOID Base, BOOLEAN Mapped, USHORT Entry, PULONG Size)
{
    return Base == (PVOID)MODULE_BASE && Entry == IMAGE_DIRECTORY_ENTRY_EXPORT ? &ModuleExports : NULL;
}

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source)
{
    ULONG Length = 0;

    while (Source[Length])
        Length++;
    String->Buffer = (PWSTR)Source;
    String->Length = String->MaximumLength = Length * sizeof(WCHAR);
}

BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING Left, PCUNICODE_STRING Right, BOOLEAN IgnoreCase)
{
    return Left->Length == Right->Length && RtlCompareMemory(Left->Buffer, Right->Buffer, Left->Length) == Left->Length;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Type) { return &Registers[Card]; }
VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length) { }

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T Length, PHYSICAL_ADDRESS Lowest, PHYSICAL_ADDRESS Highest,
                                                   PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Length == sizeof(Hardware[Card]));
    return &Hardware[Card];
}

BOOLEAN NTAPI HalTranslateBusAddress(INTERFACE_TYPE Type, ULONG Bus, PHYSICAL_ADDRESS Address, PULONG Space,
                                     PPHYSICAL_ADDRESS Translated)
{
    HOST_CHECK(Address.QuadPart == CARD_BASE && Bus == BEHIND_BUS);
    *Translated = Address;
    return TRUE;
}

static NTSTATUS NTAPI SleeperLibrary(PKDNET_EXTENSIBILITY_IMPORTS Imports, PCHAR Options, PDEBUG_DEVICE_DESCRIPTOR Device)
{
    Imports->Exports->KdInitializeController = SleeperStart;
    Imports->Exports->KdGetRxPacket = Receive;
    Imports->Exports->KdReleaseRxPacket = (PVOID)Shutdown;
    Imports->Exports->KdGetTxPacket = (PVOID)Shutdown;
    Imports->Exports->KdSendTxPacket = (PVOID)Shutdown;
    Imports->Exports->KdGetPacketAddress = (PVOID)Shutdown;
    Device->Memory.Length = sizeof(Hardware[Card]);
    return STATUS_SUCCESS;
}

static BOOLEAN SleeperReceives(void)
{
    ULONG Before = Received[Card];
    PUCHAR Frame;
    ULONG Length, Handle;

    KdNicReceive(&Frame, &Length, &Handle);
    return Received[Card] != Before && Sleeper.Rings && SleeperDecodes();
}

static void SleeperBoot(void)
{
    static ULONG Names, Functions;
    static USHORT Ordinals;
    static KLDR_DATA_TABLE_ENTRY Module;
    LOADER_PARAMETER_BLOCK LoaderBlock;

    RtlZeroMemory(&Sleeper, sizeof(Sleeper));
    Sleeper.InUse = TRUE;
    Sleeper.Bridge.VendorID = Sleeper.Card.VendorID = 0x8086;
    Sleeper.Bridge.DeviceID = 1;
    Sleeper.Card.DeviceID = 2;
    Sleeper.Bridge.HeaderType = PCI_BRIDGE_TYPE;
    Sleeper.Bridge.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Sleeper.Card.BaseClass = PCI_CLASS_NETWORK_CTLR;
    Sleeper.Bridge.Status = Sleeper.Card.Status = PCI_STATUS_CAPABILITIES_LIST;
    Sleeper.Bridge.u.type1.CapabilitiesPtr = Sleeper.Card.u.type0.CapabilitiesPtr = 0x40;
    Sleeper.Bridge.u.type1.SecondaryBus = BEHIND_BUS;
    Sleeper.Bridge.u.type1.SubordinateBus = BEHIND_BUS;
    Sleeper.Bridge.u.type1.MemoryBase = WINDOW & 0xFFFF;
    Sleeper.Bridge.u.type1.MemoryLimit = WINDOW >> 16;
    /* Firmware may leave the bus master bit of a bridge clear */
    Sleeper.Bridge.Command = PCI_ENABLE_MEMORY_SPACE;
    Sleeper.Card.u.type0.BaseAddresses[0] = CARD_BASE;

    RtlZeroMemory(KdpStandby, sizeof(KdpStandby));
    KdpStandbyCount = 0;
    KdpStandbyActive = KDNET_STANDBY_COUNT;
    KdpClaimState = KdpClaimNone;
    KdpActiveExports = &KdpExports;
    KdpActiveShared = &KdpShared;
    KdpSavedValid = KdpNicStarted = KdpBaseStarted = FALSE;
    KdNicLinkState = 0;

    ModuleExports.NumberOfNames = ModuleExports.NumberOfFunctions = 1;
    ModuleExports.AddressOfNames = MODULE_RVA(&Names);
    ModuleExports.AddressOfFunctions = MODULE_RVA(&Functions);
    ModuleExports.AddressOfNameOrdinals = MODULE_RVA(&Ordinals);
    Names = MODULE_RVA("KdInitializeLibrary");
    Functions = MODULE_RVA(SleeperLibrary);
    RtlZeroMemory(&LoaderBlock, sizeof(LoaderBlock));
    Module.DllBase = (PVOID)MODULE_BASE;
    RtlInitUnicodeString(&Module.BaseDllName, L"kd_02_8086.dll");
    LoaderBlock.LoadOrderListHead.Flink = LoaderBlock.LoadOrderListHead.Blink = &Module.InLoadOrderLinks;
    Module.InLoadOrderLinks.Flink = Module.InLoadOrderLinks.Blink = &LoaderBlock.LoadOrderListHead;

    HOST_CHECK(NT_SUCCESS(KdNicInitialize(&LoaderBlock)));
    HOST_CHECK(Sleeper.Starts == 1 && KdNicStarted() && KdNicLinkState && SleeperReceives());
    Sleeper.Starts = Sleeper.Stalled = NetworksStarted = 0;
}

static void Asleep(void)
{
    /* The system put the bridge to D3 before the debugger is asked to save: nothing behind it can be read any more */
    Sleeper.BridgePower = 3;
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)));
    RtlZeroMemory(&Sleeper.Bridge.u, sizeof(Sleeper.Bridge.u));
    RtlZeroMemory(&Sleeper.Card.u, sizeof(Sleeper.Card.u));
    Sleeper.Bridge.u.type1.CapabilitiesPtr = Sleeper.Card.u.type0.CapabilitiesPtr = 0x40;
    Sleeper.Bridge.Command = Sleeper.Card.Command = 0;
    Sleeper.BridgePower = Sleeper.CardPower = 3;
    Sleeper.Rings = FALSE;
    HOST_CHECK(!SleeperReceives());
}

static void TestSleep(void)
{
    ULONG Round;

    SleeperBoot();
    for (Round = 1; Round <= 2; Round++)
    {
        Asleep();
        HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)));
        HOST_CHECK(SleeperReceives() && Sleeper.Starts == Round && KdNicStarted() && KdNicLinkState);
        HOST_CHECK(Sleeper.Early == 0);
        /* The machine may have woken up on another network */
        HOST_CHECK(NetworksStarted == Round);
    }

    /* The card needs its time after the link behind the bridge is up again */
    Asleep();
    Sleeper.Silent = 40;
    Sleeper.Stalled = 0;
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)) && SleeperReceives() && Sleeper.Starts == 3 && Sleeper.Stalled);

    /* The platform refused the sleep, so nothing was lost */
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)) && NT_SUCCESS(KdRestore(TRUE)) && SleeperReceives());

    /* A firmware that set the bridge up itself, and one that let the card keep its power */
    SleeperBoot();
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)));
    Sleeper.Card.Command = 0;
    Sleeper.Rings = FALSE;
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)) && SleeperReceives() && Sleeper.Starts == 1);

    /* The card is gone: the wake must not wait for it for ever, and nothing may touch it any more */
    SleeperBoot();
    Asleep();
    Sleeper.Silent = NOT_ANSWERED;
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts && Sleeper.Stalled && Sleeper.Stalled <= 2000000);
    HOST_CHECK(!KdNicStarted() && !KdNicLinkState && !SleeperReceives());
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)) && NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts);

    /* Another card sits there now */
    SleeperBoot();
    Asleep();
    Sleeper.Card.DeviceID = 3;
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts && !KdNicStarted() && !KdNicLinkState);

    /* A device the firmware tables describe has no configuration space to set up */
    SleeperBoot();
    KdNicDevice.NameSpace = KdNameSpaceACPI;
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)));
    Sleeper.Rings = FALSE;
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)) && Sleeper.Starts == 1 && SleeperReceives());

    /* No adapter, and a transport that never started */
    SleeperBoot();
    KdpNicStarted = KdpBaseStarted = FALSE;
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)) && NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts);
    SleeperBoot();
    KdNetReady = FALSE;
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)) && NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts && !NetworksStarted);
    KdNetReady = TRUE;

    /* The system's own driver restarts a USB controller, the debugger leaves it alone */
    SleeperBoot();
    KdNicDevice.BaseClass = PCI_CLASS_SERIAL_BUS_CTLR;
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)) && NT_SUCCESS(KdRestore(TRUE)) && !Sleeper.Starts);
    Sleeper.InUse = FALSE;
}

static void Boot(ULONG Active)
{
    ULONG i;

    RtlZeroMemory(KdpStandby, sizeof(KdpStandby));
    RtlZeroMemory(Started, sizeof(Started));
    RtlZeroMemory(Stopped, sizeof(Stopped));
    RtlZeroMemory(&KdpShared, sizeof(KdpShared));
    KdpStandbyCount = Adapters;
    KdpStandbyNext = 0;
    KdpClaimState = KdpClaimNone;
    KdpActiveExports = &KdpExports;
    KdpActiveShared = &KdpShared;
    KdIpAddress = 0;
    AdoptWorks = TRUE;
    for (i = 0; i < Adapters; i++)
    {
        KdpStandby[i].Exports.KdInitializeController = Initialize;
        KdpStandby[i].Exports.KdShutdownController = Shutdown;
        KdpStandby[i].Exports.KdGetRxPacket = Receive;
        KdpStandby[i].Device.NameSpace = KdNameSpacePCI;
        KdpStandby[i].Device.Slot = i;
        KdpStandby[i].Device.VendorID = 0x8086;
        KdpStandby[i].Device.DeviceID = (USHORT)i;
        KdpStandby[i].Device.BaseClass = i == Usb ? PCI_CLASS_SERIAL_BUS_CTLR : PCI_CLASS_NETWORK_CTLR;
        KdpStandby[i].Device.BaseAddress[0].TranslatedAddress = &Registers[i];
        KdpStandby[i].Device.Memory.VirtualAddress = &Hardware[i];
        KdpStandby[i].Bars[0] = 0x1000 * (i + 1);
        Config[i].VendorID = 0x8086;
        Config[i].DeviceID = (USHORT)i;
        Config[i].Status = PCI_STATUS_CAPABILITIES_LIST;
        Config[i].u.type0.CapabilitiesPtr = 0x40;
        Config[i].u.type0.BaseAddresses[0] = 0x1000 * (i + 1);
        Present[i] = TRUE;
        Power[i] = 3;
    }
    KdpStandby[Usb].Exports.KdDeviceControl = Control;
    /* The system moved the registers of this one, so what the debugger mapped is no longer the adapter */
    Config[Moved].u.type0.BaseAddresses[0] = 0xF000;
    KdpNicStarted = Active != Adapters;
    KdpStandbyActive = Active != Adapters ? Active : KDNET_STANDBY_COUNT;
    if (KdpNicStarted)
    {
        KdpExports = KdpStandby[Active].Exports;
        KdNicDevice = KdpStandby[Active].Device;
        KdpShared.Hardware = &Hardware[Active];
        KdpShared.Device = &KdNicDevice;
    }
    KdNicLinkState = KdpNicStarted;
    KdpBaseStandby = KdpStandbyActive;
    KdpBaseStarted = KdpNicStarted;
}

int main(void)
{
    KdNetReady = TRUE;

    /* A phone comes while the card has no network; the debugger uses it, and goes back when it leaves */
    Boot(Card);
    HOST_CHECK(Poll() == Card && !KdNicService());
    /* The card has an address */
    KdIpAddress = KDNET_IP(192, 168, 1, 2);
    HOST_CHECK(!Offer(KdUsbAskWanted) && !Offer(KdUsbOfferPort));
    KdIpAddress = 0;
    HOST_CHECK(Offer(KdUsbAskWanted));
    HOST_CHECK(!Offer(KdUsbPortLost));
    KdNicLinkState = 0;
    HOST_CHECK(Offer(KdUsbOfferPort) && Adopted && Poll() == Card && KdNicLinkState == 0);
    HOST_CHECK(!Offer(KdUsbAskWanted) && !Offer(KdUsbOfferPort));
    HOST_CHECK(KdNicService() && Poll() == Usb && KdNicLinkState == 1 && !KdNicService());
    HOST_CHECK(!Offer(KdUsbAskWanted));
    ServiceDuringWait = 3;
    HOST_CHECK(Offer(KdUsbPortLost) && ServiceDuringWait == 0);
    HOST_CHECK(Poll() == Card && KdNicLinkState == 0 && !Stopped[Card]);
    HOST_CHECK(Offer(KdUsbAskWanted) && Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);

    /* The port is not given back while the debugger may still touch the device */
    ServiceDuringWait = 0;
    HOST_CHECK(!Offer(KdUsbPortLost) && KdpClaimState == KdpClaimLost);
    HOST_CHECK(KdNicService() && Poll() == Card);

    /* A device that is no network adapter stays with the system */
    Boot(Card);
    AdoptWorks = FALSE;
    HOST_CHECK(!Offer(KdUsbOfferPort) && !KdNicService() && Poll() == Card);
    AdoptWorks = TRUE;
    HOST_CHECK(Offer(KdUsbOfferPort));

    /* It leaves before the debugger began to use it */
    ServiceDuringWait = 1;
    HOST_CHECK(Offer(KdUsbPortLost) && Poll() == Card);

    /* No adapter at boot, or the one from boot was the phone that left */
    Boot(Adapters);
    HOST_CHECK(Poll() == Adapters && Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);
    ServiceDuringWait = 1;
    HOST_CHECK(Offer(KdUsbPortLost) && Poll() == Adapters && !KdNicStarted());
    Boot(Usb);
    HOST_CHECK(Poll() == Usb && !Offer(KdUsbOfferPort));
    ServiceDuringWait = 1;
    HOST_CHECK(Offer(KdUsbPortLost) && !KdNicStarted() && Poll() == Adapters);
    HOST_CHECK(Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);

    /* A crash: every adapter in turn, from sleep, except the one whose registers moved */
    Boot(Card);
    Present[Usb] = FALSE;
    HOST_CHECK(!KdNicTakeNext() && Stopped[Card] == 1 && Started[Usb] == 1 && Power[Usb] == 0 && !KdNicLinkState);
    HOST_CHECK((Commands[Usb] & (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER)) ==
          (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER) && WrittenBars[Usb]);
    HOST_CHECK(Poll() == Adapters);
    HOST_CHECK(!KdNicTakeNext() && !Started[Moved] && !WrittenBars[Moved]);
    HOST_CHECK(KdNicTakeNext() && Started[Card] == 1 && Poll() == Card);
    Present[Usb] = TRUE;
    HOST_CHECK(KdNicTakeNext() && Stopped[Card] == 2 && Started[Usb] == 2 && Poll() == Usb);

    /* A crash while the phone is in use, and while it was being taken */
    Boot(Card);
    HOST_CHECK(Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);
    HOST_CHECK(KdNicTakeNext() && Stopped[Usb] == 1 && Started[Card] == 1 && Poll() == Card);
    Boot(Adapters);
    KdpClaimState = KdpClaimStarting;
    HOST_CHECK(KdNicTakeNext() && Poll() == Card);

    KdNetOptions.Broadcast = TRUE;
    HOST_CHECK(!KdNicMayAppear());
    KdNetOptions.Broadcast = FALSE;
    HOST_CHECK(KdNicMayAppear());

    TestSleep();

    return HOST_CHECK_DONE();
}
