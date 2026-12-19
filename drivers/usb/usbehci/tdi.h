/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register layout of EHCI hosts with an integrated transaction translator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

FORCEINLINE
BOOLEAN
EHCI_TdiHasHostPc(
    _In_ ULONG CapParameters)
{
    return (CapParameters & EHCI_HCC_LINK_POWER_MANAGEMENT) != 0;
}

FORCEINLINE
ULONG
EHCI_TdiUsbModeOffset(
    _In_ BOOLEAN HasHostPc)
{
    return HasHostPc ? EHCI_TDI_LPM_USBMODE : EHCI_TDI_USBMODE;
}

FORCEINLINE
ULONG
EHCI_TdiPortSpeed(
    _In_ BOOLEAN HasHostPc,
    _In_ ULONG PortSC,
    _In_ ULONG HostPc)
{
    if (HasHostPc)
        return (HostPc >> EHCI_TDI_HOSTPC_SPEED_SHIFT) & EHCI_TDI_PORTSC_SPEED_MASK;

    return (PortSC >> EHCI_TDI_PORTSC_SPEED_SHIFT) & EHCI_TDI_PORTSC_SPEED_MASK;
}
