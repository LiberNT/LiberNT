/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Detect a virtual machine for the boot menu timeout
 * COPYRIGHT:   Copyright 2026 The LiberNT Project
 */

#include <bl.h>

#if defined(_M_IX86) || defined(_M_AMD64)
#define CPUID_HYPERVISOR_PRESENT (1u << 31)

BOOLEAN
FwIsVirtualMachine(VOID)
{
    int Registers[4];

    __cpuid(Registers, 1);
    return ((ULONG)Registers[2] & CPUID_HYPERVISOR_PRESENT) != 0;
}
#else
#define SMBIOS_TYPE_FIRMWARE 0
#define SMBIOS_FIRMWARE_EXTENSION_2 0x13
#define SMBIOS_FIRMWARE_VIRTUAL_MACHINE 0x10

BOOLEAN
FwIsVirtualMachine(VOID)
{
    const UCHAR* Firmware = FwFindSmbiosStructure(SMBIOS_TYPE_FIRMWARE, NULL);

    return Firmware && Firmware[1] > SMBIOS_FIRMWARE_EXTENSION_2 &&
           (Firmware[SMBIOS_FIRMWARE_EXTENSION_2] & SMBIOS_FIRMWARE_VIRTUAL_MACHINE) != 0;
}
#endif
