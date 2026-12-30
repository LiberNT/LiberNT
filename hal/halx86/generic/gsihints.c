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
#define HALP_GSI_DEVICE_ACTIVE_HIGH 0x02
#define HALP_GSI_DEVICE_LEVEL 0x04
#define HALP_GSI_DEVICE_EDGE 0x08
#define HALP_GSI_DEVICE_POLARITY (HALP_GSI_DEVICE_ACTIVE_LOW | HALP_GSI_DEVICE_ACTIVE_HIGH)
#define HALP_GSI_DEVICE_TRIGGER (HALP_GSI_DEVICE_LEVEL | HALP_GSI_DEVICE_EDGE)

static CHAR HalpGsiDeviceFlags[HALP_GSI_HINT_SLOTS];

VOID
NTAPI
HalpSetAcpiInterruptShape(
    _In_ ULONG Gsi,
    _In_ UCHAR Polarity,
    _In_ UCHAR TriggerMode)
{
    CHAR Flags, Previous;

    ASSERT(Polarity == HAL_ACPI_POLARITY_HIGH || Polarity == HAL_ACPI_POLARITY_LOW || Polarity == HAL_ACPI_POLARITY_BOTH);
    ASSERT(TriggerMode == HAL_ACPI_TRIGGER_EDGE || TriggerMode == HAL_ACPI_TRIGGER_LEVEL);

    if (Gsi >= HALP_GSI_HINT_SLOTS)
    {
        DPRINT1("HalpSetAcpiInterruptShape: GSI %lu out of range\n", Gsi);
        return;
    }

    Flags = TriggerMode == HAL_ACPI_TRIGGER_LEVEL ? HALP_GSI_DEVICE_LEVEL : HALP_GSI_DEVICE_EDGE;
    if (Polarity == HAL_ACPI_POLARITY_LOW)
        Flags |= HALP_GSI_DEVICE_ACTIVE_LOW;
    else if (Polarity == HAL_ACPI_POLARITY_HIGH)
        Flags |= HALP_GSI_DEVICE_ACTIVE_HIGH;
    else
        Flags |= HALP_GSI_DEVICE_POLARITY;

    /* Requirements include unselected alternatives, so a conflict rules out a device hint for this boot. */
    Previous = InterlockedOr8(&HalpGsiDeviceFlags[Gsi], Flags);
    ASSERT(!Previous || (Previous & HALP_GSI_DEVICE_POLARITY));
    ASSERT(!Previous || (Previous & HALP_GSI_DEVICE_TRIGGER));
    DBG_UNREFERENCED_LOCAL_VARIABLE(Previous);
}

BOOLEAN
NTAPI
HalpQueryAcpiDeviceRteHints(
    _In_ ULONG Gsi,
    _Out_ PBOOLEAN ActiveLow,
    _Out_ PBOOLEAN LevelTriggered)
{
    CHAR Flags;

    if (Gsi >= HALP_GSI_HINT_SLOTS)
        return FALSE;

    Flags = ReadAcquire8(&HalpGsiDeviceFlags[Gsi]);
    if (!Flags || (Flags & HALP_GSI_DEVICE_POLARITY) == HALP_GSI_DEVICE_POLARITY ||
        (Flags & HALP_GSI_DEVICE_TRIGGER) == HALP_GSI_DEVICE_TRIGGER)
    {
        return FALSE;
    }

    ASSERT(Flags & HALP_GSI_DEVICE_POLARITY);
    ASSERT(Flags & HALP_GSI_DEVICE_TRIGGER);

    *ActiveLow = (Flags & HALP_GSI_DEVICE_ACTIVE_LOW) != 0;
    *LevelTriggered = (Flags & HALP_GSI_DEVICE_LEVEL) != 0;
    return TRUE;
}
