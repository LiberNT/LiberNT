/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI capabilities and the power state of a function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define PCI_D3HOT_EXIT_MS   10
#define PCI_D3COLD_EXIT_MS  100
#define PCI_PMCSR_STATE     0x0003
#define PCI_PMCSR_STATUS    0x8000

BOOLEAN
LbpFindCapability(PBUS_DEVICE Device, UCHAR Id, PUSHORT Offset)
{
    PCI_CAPABILITIES_HEADER Header;
    USHORT Status;
    UCHAR At;
    ULONG I;

    if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Status), &Status, sizeof(Status), FALSE) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr), &At, sizeof(At), FALSE))
        return FALSE;
    for (I = 0; I < (256 - PCI_COMMON_HDR_LENGTH) / sizeof(ULONG); ++I)
    {
        At &= ~3;
        if (At < PCI_COMMON_HDR_LENGTH || !LbpConfig(Device, At, &Header, sizeof(Header), FALSE))
            return FALSE;
        if (Header.CapabilityID == Id)
        {
            *Offset = At;
            return TRUE;
        }
        At = Header.Next;
    }
    return FALSE;
}

static VOID
LbpWaitForFunction(ULONG Milliseconds)
{
    LARGE_INTEGER Delay;

    Delay.QuadPart = -10000LL * Milliseconds;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
}

/* Both header types: a status register is cleared by the ones written to it, and BIST starts by a write */
static BOOLEAN
LbpRestoreHeader(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Saved = &Device->PciConfig;
    BOOLEAN Bridge = PCI_CONFIGURATION_TYPE(Saved) == PCI_BRIDGE_TYPE;
    ULONG First = FIELD_OFFSET(PCI_COMMON_CONFIG, u), Offset, Size;
    UCHAR Now[PCI_COMMON_HDR_LENGTH];

    ASSERT(Device->Pci && !Device->Fdo);
    if (!Bridge && PCI_CONFIGURATION_TYPE(Saved) != PCI_DEVICE_TYPE)
        return TRUE;
    if (!LbpConfig(Device, 0, Now, sizeof(Now), FALSE))
        return FALSE;
    if (!RtlEqualMemory(Now, Saved, FIELD_OFFSET(PCI_COMMON_CONFIG, Command)))
        return FALSE;
    for (Offset = First; Offset < PCI_COMMON_HDR_LENGTH; Offset += sizeof(ULONG))
    {
        Size = Bridge && Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBase) ? sizeof(USHORT) : sizeof(ULONG);
        if (!RtlEqualMemory(Now + Offset, (PUCHAR)Saved + Offset, Size) &&
            !LbpConfig(Device, Offset, (PUCHAR)Saved + Offset, Size, TRUE))
            return FALSE;
    }
    Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, CacheLineSize);
    return RtlEqualMemory(Now + Offset, (PUCHAR)Saved + Offset, sizeof(USHORT)) ||
           LbpConfig(Device, Offset, (PUCHAR)Saved + Offset, sizeof(USHORT), TRUE);
}

/* A function is started in D0, whatever state its last driver or the firmware left it in */
NTSTATUS
LbpWakeFunction(PBUS_DEVICE Device)
{
    USHORT Capability, Control;
    BOOLEAN Lost = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (Device->Node && Device->PowerState > PowerDeviceD0)
    {
        Status = LbpSetPower(Device, PowerDeviceD0);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Device->PowerState == PowerDeviceD0);
        LbpWaitForFunction(PCI_D3COLD_EXIT_MS);
        Lost = TRUE;
    }
    if (LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, &Capability))
    {
        Capability += FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR);
        if (!LbpConfig(Device, Capability, &Control, sizeof(Control), FALSE))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (Control & PCI_PMCSR_STATE)
        {
            Control &= ~(PCI_PMCSR_STATE | PCI_PMCSR_STATUS);
            if (!LbpConfig(Device, Capability, &Control, sizeof(Control), TRUE))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            LbpWaitForFunction(PCI_D3HOT_EXIT_MS);
            Lost = TRUE;
        }
    }
    return !Lost || LbpRestoreHeader(Device) ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}
