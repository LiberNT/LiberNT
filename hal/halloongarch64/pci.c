/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     PCIe ECAM host bridge, address translation, INTx and MSI
 */

#include <ntifs.h>
#include <ioaccess.h>
#include <ndk/halfuncs.h>
#include "halp.h"

typedef struct _HALP_LA64_PCI_HOST
{
    ULONG64 EcamBase;
    ULONG64 EcamSize;
    PUCHAR EcamMapping;
    ULONG FirstBus;
    ULONG LastBus;
    ULONG Segment;
    ULONG64 MemoryBase;
    ULONG64 MemorySize;
    ULONG64 IoBase;      /* bus I/O address range start */
    ULONG64 IoSize;
    ULONG64 IoMapping;   /* CPU address of IoBase */
    ULONG IntxBase;      /* first EIOINTC source of INTA */
    KSPIN_LOCK Lock;
    BOOLEAN Present;
    BOOLEAN Cfg1;
} HALP_LA64_PCI_HOST;

static HALP_LA64_PCI_HOST HalpLa64PciHost;

BOOLEAN
HalpLa64InitializePci(VOID)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;
    ULONG64 Buses;

    if (!HalpLa64Platform.PciEcamBase || !HalpLa64Platform.PciMemoryBase)
        return FALSE;

    Host->EcamBase = HalpLa64Platform.PciEcamBase;
    Host->FirstBus = HalpLa64Platform.PciFirstBus;
    Host->LastBus = HalpLa64Platform.PciLastBus;
    Host->Segment = HalpLa64Platform.PciSegment;
    Host->MemoryBase = HalpLa64Platform.PciMemoryBase;
    Host->MemorySize = HalpLa64Platform.PciMemoryLength;
    Host->IoBase = HalpLa64Platform.PciIoBase;
    Host->IoSize = HalpLa64Platform.PciIoLength;
    Host->IntxBase = HalpLa64Platform.PciIntxBase;

    if (Host->FirstBus > Host->LastBus || Host->LastBus > 255)
        return FALSE;
    Buses = (ULONG64)(Host->LastBus - Host->FirstBus + 1);
    Host->Cfg1 = HalpLa64Platform.Kind == HALP_LA64_PLATFORM_QA612N0;
    Host->EcamSize = Host->Cfg1 ? (1ULL << 29) : Buses * HALP_LA64_PCI_BUS_SIZE;
    if (Host->EcamSize > HalpLa64Platform.PciEcamLength ||
        Host->EcamSize > HalpLa64PhysicalLimit ||
        Host->EcamBase > HalpLa64PhysicalLimit - Host->EcamSize)
        return FALSE;
    if (!Host->EcamBase || (Host->EcamBase & (HALP_LA64_PCI_BUS_SIZE - 1)))
        return FALSE;
    if (Host->MemoryBase + Host->MemorySize < Host->MemoryBase ||
        Host->IoBase + Host->IoSize < Host->IoBase)
        return FALSE;

    KeInitializeSpinLock(&Host->Lock);
    Host->Present = TRUE;
    return TRUE;
}

BOOLEAN
HalpLa64MapPciConfig(VOID)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;
    PHYSICAL_ADDRESS Address;

    if (!Host->Present)
        return TRUE;
    if (Host->Cfg1)
    {
        PUCHAR Lsra;

        Address.QuadPart = 0x0F000000;
        Lsra = MmMapIoSpace(Address, 0x14, MmNonCached);
        if (!Lsra)
            return FALSE;
        if (!(READ_REGISTER_UCHAR(Lsra) & 1))
            HalpLa64Platform.PciHighMemoryLength = 0;
        MmUnmapIoSpace(Lsra, 0x14);
    }
    Address.QuadPart = (LONGLONG)Host->EcamBase;
    Host->EcamMapping = MmMapIoSpace(Address, Host->EcamSize, MmNonCached);
    if (!Host->EcamMapping)
        return FALSE;

    /* Devices reach the I/O window through their BARs; the CPU reaches the
     * same cycles as memory at IoMapping. VIRT_PCI_IO_OFFSET makes the window
     * start at bus port 0x4000, so the CPU address of bus port p is
     * VIRT_PCI_IO_BASE + (p - 0x4000). */
    Host->IoMapping = HalpLa64Platform.PciIoMapping;
    return TRUE;
}

BOOLEAN
NTAPI
HalpLa64GetPciBusRange(
    _Out_ PULONG FirstBus,
    _Out_ PULONG LastBus)
{
    if (!HalpLa64PciHost.Present || !FirstBus || !LastBus)
        return FALSE;
    *FirstBus = HalpLa64PciHost.FirstBus;
    *LastBus = HalpLa64PciHost.LastBus;
    return TRUE;
}

BOOLEAN
HalpLa64PciDmaCoherent(VOID)
{
    return HalpLa64PciHost.Present && HalpLa64Platform.DmaCoherent;
}

BOOLEAN
HalpLa64PciHostPresent(VOID)
{
    return HalpLa64PciHost.Present;
}

BOOLEAN
NTAPI
HalpLa64GetPciResource(
    _Out_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource)
{
    if (!HalpLa64PciHost.EcamMapping || !Resource)
        return FALSE;
    Resource->Type = CmResourceTypeMemory;
    Resource->ShareDisposition = CmResourceShareDeviceExclusive;
    Resource->Flags = CM_RESOURCE_MEMORY_READ_WRITE;
    Resource->u.Memory.Start.QuadPart = (LONGLONG)HalpLa64PciHost.EcamBase;
    Resource->u.Memory.Length = (ULONG)HalpLa64PciHost.EcamSize;
    return TRUE;
}

BOOLEAN
NTAPI
HalQueryPciRoutedInterrupt(
    _In_ ULONG Segment,
    _In_ ULONG Bus,
    _In_ ULONG Device,
    _In_ ULONG Function,
    _In_ ULONG Pin,
    _Out_ PULONG Gsi)
{
    /* QA612N0 PCI0._PRT, validated by HalpLa64MatchPciFirmware before the platform bus starts. */
    static const UCHAR Qa612Gsi[32][4] =
    {
        [ 3] = {76, 78, 0, 0},
        [ 4] = {113, 112, 0, 0},
        [ 5] = {115, 114, 0, 0},
        [ 6] = {93, 92, 87, 74},
        [ 7] = {122, 0, 0, 0},
        [ 8] = {80, 81, 82, 0},
        [ 9] = {96, 96, 96, 96},
        [10] = {97, 97, 97, 97},
        [11] = {98, 98, 98, 98},
        [12] = {99, 99, 99, 99},
        [13] = {100, 100, 100, 100},
        [14] = {101, 101, 101, 101},
        [15] = {104, 104, 104, 104},
        [16] = {105, 105, 105, 105},
        [17] = {106, 106, 106, 106},
        [18] = {107, 107, 107, 107},
        [19] = {102, 102, 102, 102},
        [20] = {103, 103, 103, 103},
        [23] = {83, 0, 0, 0},
        [24] = {67, 0, 0, 0},
        [25] = {86, 0, 0, 0},
    };
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;

    if (!Gsi || !Host->Present || Segment != Host->Segment || Bus != Host->FirstBus ||
        Device >= 32 || Function >= 8 || Pin < 1 || Pin > 4)
        return FALSE;
    if (Host->Cfg1)
    {
        if (!Qa612Gsi[Device][Pin - 1])
            return FALSE;
        *Gsi = Qa612Gsi[Device][Pin - 1];
    }
    else
    {
        *Gsi = Host->IntxBase + ((Device + Pin - 1) & 3);
    }
    return TRUE;
}

/* PCIe MSI is supported and delivered by the PCH-MSI window. Shutdown is not
 * negotiated in this HAL, so the OSC controls are reported as granted. */
BOOLEAN
NTAPI
HalQueryPciMsiSupport(
    _In_ ULONG Segment,
    _In_ UCHAR Bus,
    _Out_opt_ PBOOLEAN Supported,
    _Out_opt_ PULONG OscStatusFlags,
    _Out_opt_ PULONG OscControlGranted,
    _Out_opt_ PUSHORT EffectiveSegment,
    _Out_opt_ PULONG OscMaskedControls)
{
    UNREFERENCED_PARAMETER(Bus);
    if (Supported)
        *Supported = (HalpLa64Platform.PchMsiBase != 0);
    if (OscStatusFlags)
        *OscStatusFlags = 0;
    if (OscControlGranted)
        *OscControlGranted = 0;
    if (EffectiveSegment)
        *EffectiveSegment = (USHORT)Segment;
    if (OscMaskedControls)
        *OscMaskedControls = 0;
    return TRUE;
}

static
BOOLEAN
HalpLa64PciBusMatches(
    _In_ const HALP_LA64_PCI_HOST *Host,
    _In_ ULONG BusNumber)
{
    ULONG Bus = BusNumber & 0xFF;

    return (BusNumber >> 8) == Host->Segment &&
           Bus >= Host->FirstBus && Bus <= Host->LastBus;
}

BOOLEAN
NTAPI
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;
    ULONG64 Address;

    if (!AddressSpace || !TranslatedAddress || *AddressSpace > 1 ||
        BusAddress.QuadPart < 0)
        return FALSE;

    Address = (ULONG64)BusAddress.QuadPart;
    if (InterfaceType == Internal && BusNumber == 0 && *AddressSpace == 0 &&
        Address < HalpLa64PhysicalLimit)
    {
        *TranslatedAddress = BusAddress;
        return TRUE;
    }
    if (InterfaceType != PCIBus || !Host->Present ||
        !HalpLa64PciBusMatches(Host, BusNumber))
        return FALSE;

    if (*AddressSpace == 1)
    {
        /* Bus I/O ports are memory-mapped on this machine. */
        if (Address < Host->IoBase || Address - Host->IoBase >= Host->IoSize)
            return FALSE;
        TranslatedAddress->QuadPart = (LONGLONG)(Host->IoMapping +
                                                 (Address - Host->IoBase));
        *AddressSpace = 0;
        return TRUE;
    }
    if ((Address < Host->MemoryBase || Address - Host->MemoryBase >= Host->MemorySize) &&
        (Address < HalpLa64Platform.PciHighMemoryBase ||
         Address - HalpLa64Platform.PciHighMemoryBase >= HalpLa64Platform.PciHighMemoryLength))
        return FALSE;
    if (Host->Cfg1)
        Address |= Host->EcamBase & ~((1ULL << 40) - 1);
    TranslatedAddress->QuadPart = (LONGLONG)Address;
    return TRUE;
}

/* Clamp the driver's requested resources to what the bridge decodes. A driver
 * that asks for a window outside the host bridge's apertures would otherwise be
 * handed an address that no device can reach. */
static
VOID
HalpLa64ClampToWindow(
    _Inout_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONG AddressSpace,
    _In_ ULONG64 Base,
    _In_ ULONG64 Size)
{
    ULONG64 Minimum, Maximum;

    if (Descriptor->Type != CmResourceTypeMemory &&
        Descriptor->Type != CmResourceTypeMemoryLarge &&
        Descriptor->Type != CmResourceTypePort)
        return;
    if (Descriptor->Type == CmResourceTypePort && AddressSpace != 1)
        return;
    if (Descriptor->Type != CmResourceTypePort && AddressSpace != 0)
        return;

    Minimum = (ULONG64)Descriptor->u.Memory.MinimumAddress.QuadPart;
    Maximum = (ULONG64)Descriptor->u.Memory.MaximumAddress.QuadPart;
    if (Minimum < Base)
    {
        Minimum = Base;
        Descriptor->u.Memory.MinimumAddress.QuadPart = (LONGLONG)Minimum;
    }
    if (Maximum > Base + Size - 1)
    {
        Maximum = Base + Size - 1;
        Descriptor->u.Memory.MaximumAddress.QuadPart = (LONGLONG)Maximum;
    }
    if (Minimum > Maximum)
    {
        /* The request cannot be satisfied inside the bridge's window. */
        Descriptor->u.Memory.MinimumAddress.QuadPart = 0;
        Descriptor->u.Memory.MaximumAddress.QuadPart = 0;
    }
}

NTSTATUS
NTAPI
HalAdjustResourceList(
    _Inout_ PIO_RESOURCE_REQUIREMENTS_LIST *ResourceList)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_LIST Alternative;
    ULONG Index, Remaining, Count;

    if (!ResourceList || !*ResourceList)
        return STATUS_INVALID_PARAMETER;
    List = *ResourceList;
    if (List->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0]))
        return STATUS_INVALID_PARAMETER;
    if (!Host->Present || List->InterfaceType != PCIBus)
        return STATUS_SUCCESS;

    Remaining = List->ListSize - FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0]);
    Alternative = List->List;
    for (Index = 0; Index < List->AlternativeLists; ++Index)
    {
        if (Remaining < FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors[0]))
            return STATUS_INVALID_PARAMETER;
        Remaining -= FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors[0]);
        if (Alternative->Count > Remaining / sizeof(IO_RESOURCE_DESCRIPTOR))
            return STATUS_INVALID_PARAMETER;
        Remaining -= Alternative->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
        for (Count = 0; Count < Alternative->Count; ++Count)
        {
            PIO_RESOURCE_DESCRIPTOR Descriptor = &Alternative->Descriptors[Count];

            if (Descriptor->Type == CmResourceTypePort)
                HalpLa64ClampToWindow(Descriptor, 1, Host->IoBase, Host->IoSize);
            else if (Descriptor->Type == CmResourceTypeMemory || Descriptor->Type == CmResourceTypeMemoryLarge)
            {
                if (HalpLa64Platform.PciHighMemoryLength &&
                    (ULONG64)Descriptor->u.Memory.MinimumAddress.QuadPart >= Host->MemoryBase + Host->MemorySize)
                    HalpLa64ClampToWindow(Descriptor, 0, HalpLa64Platform.PciHighMemoryBase,
                                          HalpLa64Platform.PciHighMemoryLength);
                else
                    HalpLa64ClampToWindow(Descriptor, 0, Host->MemoryBase, Host->MemorySize);
            }
        }
        Alternative = (PIO_RESOURCE_LIST)&Alternative->Descriptors[Alternative->Count];
    }
    return STATUS_SUCCESS;
}

static
ULONG
HalpLa64AccessPciConfig(
    _In_ BOOLEAN Write,
    _In_ BOOLEAN Lock,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Inout_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;
    PCI_SLOT_NUMBER Slot;
    PUCHAR Bytes = Buffer;
    volatile UCHAR *Config;
    KIRQL OldIrql = PASSIVE_LEVEL;
    ULONG Base, Done = 0;

    Slot.u.AsULONG = SlotNumber;
    if (!Buffer || !Length || !Host->EcamMapping || Slot.u.bits.Reserved ||
        Offset >= HALP_LA64_PCI_CONFIG_SIZE || !HalpLa64PciBusMatches(Host, BusNumber))
        return 0;

    BusNumber &= 0xFF;
    if (Host->Cfg1)
    {
        if (BusNumber == Host->FirstBus && Slot.u.bits.DeviceNumber >= 9 &&
            Slot.u.bits.DeviceNumber <= 20 && Slot.u.bits.FunctionNumber)
            return 0;
        Base = (Slot.u.bits.DeviceNumber << 11) | (Slot.u.bits.FunctionNumber << 8);
        if (BusNumber != Host->FirstBus)
            Base |= (1UL << 28) | (BusNumber << 16);
    }
    else
    {
        Base = ((BusNumber - Host->FirstBus) << 20) |
               (Slot.u.bits.DeviceNumber << 15) | (Slot.u.bits.FunctionNumber << 12);
    }
    Length = min(Length, HALP_LA64_PCI_CONFIG_SIZE - Offset);

    if (Lock)
    {
        KeRaiseIrql(HIGH_LEVEL, &OldIrql);
        KeAcquireSpinLockAtDpcLevel(&Host->Lock);
    }
    __asm__ __volatile__("dbar 0" ::: "memory");

    while (Done < Length)
    {
        ULONG Width = 1, Value = 0, Index;
        ULONG Register = Offset + Done;

        if (Host->Cfg1)
            Register = (Register & 0xFF) | ((Register & 0xF00) << 16);
        Config = Host->EcamMapping + Base + Register;

        if (!((Offset + Done) & 3) && Length - Done >= 4)
            Width = 4;
        else if (!((Offset + Done) & 1) && Length - Done >= 2)
            Width = 2;
        if (Write)
        {
            for (Index = 0; Index < Width; ++Index)
                Value |= (ULONG)Bytes[Done + Index] << (Index * 8);
            if (Width == 4)
                *(volatile ULONG *)Config = Value;
            else if (Width == 2)
                *(volatile USHORT *)Config = (USHORT)Value;
            else
                *Config = (UCHAR)Value;
        }
        else
        {
            if (Width == 4)
                Value = *(volatile ULONG *)Config;
            else if (Width == 2)
                Value = *(volatile USHORT *)Config;
            else
                Value = *Config;
            for (Index = 0; Index < Width; ++Index)
                Bytes[Done + Index] = (UCHAR)(Value >> (Index * 8));
        }
        Done += Width;
    }
    __asm__ __volatile__("dbar 0" ::: "memory");
    if (Lock)
    {
        KeReleaseSpinLockFromDpcLevel(&Host->Lock);
        KeLowerIrql(OldIrql);
    }
    return Done;
}

ULONG
NTAPI
HalpKdReadPciConfig(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    /* The debugger reads with the other processors frozen at an IRQL at which
     * the lock cannot be taken. A frozen processor may hold it: never wait. */
    if (!HalpLa64PciHost.Present || !KeTestSpinLock(&HalpLa64PciHost.Lock))
        return MAXULONG;
    return HalpLa64AccessPciConfig(FALSE, FALSE, BusNumber, SlotNumber, Buffer,
                                   Offset, Length);
}

ULONG
NTAPI
HalGetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (BusDataType != PCIConfiguration)
        return 0;
    return HalpLa64AccessPciConfig(FALSE, TRUE, BusNumber, SlotNumber, Buffer,
                                   Offset, Length);
}

ULONG
NTAPI
HalGetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_ PVOID Buffer,
    _In_ ULONG Length)
{
    return HalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0,
                                 Length);
}

ULONG
NTAPI
HalSetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (BusDataType != PCIConfiguration)
        return 0;
    return HalpLa64AccessPciConfig(TRUE, TRUE, BusNumber, SlotNumber, Buffer,
                                   Offset, Length);
}

ULONG
NTAPI
HalSetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_ PVOID Buffer,
    _In_ ULONG Length)
{
    return HalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0,
                                 Length);
}

/* ---------------------------------------------------------------------------
 * Port I/O
 *
 * There is no x86 port space: a port address is a bus I/O address decoded by
 * the host bridge and reached as MMIO. Ports outside the window decode to
 * nothing, so reads return all ones, the value an absent x86 device returns.
 * ------------------------------------------------------------------------ */

static
BOOLEAN
HalpLa64PortAddress(
    _In_ ULONG_PTR Port,
    _Out_ PVOID *Address)
{
    HALP_LA64_PCI_HOST *Host = &HalpLa64PciHost;

    if (!Host->Present || Port < Host->IoBase || Port - Host->IoBase >= Host->IoSize)
        return FALSE;
    *Address = (PVOID)(ULONG_PTR)(HalpLa64UncachedBase |
                                  (Host->IoMapping + (Port - Host->IoBase)));
    return TRUE;
}

#undef READ_PORT_UCHAR
#undef READ_PORT_USHORT
#undef READ_PORT_ULONG
#undef WRITE_PORT_UCHAR
#undef WRITE_PORT_USHORT
#undef WRITE_PORT_ULONG

UCHAR
NTAPI
READ_PORT_UCHAR(
    _In_ PUCHAR Port)
{
    PVOID Address;

    if (!HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        return 0xFF;
    return READ_REGISTER_UCHAR((volatile UCHAR *)Address);
}

USHORT
NTAPI
READ_PORT_USHORT(
    _In_ PUSHORT Port)
{
    PVOID Address;

    if (!HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        return 0xFFFF;
    return READ_REGISTER_USHORT((volatile USHORT *)Address);
}

ULONG
NTAPI
READ_PORT_ULONG(
    _In_ PULONG Port)
{
    PVOID Address;

    if (!HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        return 0xFFFFFFFF;
    return READ_REGISTER_ULONG((volatile ULONG *)Address);
}

VOID
NTAPI
WRITE_PORT_UCHAR(
    _In_ PUCHAR Port,
    _In_ UCHAR Value)
{
    PVOID Address;

    if (HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        WRITE_REGISTER_UCHAR((volatile UCHAR *)Address, Value);
}

VOID
NTAPI
WRITE_PORT_USHORT(
    _In_ PUSHORT Port,
    _In_ USHORT Value)
{
    PVOID Address;

    if (HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        WRITE_REGISTER_USHORT((volatile USHORT *)Address, Value);
}

VOID
NTAPI
WRITE_PORT_ULONG(
    _In_ PULONG Port,
    _In_ ULONG Value)
{
    PVOID Address;

    if (HalpLa64PortAddress((ULONG_PTR)Port, &Address))
        WRITE_REGISTER_ULONG((volatile ULONG *)Address, Value);
}

VOID
NTAPI
READ_PORT_BUFFER_UCHAR(
    _In_ PUCHAR Port,
    _Out_writes_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_PORT_UCHAR(Port);
}

VOID
NTAPI
READ_PORT_BUFFER_USHORT(
    _In_ PUSHORT Port,
    _Out_writes_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_PORT_USHORT(Port);
}

VOID
NTAPI
READ_PORT_BUFFER_ULONG(
    _In_ PULONG Port,
    _Out_writes_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_PORT_ULONG(Port);
}

VOID
NTAPI
WRITE_PORT_BUFFER_UCHAR(
    _In_ PUCHAR Port,
    _In_reads_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        WRITE_PORT_UCHAR(Port, *Buffer++);
}

VOID
NTAPI
WRITE_PORT_BUFFER_USHORT(
    _In_ PUSHORT Port,
    _In_reads_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        WRITE_PORT_USHORT(Port, *Buffer++);
}

VOID
NTAPI
WRITE_PORT_BUFFER_ULONG(
    _In_ PULONG Port,
    _In_reads_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    while (Count--)
        WRITE_PORT_ULONG(Port, *Buffer++);
}
