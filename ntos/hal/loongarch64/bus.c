/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Bus data, address translation and memory-mapped port access
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/halfuncs.h>
#include <libernt/hal/acpi_pci.h>
#include "halp.h"

#define LA_ECAM_BUS_SIZE (1UL << 20)
#define LA_ECAM_FUNCTION_SIZE 0x1000

static PVOID HalpLaEcamBus[256];
static HAL_ACPI_PCI_ROOT_INFO HalpLaPciRoot;
static BOOLEAN HalpLaPciRootPresent;
static PHAL_ACPI_PCI_ROUTE_QUERY HalpLaPciRouteQuery;

BOOLEAN
NTAPI
HalpLaGetPciBusRange(_Out_ PULONG FirstBus, _Out_ PULONG LastBus)
{
    *FirstBus = HalpLaPlatform.StartBus;
    *LastBus = HalpLaPlatform.EndBus;
    return HalpLaPlatform.EcamPresent;
}

BOOLEAN
HalpLaPciDmaCoherent(VOID)
{
    ULONG_PTR Word = 3, Value;

    __asm__ __volatile__("cpucfg %0, %1" : "=r"(Value) : "r"(Word));
    return (Value & 1) != 0;
}

static
PUCHAR
HalpLaMapEcamFunction(_In_ ULONG BusNumber, _In_ ULONG SlotNumber)
{
    PCI_SLOT_NUMBER Slot;
    PHYSICAL_ADDRESS Physical;
    PVOID Bus, Previous;

    if (!HalpLaPlatform.EcamPresent || BusNumber < HalpLaPlatform.StartBus ||
        BusNumber > HalpLaPlatform.EndBus)
        return NULL;
    Slot.u.AsULONG = SlotNumber;
    Bus = HalpLaEcamBus[BusNumber];
    if (!Bus)
    {
        if (KeGetCurrentIrql() > DISPATCH_LEVEL)
            return NULL;
        Physical.QuadPart = (LONGLONG)(HalpLaPlatform.EcamBase +
                                       (ULONG64)(BusNumber - HalpLaPlatform.StartBus) * LA_ECAM_BUS_SIZE);
        Bus = MmMapIoSpace(Physical, LA_ECAM_BUS_SIZE, MmNonCached);
        if (!Bus)
            return NULL;
        Previous = InterlockedCompareExchangePointer(&HalpLaEcamBus[BusNumber], Bus, NULL);
        if (Previous)
        {
            MmUnmapIoSpace(Bus, LA_ECAM_BUS_SIZE);
            Bus = Previous;
        }
    }
    return (PUCHAR)Bus + ((Slot.u.bits.DeviceNumber << 3) | Slot.u.bits.FunctionNumber) * LA_ECAM_FUNCTION_SIZE;
}

static
ULONG
HalpLaAccessBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Inout_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ BOOLEAN Write)
{
    PUCHAR Config, Data = Buffer;
    ULONG Done = 0, Width;

    if (BusDataType != PCIConfiguration || !Buffer || Offset >= LA_ECAM_FUNCTION_SIZE)
        return 0;
    Config = HalpLaMapEcamFunction(BusNumber, SlotNumber);
    if (!Config)
        return 0;
    Length = min(Length, LA_ECAM_FUNCTION_SIZE - Offset);
    while (Done < Length)
    {
        ULONG At = Offset + Done;

        if (!(At & 3) && Length - Done >= 4)
            Width = 4;
        else if (!(At & 1) && Length - Done >= 2)
            Width = 2;
        else
            Width = 1;
        if (Write)
        {
            if (Width == 4)
            {
                ULONG Value;
                RtlCopyMemory(&Value, Data + Done, 4);
                WRITE_REGISTER_ULONG((PULONG)(Config + At), Value);
            }
            else if (Width == 2)
            {
                USHORT Value;
                RtlCopyMemory(&Value, Data + Done, 2);
                WRITE_REGISTER_USHORT((PUSHORT)(Config + At), Value);
            }
            else
            {
                WRITE_REGISTER_UCHAR(Config + At, Data[Done]);
            }
        }
        else
        {
            if (Width == 4)
            {
                ULONG Value = READ_REGISTER_ULONG((PULONG)(Config + At));
                RtlCopyMemory(Data + Done, &Value, 4);
            }
            else if (Width == 2)
            {
                USHORT Value = READ_REGISTER_USHORT((PUSHORT)(Config + At));
                RtlCopyMemory(Data + Done, &Value, 2);
            }
            else
            {
                Data[Done] = READ_REGISTER_UCHAR(Config + At);
            }
        }
        Done += Width;
    }
    return Done;
}

ULONG
NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber,
                      PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalpLaAccessBusData(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length, FALSE);
}

ULONG
NTAPI
HalGetBusData(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Length)
{
    return HalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}

ULONG
NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber,
                      PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalpLaAccessBusData(BusDataType, BusNumber, SlotNumber, Buffer, Offset, Length, TRUE);
}

ULONG
NTAPI
HalSetBusData(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Length)
{
    return HalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}

ULONG
NTAPI
HalpKdReadPciConfig(ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return HalpLaAccessBusData(PCIConfiguration, BusNumber, SlotNumber, Buffer, Offset, Length, FALSE);
}

static
BOOLEAN
HalpLaTranslateWindow(
    _In_ const HAL_ACPI_PCI_WINDOW *Window,
    _In_ ULONGLONG Address,
    _Out_ PULONGLONG Translated)
{
    if (!Window->Present || Address < Window->Base || Address > Window->Limit)
        return FALSE;
    *Translated = Address + (Window->HasTranslation ? Window->Translation : 0);
    return TRUE;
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
    ULONGLONG Address = (ULONGLONG)BusAddress.QuadPart, Translated;

    if (!AddressSpace || !TranslatedAddress || (*AddressSpace != 0 && *AddressSpace != 1))
        return FALSE;
    if (InterfaceType == PCIBus && HalpLaPciRootPresent &&
        (!HalpLaPciRoot.BusRangePresent ||
         (BusNumber >= HalpLaPciRoot.BusStart && BusNumber <= HalpLaPciRoot.BusEnd)))
    {
        if (*AddressSpace == 1)
        {
            if (!HalpLaTranslateWindow(&HalpLaPciRoot.IoWindow, Address, &Translated))
                return FALSE;
        }
        else if (!HalpLaTranslateWindow(&HalpLaPciRoot.MemoryWindow, Address, &Translated) &&
                 !HalpLaTranslateWindow(&HalpLaPciRoot.PrefetchWindow, Address, &Translated))
        {
            Translated = Address;
        }
        *AddressSpace = 0;
        TranslatedAddress->QuadPart = (LONGLONG)Translated;
        return TRUE;
    }
    if ((InterfaceType != Internal && InterfaceType != PCIBus) || *AddressSpace != 0 ||
        BusAddress.QuadPart < 0)
        return FALSE;
    *TranslatedAddress = BusAddress;
    return TRUE;
}

NTSTATUS
NTAPI
HalAdjustResourceList(_Inout_ PIO_RESOURCE_REQUIREMENTS_LIST *ResourceList)
{
    if (!ResourceList || !*ResourceList)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalAssignSlotResources(PUNICODE_STRING RegistryPath, PUNICODE_STRING DriverClassName,
                       PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT DeviceObject,
                       INTERFACE_TYPE BusType, ULONG BusNumber, ULONG SlotNumber,
                       PCM_RESOURCE_LIST *AllocatedResources)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(DriverClassName);
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(BusType);
    UNREFERENCED_PARAMETER(BusNumber);
    UNREFERENCED_PARAMETER(SlotNumber);
    if (!AllocatedResources)
        return STATUS_INVALID_PARAMETER;
    *AllocatedResources = NULL;
    return STATUS_NOT_SUPPORTED;
}

VOID
NTAPI
HalpConfigurePciRootBridge(_In_ const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    if (!Info || Info->Segment || HalpLaPciRootPresent)
        return;
    HalpLaPciRoot = *Info;
    HalpLaPciRootPresent = TRUE;
}

VOID
NTAPI
HalpRegisterPciRouteQuery(_In_opt_ PHAL_ACPI_PCI_ROUTE_QUERY Provider)
{
    InterlockedExchangePointer((PVOID volatile *)&HalpLaPciRouteQuery, (PVOID)Provider);
}

VOID
NTAPI
HalpSetPciRoutingMap(
    _In_reads_opt_(EntryCount) const HAL_ACPI_PCI_ROUTE_ENTRY *Entries,
    _In_ ULONG EntryCount)
{
    UNREFERENCED_PARAMETER(Entries);
    UNREFERENCED_PARAMETER(EntryCount);
}

VOID
NTAPI
HalpRecordPciMaxGsi(_In_ const HAL_ACPI_PCI_ROUTE_ENTRY *Entry)
{
    UNREFERENCED_PARAMETER(Entry);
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
    PHAL_ACPI_PCI_ROUTE_QUERY Query = HalpLaPciRouteQuery;
    UCHAR Polarity = HAL_ACPI_POLARITY_HIGH, Trigger = HAL_ACPI_TRIGGER_LEVEL;

    if (!Gsi || !Query || Bus > 0xFF || Device > 31 || Function > 7 || Pin < 1 || Pin > 4)
        return FALSE;
    if (!Query(Segment, (UCHAR)Bus, (UCHAR)Device, (UCHAR)Function, (UCHAR)Pin, Gsi, &Polarity, &Trigger) ||
        !HalpLaGsiValid(*Gsi))
        return FALSE;
    HalpLaSetGsiPolarity(*Gsi, Polarity == HAL_ACPI_POLARITY_LOW);
    return TRUE;
}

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
        *Supported = FALSE;
    if (OscStatusFlags)
        *OscStatusFlags = 0;
    if (OscControlGranted)
        *OscControlGranted = 0;
    if (EffectiveSegment)
        *EffectiveSegment = (USHORT)Segment;
    if (OscMaskedControls)
        *OscMaskedControls = 0;
    /* TODO: deliver PCI messages through the PCH MSI controller */
    return FALSE;
}

#undef READ_PORT_UCHAR
#undef READ_PORT_USHORT
#undef READ_PORT_ULONG
#undef WRITE_PORT_UCHAR
#undef WRITE_PORT_USHORT
#undef WRITE_PORT_ULONG

UCHAR NTAPI READ_PORT_UCHAR(PUCHAR Port) { return READ_REGISTER_UCHAR(Port); }
USHORT NTAPI READ_PORT_USHORT(PUSHORT Port) { return READ_REGISTER_USHORT(Port); }
ULONG NTAPI READ_PORT_ULONG(PULONG Port) { return READ_REGISTER_ULONG(Port); }
VOID NTAPI WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value) { WRITE_REGISTER_UCHAR(Port, Value); }
VOID NTAPI WRITE_PORT_USHORT(PUSHORT Port, USHORT Value) { WRITE_REGISTER_USHORT(Port, Value); }
VOID NTAPI WRITE_PORT_ULONG(PULONG Port, ULONG Value) { WRITE_REGISTER_ULONG(Port, Value); }

VOID NTAPI READ_PORT_BUFFER_UCHAR(PUCHAR Port, PUCHAR Buffer, ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_REGISTER_UCHAR(Port);
}

VOID NTAPI READ_PORT_BUFFER_USHORT(PUSHORT Port, PUSHORT Buffer, ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_REGISTER_USHORT(Port);
}

VOID NTAPI READ_PORT_BUFFER_ULONG(PULONG Port, PULONG Buffer, ULONG Count)
{
    while (Count--)
        *Buffer++ = READ_REGISTER_ULONG(Port);
}

VOID NTAPI WRITE_PORT_BUFFER_UCHAR(PUCHAR Port, PUCHAR Buffer, ULONG Count)
{
    while (Count--)
        WRITE_REGISTER_UCHAR(Port, *Buffer++);
}

VOID NTAPI WRITE_PORT_BUFFER_USHORT(PUSHORT Port, PUSHORT Buffer, ULONG Count)
{
    while (Count--)
        WRITE_REGISTER_USHORT(Port, *Buffer++);
}

VOID NTAPI WRITE_PORT_BUFFER_ULONG(PULONG Port, PULONG Buffer, ULONG Count)
{
    while (Count--)
        WRITE_REGISTER_ULONG(Port, *Buffer++);
}
