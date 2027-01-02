/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD eMMC ACPI host controllers (AMDI0040/AMDI0041) attach as embedded 8-bit slots without 64-bit DMA
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <initguid.h>
#include <wdmguid.h>
#include "drivers/bus/sd/hardware.c"
#include <hostrt.h>

static const WCHAR *HardwareIds;
static ULONG HardwareIdsSize;
static const GUID *BusType;

NTSTATUS NTAPI
IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Size, PVOID Buffer, PULONG Length)
{
    const VOID *Data = NULL;
    ULONG DataSize = 0;

    if (Property == DevicePropertyBusTypeGuid && BusType)
    {
        Data = BusType;
        DataSize = sizeof(*BusType);
    }
    else if (Property == DevicePropertyHardwareID && HardwareIds)
    {
        Data = HardwareIds;
        DataSize = HardwareIdsSize;
    }
    *Length = DataSize;
    if (!Data)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Size < DataSize)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, Data, DataSize);
    return STATUS_SUCCESS;
}

static void
TestController(const WCHAR *Ids, ULONG IdsSize, const GUID *Bus, BOOLEAN ExpectAmd, BOOLEAN ExpectPci)
{
    DEVICE_OBJECT Pdo;
    FDO_EXTENSION Fdo;
    ULONG Caps;
    ULONG Caps2;

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    HardwareIds = Ids;
    HardwareIdsSize = IdsSize;
    BusType = Bus;
    Fdo.PhysicalDevice = &Pdo;

    HOST_CHECK_MSG(SdBusHardwareAttach(&Fdo) == STATUS_SUCCESS, "attach succeeds");
    HOST_CHECK_MSG(Fdo.PciDevice == ExpectPci, "PCI bus flag matches bus type");

    Caps = SDHCI_CAP_64BIT_SYSTEM_BUS | SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED;
    Caps2 = SDHCI_CAP2_SDR104_SUPPORT;
    SdBusHardwareGetSlotCapabilities(&Fdo, &Caps, &Caps2);

    if (ExpectAmd)
    {
        HOST_CHECK_MSG(Fdo.HardwareExtension != NULL, "AMD eMMC host attaches hardware ops");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_64BIT_SYSTEM_BUS) == 0, "AMD eMMC host masks broken 64-bit DMA");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_SLOT_TYPE_MASK) == SDHCI_CAP_SLOT_TYPE_EMBEDDED,
              "AMD eMMC host forces embedded slot type");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_8BIT_SUPPORT) != 0, "AMD eMMC host advertises 8-bit bus support");
        HOST_CHECK_MSG((Caps & (SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED)) ==
                  (SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED),
              "AMD eMMC host preserves unrelated capabilities");
    }
    else
    {
        HOST_CHECK_MSG(Fdo.HardwareExtension == NULL, "non-AMD or non-ACPI host attaches no AMD ops");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_64BIT_SYSTEM_BUS) != 0, "non-AMD or non-ACPI host keeps 64-bit DMA bit");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_SLOT_TYPE_MASK) == SDHCI_CAP_SLOT_TYPE_REMOVABLE,
              "non-AMD or non-ACPI host keeps slot type");
        HOST_CHECK_MSG((Caps & SDHCI_CAP_8BIT_SUPPORT) == 0, "non-AMD or non-ACPI host keeps 8-bit bit");
    }

    if (Fdo.HardwareExtension != NULL)
        ExFreePoolWithTag(Fdo.HardwareExtension, TAG_SDBUS);
}

int
main(void)
{
    static const WCHAR IdAmd40[] = L"ACPI\\AMDI0040\0";
    static const WCHAR IdAmd41[] = L"*AMDI0041\0";
    static const WCHAR IdAmd40Pci[] = L"PCI\\AMDI0040\0";
    static const WCHAR IdAmd40Long[] = L"ACPI\\AMDI00400\0";
    static const WCHAR IdPnp[] = L"ACPI\\PNP0D40\0";

    TestController(IdAmd40, sizeof(IdAmd40), &GUID_BUS_TYPE_ACPI, TRUE, FALSE);
    TestController(IdAmd41, sizeof(IdAmd41), &GUID_BUS_TYPE_ACPI, TRUE, FALSE);
    TestController(IdAmd40Pci, sizeof(IdAmd40Pci), &GUID_BUS_TYPE_PCI, FALSE, TRUE);
    TestController(IdAmd40, sizeof(IdAmd40), NULL, FALSE, FALSE);
    TestController(IdAmd40Long, sizeof(IdAmd40Long), &GUID_BUS_TYPE_ACPI, FALSE, FALSE);
    TestController(IdPnp, sizeof(IdPnp), &GUID_BUS_TYPE_ACPI, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
