/*
 * PROJECT:         LiberNT HAL
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * FILE:            hal/halarm64/include/halacpip.h
 * PURPOSE:         ARM64 ACPI HAL private definitions
 */

#pragma once

#include <halacpi.h>
#include "../../generic/pci/ecam.h"
#include "../../generic/pci/roots.h"

#define ACPI_GAS_SYSTEM_MEMORY 0
#define ACPI_GAS_SYSTEM_IO     1

extern BOOLEAN HalpPmTimerInitialized;
extern GEN_ADDR HalpPm1EventBlocks[2];
extern GEN_ADDR HalpPm1ControlBlocks[2];
extern GEN_ADDR HalpPm2ControlBlock;
extern GEN_ADDR HalpGeneralPurposeBlocks[2];
extern BOOLEAN HalpPm1EventBlockValid[2];
extern BOOLEAN HalpPm1ControlBlockValid[2];
extern BOOLEAN HalpPm2ControlBlockValid;
extern BOOLEAN HalpGeneralPurposeBlockValid[2];

extern ULONG HalpPmTimerMask;

BOOLEAN
NTAPI
HalpArm64AccessPciConfigSpace(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length
    );

BOOLEAN
NTAPI
HalpArm64HasPciConfigSpaceBackend(
    VOID
    );

BOOLEAN
HalpAcpiReadRegister(
    _In_ const GEN_ADDR *Gas,
    _Out_ ULONG *Value);

BOOLEAN
HalpAcpiWriteRegister(
    _In_ const GEN_ADDR *Gas,
    _In_ ULONG Value);

/* EOF */
