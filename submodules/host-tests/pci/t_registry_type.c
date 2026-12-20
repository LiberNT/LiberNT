/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCI driver reads the debugging device and interrupt policy values only as REG_DWORD
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pci/pci.c"
#include <hostrt.h>
#include <hostregistry.h>

static VOID Reset(VOID)
{
    HostRegistryClear();
    RtlZeroMemory(PciDebuggingDevice, sizeof(PciDebuggingDevice));
    HasDebuggingDevice = FALSE;
    PciMsiEnabledByPolicy = PciMsixEnabledByPolicy = FALSE;
}

int main(void)
{
    static WCHAR PathBuffer[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\pci";
    UNICODE_STRING Path = { sizeof(PathBuffer) - sizeof(WCHAR), sizeof(PathBuffer), PathBuffer };
    static const WCHAR Text[] = L"1";
    static const ULONG Bus = 2, Slot = 3, Zero = 0;

    Reset();
    HostRegistryAdd(L"Bus", REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &Slot, sizeof(Slot), sizeof(ULONG));
    PciLocateKdDevices();
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string debugging device Bus overran the variable it was read into");
    HOST_CHECK_MSG(!HasDebuggingDevice && !PciDebuggingDevice[0].InUse, "a string debugging device Bus was used");

    Reset();
    HostRegistryAdd(L"Bus", REG_DWORD, &Bus, sizeof(Bus), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &Slot, sizeof(Slot), sizeof(ULONG));
    PciLocateKdDevices();
    HOST_CHECK_MSG(HasDebuggingDevice && PciDebuggingDevice[0].InUse && PciDebuggingDevice[0].BusNumber == 2 &&
                   PciDebuggingDevice[0].DeviceNumber == 3, "a debugging device stored as REG_DWORD was not found");

    Reset();
    HostRegistryAdd(L"EnableMSI", REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    PciReadInterruptPolicy(&Path);
    HOST_CHECK_MSG(!HostRegistryOverruns, "a string EnableMSI overran the variable it was read into");
    HOST_CHECK_MSG(PciMsiEnabledByPolicy && PciMsixEnabledByPolicy, "a string EnableMSI changed the interrupt policy");

    Reset();
    HostRegistryAdd(L"EnableMSI", REG_DWORD, &Zero, sizeof(Zero), sizeof(ULONG));
    PciReadInterruptPolicy(&Path);
    HOST_CHECK_MSG(!PciMsiEnabledByPolicy && PciMsixEnabledByPolicy, "EnableMSI stored as REG_DWORD 0 did not turn MSI off");
    return HOST_CHECK_DONE();
}
