/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register layout of EHCI hosts with an integrated transaction translator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* HCCPARAMS: the registers for link power management, and with them another place for the mode and the speed */
#define EHCI_HCC_LINK_POWER_MANAGEMENT 0x00020000

#define EHCI_TDI_USBMODE 0x68
#define EHCI_TDI_LPM_USBMODE 0xC8
#define EHCI_TDI_USBMODE_HOST 3

#define EHCI_TDI_LPM_HOSTPC 0x84
#define EHCI_TDI_HOSTPC_SPEED_SHIFT 25
#define EHCI_TDI_PORTSC_SPEED_SHIFT 26
#define EHCI_TDI_PORTSC_SPEED_MASK 3
#define EHCI_TDI_PORT_SPEED_FULL 0
#define EHCI_TDI_PORT_SPEED_LOW 1
#define EHCI_TDI_PORT_SPEED_HIGH 2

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
