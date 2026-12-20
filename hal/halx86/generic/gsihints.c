/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     MADT interrupt source override hints for IOAPIC RTE programming
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <hal.h>
#include <libernt/hal/acpi_pci.h>
#define NDEBUG
#include <debug.h>

/* MADT interrupt-source-override IntiFlags per GSI, filled by the ACPI MADT
   parser; HAL variants without that parser leave it empty. */
#define HALP_GSI_HINT_SLOTS HAL_ACPI_MAX_GSI_PINS
#define HALP_GSI_HINT_VALID 0x80

static UCHAR HalpGsiOverrideFlags[HALP_GSI_HINT_SLOTS];

VOID
NTAPI
HalpRegisterInterruptOverride(
    _In_ ULONG SourceIrq,
    _In_ ULONG GlobalIrq,
    _In_ USHORT IntiFlags)
{
    UNREFERENCED_PARAMETER(SourceIrq);

    if (GlobalIrq >= HALP_GSI_HINT_SLOTS)
    {
        DPRINT1("HalpRegisterInterruptOverride: GSI %lu out of range\n", GlobalIrq);
        return;
    }

    HalpGsiOverrideFlags[GlobalIrq] = HALP_GSI_HINT_VALID | (UCHAR)(IntiFlags & 0x0F);
}

BOOLEAN
NTAPI
HalpQueryMadtRteHints(
    _In_ ULONG Gsi,
    _Out_ PBOOLEAN ActiveLow,
    _Out_ PBOOLEAN LevelTriggered)
{
    UCHAR Flags;

    if (Gsi >= HALP_GSI_HINT_SLOTS)
        return FALSE;

    Flags = HalpGsiOverrideFlags[Gsi];
    if (!(Flags & HALP_GSI_HINT_VALID))
        return FALSE;

    /* IntiFlags bits 0-1 polarity, 2-3 trigger; overrides are ISA-only, so
       "conforms" (00) resolves to high/edge */
    *ActiveLow = ((Flags & 0x03) == 0x03);
    *LevelTriggered = (((Flags >> 2) & 0x03) == 0x03);
    return TRUE;
}

#define HALP_GSI_DEVICE_ACTIVE_LOW 0x01
#define HALP_GSI_DEVICE_LEVEL 0x02

static UCHAR HalpGsiDeviceFlags[HALP_GSI_HINT_SLOTS];

VOID
NTAPI
HalpSetAcpiInterruptShape(
    _In_ ULONG Gsi,
    _In_ UCHAR Polarity,
    _In_ UCHAR TriggerMode)
{
    UCHAR Flags = HALP_GSI_HINT_VALID;

    ASSERT(Polarity == HAL_ACPI_POLARITY_HIGH || Polarity == HAL_ACPI_POLARITY_LOW || Polarity == HAL_ACPI_POLARITY_BOTH);
    ASSERT(TriggerMode == HAL_ACPI_TRIGGER_EDGE || TriggerMode == HAL_ACPI_TRIGGER_LEVEL);

    if (Gsi >= HALP_GSI_HINT_SLOTS)
    {
        DPRINT1("HalpSetAcpiInterruptShape: GSI %lu out of range\n", Gsi);
        return;
    }

    /* TODO: an ActiveBoth interrupt has no IOAPIC polarity; its line keeps the trigger-mode convention */
    if (Polarity == HAL_ACPI_POLARITY_BOTH)
        return;

    if (Polarity == HAL_ACPI_POLARITY_LOW)
        Flags |= HALP_GSI_DEVICE_ACTIVE_LOW;
    if (TriggerMode == HAL_ACPI_TRIGGER_LEVEL)
        Flags |= HALP_GSI_DEVICE_LEVEL;
    WriteUCharRelease(&HalpGsiDeviceFlags[Gsi], Flags);
}

BOOLEAN
NTAPI
HalpQueryAcpiDeviceRteHints(
    _In_ ULONG Gsi,
    _Out_ PBOOLEAN ActiveLow,
    _Out_ PBOOLEAN LevelTriggered)
{
    UCHAR Flags;

    if (Gsi >= HALP_GSI_HINT_SLOTS)
        return FALSE;

    Flags = ReadUCharAcquire(&HalpGsiDeviceFlags[Gsi]);
    if (!(Flags & HALP_GSI_HINT_VALID))
        return FALSE;

    *ActiveLow = (Flags & HALP_GSI_DEVICE_ACTIVE_LOW) != 0;
    *LevelTriggered = (Flags & HALP_GSI_DEVICE_LEVEL) != 0;
    return TRUE;
}
