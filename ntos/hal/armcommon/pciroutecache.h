/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Cache of the PCI interrupt routes that the ACPI driver answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN
HalpArm64QueryPciRouteCached(
    _In_ USHORT Segment,
    _In_ UCHAR Bus,
    _In_ UCHAR Device,
    _In_ UCHAR Function,
    _In_ UCHAR Pin,
    _Out_ PULONG Gsi,
    _Out_ PUCHAR Polarity,
    _Out_ PUCHAR Trigger);
