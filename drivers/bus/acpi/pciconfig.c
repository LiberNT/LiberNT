/*
 * PROJECT:     LiberNT ACPI bus driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Transfer PCI_Config operation region fields through the HAL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include <libernt/hal/pciconfig.h>
#include <debug.h>

static
ACPI_STATUS
AcpiTransferPciConfig(
    _In_ ACPI_PCI_ID *Id,
    _In_ UINT32 Reg,
    _Inout_ UINT64 *Value,
    _In_ UINT32 Width,
    _In_ BOOLEAN Write)
{
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Bytes, Transferred;
    USHORT Vendor;
    BOOLEAN Present;

    if (!Id || !Value || Id->Bus > MAXUCHAR || Id->Device >= PCI_MAX_DEVICES || Id->Function >= PCI_MAX_FUNCTION)
        return AE_BAD_PARAMETER;
    if (Width != 8 && Width != 16 && Width != 32 && Width != 64)
        return AE_BAD_PARAMETER;

    Bytes = Width / 8;
    if (Reg > PCI_EXTENDED_CONFIG_LENGTH - Bytes)
        return AE_BAD_PARAMETER;

    Slot.u.bits.DeviceNumber = Id->Device;
    Slot.u.bits.FunctionNumber = Id->Function;
    ASSERT(Slot.u.bits.DeviceNumber == Id->Device);
    ASSERT(Slot.u.bits.FunctionNumber == Id->Function);
    ASSERT(Bytes <= sizeof(*Value));

    Transferred = PciHalReadConfig(Id->Segment, Id->Bus, Slot.u.AsULONG, &Vendor, 0, sizeof(Vendor));
    Present = Transferred == sizeof(Vendor) && Vendor != PCI_INVALID_VENDORID && Vendor != 0;
    if (Write)
    {
        if (!Present)
            return AE_OK;
        Transferred = PciHalWriteConfig(Id->Segment, Id->Bus, Slot.u.AsULONG, Value, Reg, Bytes);
        return Transferred == Bytes ? AE_OK : AE_ERROR;
    }

    *Value = 0;
    if (!Present || PciHalReadConfig(Id->Segment, Id->Bus, Slot.u.AsULONG, Value, Reg, Bytes) != Bytes)
        RtlFillMemory(Value, Bytes, 0xff);
    return AE_OK;
}

ACPI_STATUS
AcpiOsReadPciConfiguration(ACPI_PCI_ID *Id, UINT32 Reg, UINT64 *Value, UINT32 Width)
{
    return AcpiTransferPciConfig(Id, Reg, Value, Width, FALSE);
}

ACPI_STATUS
AcpiOsWritePciConfiguration(ACPI_PCI_ID *Id, UINT32 Reg, UINT64 Value, UINT32 Width)
{
    return AcpiTransferPciConfig(Id, Reg, &Value, Width, TRUE);
}
