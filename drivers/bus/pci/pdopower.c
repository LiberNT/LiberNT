/*
 * PROJECT:         LiberNT PCI bus driver
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         PCI power management D-state sequencing for child devices
 * COPYRIGHT:       Copyright 2026 LiberNT contributors
 * Power-state helpers originally in pdo.c by Casper S. Hornstrup
 * (chorns@users.sourceforge.net) and Ahmed ARIF (arif.ing@outlook.com).
 */

#include "pci.h"

#define NDEBUG
#include <debug.h>

/* Allow for slow entry and clock granularity well beyond the 25 ms poll.
 * This limits the age of a suspect readout, not the time spent waiting. */
#define PCI_RECENT_POWER_DOWN_100NS (100ULL * 10000)

/**
 * @brief Set the PCI PM capability D-state for a device.
 *
 * Programs the PowerState field (bits 1:0) of the PCI Power Management
 * Capability Status/Control Register (PMCSR) to transition the device
 * to the requested D-state.
 */
VOID
PciSetPowerLevel(
    _In_ PPCI_DEVICE Device,
    _In_ DEVICE_POWER_STATE DeviceState)
{
    USHORT Pmcsr;
    UCHAR DStateBits;

    if (Device->PmCapability == 0)
    {
        DPRINT("PciSetPowerLevel: No PM capability, skipping\n");
        return;
    }

    /* Read current PMCSR (2 bytes at PM capability offset + 4) */
    PciReadDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    /* Map DEVICE_POWER_STATE to hardware D-state bits */
    switch (DeviceState)
    {
        case PowerDeviceD0: DStateBits = 0; break;
        case PowerDeviceD1: DStateBits = 1; break;
        case PowerDeviceD2: DStateBits = 2; break;
        case PowerDeviceD3: DStateBits = 3; break;
        default:
            DPRINT("PciSetPowerLevel: Invalid D-state %d\n", DeviceState);
            return;
    }

    /* Clear D-state bits (1:0) and set new value */
    Pmcsr = (Pmcsr & ~(USHORT)0x3) | DStateBits;

    PciWriteDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    if (DeviceState != PowerDeviceD0)
        Device->LowPowerWriteTime = KeQueryInterruptTime();

    DPRINT("PciSetPowerLevel: Bus %lu Dev %lu Func %lu -> D%d (PMCSR=0x%04x)\n",
           Device->BusNumber,
           Device->SlotNumber.u.bits.DeviceNumber,
           Device->SlotNumber.u.bits.FunctionNumber,
           DStateBits, Pmcsr);

    /* D3->D0 recovery delay per PCI PM spec (10ms minimum) */
    if (DeviceState == PowerDeviceD0)
    {
        if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        {
            LARGE_INTEGER Delay;
            Delay.QuadPart = (LONGLONG)-10 * 1000 * 10; /* 10ms in 100ns units, negative = relative */
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        }
        else
        {
            ULONG Stall;

            for (Stall = 0; Stall < 10; Stall++)
                KeStallExecutionProcessor(1000);
        }
    }
}

/**
 * @brief Read the current D-state from the PCI PM capability.
 */
DEVICE_POWER_STATE
PciGetPowerLevel(
    _In_ PPCI_DEVICE Device)
{
    USHORT Pmcsr;
    UCHAR DStateBits;

    if (Device->PmCapability == 0)
        return PowerDeviceD0;

    PciReadDeviceConfig(Device, &Pmcsr, Device->PmCapability + 4, sizeof(USHORT));

    DStateBits = (UCHAR)(Pmcsr & 0x3);

    switch (DStateBits)
    {
        case 0: return PowerDeviceD0;
        case 1: return PowerDeviceD1;
        case 2: return PowerDeviceD2;
        case 3: return PowerDeviceD3;
        default: return PowerDeviceD0;
    }
}

/**
 * @brief Ensure a device is in D0 before its resources are programmed at start.
 *
 * A write to the PMCSR power state field completes inside the device after the
 * configuration transaction has finished: the device continues its transition
 * into the low-power state asynchronously while the bus driver is already
 * completing the remove and re-enumerating it.  A single PMCSR read at start
 * time can therefore still report the pre-transition D0 even though the device
 * is about to enter D3, in which case I/O and memory decoding are disabled and
 * the BAR windows the start is about to program can never be reached.
 *
 * For a recent low-power write, wait for entry to become visible before
 * requesting platform D0. Otherwise _PS0 could restore D0 and erase the
 * evidence that entry completed. If platform power alone restores D0,
 * refresh the configuration without another write. Otherwise request D0
 * through PMCSR and verify it after the recovery delay, with bounded
 * retries for devices that need longer to exit D3hot.
 *
 * @param Device
 *        The PCI device to bring to D0.
 * @param TrackedPowerState
 *        The power state the bus driver last programmed on this device, or
 *        PowerDeviceUnspecified when no state is known.
 *
 * @param Woke
 *        TRUE after a confirmed wake to D0, when configuration must be reread.
 * @return STATUS_SUCCESS when it is safe to continue the device start.
 */
NTSTATUS
PciPdoEnsureD0ForStart(
    _In_ PPCI_DEVICE Device,
    _In_ DEVICE_POWER_STATE TrackedPowerState,
    _Out_ PBOOLEAN Woke)
{
    DEVICE_POWER_STATE HwState;
    NTSTATUS AcpiStatus;
    BOOLEAN TrackedLow;
    BOOLEAN WasLow;
    ULONGLONG ReadTime;
    ULONG Attempt;

    *Woke = FALSE;
    if (!Device)
        return STATUS_SUCCESS;

    TrackedLow = TrackedPowerState == PowerDeviceD1 ||
                 TrackedPowerState == PowerDeviceD2 ||
                 TrackedPowerState == PowerDeviceD3;
    /* A disabled PDO can retain D3 across system sleep even though the
     * function came back in D0. Sample time before reading PMCSR so that
     * preemption after the read cannot age a transient D0 into a real one. */
    ReadTime = KeQueryInterruptTime();
    HwState = PciGetPowerLevel(Device);
    if (Device->PmCapability && TrackedLow && HwState == PowerDeviceD0 &&
        ReadTime - Device->LowPowerWriteTime < PCI_RECENT_POWER_DOWN_100NS)
    {
        /* The bus driver powered this device down and the readout still
         * reports D0: the entry into the low-power state is either still in
         * flight inside the device or the write never reached it.  A D0
         * write issued now can lose against the in-flight entry, and no
         * readback afterwards can prove otherwise, because the readout keeps
         * reporting the pre-transition D0 until the entry completes.  Wait
         * for the entry to become visible first, bounded so that a write
         * that never reached the device does not stall the start.  Once the
         * readout reports the low-power state the transition has completed
         * inside the device and the D0 write is ordered after it. */
        ULONG WaitMs;

        for (WaitMs = 0; WaitMs < 25; WaitMs++)
        {
            if (KeGetCurrentIrql() < DISPATCH_LEVEL)
            {
                LARGE_INTEGER Delay;
                Delay.QuadPart = (LONGLONG)-1 * 1000 * 10; /* 1ms in 100ns units, negative = relative */
                KeDelayExecutionThread(KernelMode, FALSE, &Delay);
            }
            else
            {
                KeStallExecutionProcessor(1000);
            }

            HwState = PciGetPowerLevel(Device);
            if (HwState != PowerDeviceD0)
                break;
        }

        if (HwState == PowerDeviceD0)
        {
            DPRINT1("PCI PDO: %u:%02x:%02x.%u never entered D%u after the power-down write\n",
                    Device->Segment,
                    (UCHAR)Device->BusNumber,
                    Device->SlotNumber.u.bits.DeviceNumber,
                    Device->SlotNumber.u.bits.FunctionNumber,
                    (unsigned int)(TrackedPowerState - PowerDeviceD0));
            return STATUS_DEVICE_POWER_FAILURE;
        }
    }

    /* Restoring power resources or running _PS0 can itself bring the
     * function to D0. Only the pre-ACPI readout can identify a pending
     * entry. Platform power is required even without a PM capability. */
    WasLow = (HwState != PowerDeviceD0);
    AcpiStatus = PciAcpiSetPower(Device->Segment,
                                 Device->BusNumber,
                                 Device->SlotNumber.u.bits.DeviceNumber,
                                 Device->SlotNumber.u.bits.FunctionNumber,
                                 0,
                                 (TrackedLow || WasLow) ? ACPI_PCI_SET_POWER_FLAG_FORCE : 0,
                                 NULL);
    if (!NT_SUCCESS(AcpiStatus) && AcpiStatus != STATUS_NOT_FOUND && AcpiStatus != STATUS_NOT_SUPPORTED)
    {
        DPRINT1("PCI PDO: ACPI D0 transition failed for %u:%02x:%02x.%u (0x%08lx)\n",
                Device->Segment,
                (UCHAR)Device->BusNumber,
                Device->SlotNumber.u.bits.DeviceNumber,
                Device->SlotNumber.u.bits.FunctionNumber,
                (unsigned long)AcpiStatus);
    }

    if (!Device->PmCapability)
        return STATUS_SUCCESS;

    HwState = PciGetPowerLevel(Device);
    if (HwState == PowerDeviceD0)
    {
        /* A reset during sleep can invalidate the cached header too. */
        *Woke = TrackedLow || WasLow;
        return STATUS_SUCCESS;
    }

    DPRINT1("PCI PDO: waking %u:%02x:%02x.%u from D%u before BAR programming\n",
            Device->Segment,
            (UCHAR)Device->BusNumber,
            Device->SlotNumber.u.bits.DeviceNumber,
            Device->SlotNumber.u.bits.FunctionNumber,
            (unsigned int)(HwState - PowerDeviceD0));

    for (Attempt = 1; Attempt <= 3; Attempt++)
    {
        PciSetPowerLevel(Device, PowerDeviceD0);
        HwState = PciGetPowerLevel(Device);
        if (HwState == PowerDeviceD0)
        {
            *Woke = TRUE;
            return STATUS_SUCCESS;
        }

        DPRINT1("PCI PDO: %u:%02x:%02x.%u still in D%u after D0 write (attempt %u)\n",
                Device->Segment,
                (UCHAR)Device->BusNumber,
                Device->SlotNumber.u.bits.DeviceNumber,
                Device->SlotNumber.u.bits.FunctionNumber,
                (unsigned int)(HwState - PowerDeviceD0),
                Attempt);
    }

    DPRINT1("PCI PDO: %u:%02x:%02x.%u failed to reach D0 after %u attempts\n",
            Device->Segment,
            (UCHAR)Device->BusNumber,
            Device->SlotNumber.u.bits.DeviceNumber,
            Device->SlotNumber.u.bits.FunctionNumber,
            3u);

    return STATUS_DEVICE_POWER_FAILURE;
}
