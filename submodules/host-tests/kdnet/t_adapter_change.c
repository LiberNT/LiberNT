/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network debugger moves to a USB adapter the system offers, gives it back, and takes any adapter after a crash
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/kdnet/kdnic.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

enum { Card, Usb, Moved, Adapters };

KDNET_OPTIONS KdNetOptions;
volatile LONG KdNetReady = TRUE;
BOOLEAN KdNetNative, KdNetBroadcasting;
KD_TERMINAL_HOST KdNetHost;
static BOOLEAN Wants = TRUE, AdoptWorks = TRUE, Present[Adapters];
static ULONG Started[Adapters], Stopped[Adapters], Received[Adapters], Power[Adapters], Commands[Adapters], WrittenBars[Adapters];
static UCHAR Hardware[Adapters], Registers[Adapters];
static PCI_COMMON_HEADER Config[Adapters];
static PKD_USB_OFFER Adopted;
static int ServiceDuringWait;

BOOLEAN KdNetWantsAdapter(VOID) { return Wants; }
VOID KdCryptoRandom(PUCHAR Data, ULONG Length) { RtlFillMemory(Data, Length, 0x42); }
BOOLEAN KdPlatformEnumerate(PLOADER_PARAMETER_BLOCK LoaderBlock, PKDNET_PLATFORM_CALLBACK Callback) { return FALSE; }
BOOLEAN KdPlatformEnumerateUsbControllers(PLOADER_PARAMETER_BLOCK LoaderBlock, PKDNET_PLATFORM_CALLBACK Callback) { return FALSE; }
VOID KdNetService(VOID) { }

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    if (ServiceDuringWait && --ServiceDuringWait == 0)
        CHECK(KdNicService());
    return STATUS_SUCCESS;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Data, ULONG Offset, ULONG Length)
{
    PCI_PM_CAPABILITY Capability;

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
    if (Offset == 0x40 + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))
        Power[Slot] = *(PUSHORT)Data & 3;
    else if (Offset == FIELD_OFFSET(PCI_COMMON_HEADER, Command))
    {
        CHECK(Power[Slot] == 0);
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

    CHECK(Code == KD_USB_ADOPT_PORT && InLength == sizeof(*Adopt) && Which(Adapter) == Usb);
    /* The debugger still uses the other adapter while this one starts, so nothing of it may change yet */
    CHECK(Adopt->KdNet != KdpActiveShared && Adopt->KdNet->LinkState != &KdNicLinkState);
    CHECK(Adopt->KdNet->TargetMacAddress != KdNicAddress);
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
    Wants = AdoptWorks = TRUE;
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
    /* A phone comes while the card has no network; the debugger uses it, and goes back when it leaves */
    Boot(Card);
    CHECK(Poll() == Card && !KdNicService());
    Wants = FALSE;
    CHECK(!Offer(KdUsbAskWanted) && !Offer(KdUsbOfferPort));
    Wants = TRUE;
    CHECK(Offer(KdUsbAskWanted));
    CHECK(!Offer(KdUsbPortLost));
    KdNicLinkState = 0;
    CHECK(Offer(KdUsbOfferPort) && Adopted && Poll() == Card && KdNicLinkState == 0);
    CHECK(!Offer(KdUsbAskWanted) && !Offer(KdUsbOfferPort));
    CHECK(KdNicService() && Poll() == Usb && KdNicLinkState == 1 && !KdNicService());
    CHECK(!Offer(KdUsbAskWanted));
    ServiceDuringWait = 3;
    CHECK(Offer(KdUsbPortLost) && ServiceDuringWait == 0);
    CHECK(Poll() == Card && KdNicLinkState == 0 && !Stopped[Card]);
    CHECK(Offer(KdUsbAskWanted) && Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);

    /* The port is not given back while the debugger may still touch the device */
    ServiceDuringWait = 0;
    CHECK(!Offer(KdUsbPortLost) && KdpClaimState == KdpClaimLost);
    CHECK(KdNicService() && Poll() == Card);

    /* A device that is no network adapter stays with the system */
    Boot(Card);
    AdoptWorks = FALSE;
    CHECK(!Offer(KdUsbOfferPort) && !KdNicService() && Poll() == Card);
    AdoptWorks = TRUE;
    CHECK(Offer(KdUsbOfferPort));

    /* It leaves before the debugger began to use it */
    ServiceDuringWait = 1;
    CHECK(Offer(KdUsbPortLost) && Poll() == Card);

    /* No adapter at boot, or the one from boot was the phone that left */
    Boot(Adapters);
    CHECK(Poll() == Adapters && Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);
    ServiceDuringWait = 1;
    CHECK(Offer(KdUsbPortLost) && Poll() == Adapters && !KdNicStarted());
    Boot(Usb);
    CHECK(Poll() == Usb && !Offer(KdUsbOfferPort));
    ServiceDuringWait = 1;
    CHECK(Offer(KdUsbPortLost) && !KdNicStarted() && Poll() == Adapters);
    CHECK(Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);

    /* A crash: every adapter in turn, from sleep, except the one whose registers moved */
    Boot(Card);
    Present[Usb] = FALSE;
    CHECK(!KdNicTakeNext() && Stopped[Card] == 1 && Started[Usb] == 1 && Power[Usb] == 0 && !KdNicLinkState);
    CHECK((Commands[Usb] & (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER)) ==
          (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER) && WrittenBars[Usb]);
    CHECK(Poll() == Adapters);
    CHECK(!KdNicTakeNext() && !Started[Moved] && !WrittenBars[Moved]);
    CHECK(KdNicTakeNext() && Started[Card] == 1 && Poll() == Card);
    Present[Usb] = TRUE;
    CHECK(KdNicTakeNext() && Stopped[Card] == 2 && Started[Usb] == 2 && Poll() == Usb);

    /* A crash while the phone is in use, and while it was being taken */
    Boot(Card);
    CHECK(Offer(KdUsbOfferPort) && KdNicService() && Poll() == Usb);
    CHECK(KdNicTakeNext() && Stopped[Usb] == 1 && Started[Card] == 1 && Poll() == Card);
    Boot(Adapters);
    KdpClaimState = KdpClaimStarting;
    CHECK(KdNicTakeNext() && Poll() == Card);

    KdNetOptions.Broadcast = TRUE;
    CHECK(!KdNicMayAppear());
    KdNetOptions.Broadcast = FALSE;
    CHECK(KdNicMayAppear());

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
