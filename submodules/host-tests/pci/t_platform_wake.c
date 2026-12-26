/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCI driver reports the one device state that the firmware lets a function wake the system from
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pci/pdo.c"
#include <hostrt.h>

static ACPI_PCI_WAKE_INFORMATION Platform;
static NTSTATUS PlatformStatus;

NTSTATUS PciAcpiQueryWake(ULONG Segment, ULONG Bus, ULONG Device, ULONG Function, PACPI_PCI_WAKE_INFORMATION Information)
{
    (void)Segment; (void)Bus; (void)Device; (void)Function;
    *Information = Platform;
    return PlatformStatus;
}

/* Measured on Windows 11 with a function that has PME in D0, D1, D2 and D3hot and different firmware */
static VOID Report(DEVICE_POWER_STATE Firmware, DEVICE_POWER_STATE Function, DEVICE_POWER_STATE Expected)
{
    static PDO_DEVICE_EXTENSION Extension;
    static PCI_DEVICE Device;
    static FDO_DEVICE_EXTENSION Bus;
    DEVICE_CAPABILITIES Capabilities;
    IRP WakeIrp;

    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Bus, sizeof(Bus));
    RtlZeroMemory(&Platform, sizeof(Platform));
    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Extension.PciDevice = &Device;
    Extension.AcpiWakeIrp = &WakeIrp;
    Capabilities.DeviceD1 = Capabilities.DeviceD2 = TRUE;
    Capabilities.WakeFromD0 = Capabilities.WakeFromD1 = Capabilities.WakeFromD2 = Capabilities.WakeFromD3 = TRUE;
    Capabilities.DeviceWake = Function;
    Capabilities.SystemWake = PowerSystemWorking;
    Platform.SystemWake = PowerSystemSleeping3;
    Platform.DeviceWake = Firmware;
    PlatformStatus = STATUS_SUCCESS;

    PdoMergePlatformWake(&Extension, &Capabilities);
    HOST_CHECK_MSG(Capabilities.SystemWake == PowerSystemSleeping3 && Extension.SystemWake == PowerSystemSleeping3, "wakes from S%d", Capabilities.SystemWake - 1);
    HOST_CHECK_MSG(Capabilities.DeviceWake == Expected, "wakes from D%d", Capabilities.DeviceWake - PowerDeviceD0);
    HOST_CHECK_MSG(Capabilities.WakeFromD0 == (Expected == PowerDeviceD0) && Capabilities.WakeFromD1 == (Expected == PowerDeviceD1) &&
                   Capabilities.WakeFromD2 == (Expected == PowerDeviceD2) && Capabilities.WakeFromD3 == (Expected == PowerDeviceD3),
                   "D%d: D0 %u D1 %u D2 %u D3 %u", Expected - PowerDeviceD0, Capabilities.WakeFromD0, Capabilities.WakeFromD1,
                   Capabilities.WakeFromD2, Capabilities.WakeFromD3);
}

int main(void)
{
    Report(PowerDeviceD3, PowerDeviceD3, PowerDeviceD3);
    Report(PowerDeviceD2, PowerDeviceD3, PowerDeviceD2);
    Report(PowerDeviceD3, PowerDeviceD2, PowerDeviceD2);
    return HOST_CHECK_DONE();
}
