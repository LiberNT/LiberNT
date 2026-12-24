/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD eMMC ACPI host controllers (AMDI0040/AMDI0041) attach as embedded 8-bit slots without 64-bit DMA
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define VOID void
#define PVOID void *
#define NTAPI
#define _In_
#define _In_opt_
#define _In_reads_(x)
#define _Out_
#define _Out_opt_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define NonPagedPool 0
#define PagedPool 1
#define ASSERT(x) do { if (!(x)) { printf("ASSERT failed: %s (line %d)\n", #x, __LINE__); exit(2); } } while (0)
#define DPRINT(...) do { } while (0)
#define DPRINT1(...) do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define RtlZeroMemory(p, s) memset((p), 0, (s))
#define SDBUS_DSM_FUNC0_V18_CAPABLE 0x8
#define DevicePropertyBusTypeGuid 0
#define DevicePropertyHardwareID 1
#define DevicePropertyCompatibleIDs 2
#define TAG_SDBUS 'uBDS'
typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef long LONG;
typedef int NTSTATUS;
typedef int DEVICE_REGISTRY_PROPERTY;
typedef size_t SIZE_T;
typedef unsigned char BOOLEAN;
typedef const wchar_t *PCWSTR;
typedef wchar_t *PWCHAR, WCHAR;
typedef struct { ULONG Data1; USHORT Data2, Data3; UCHAR Data4[8]; } GUID;
typedef struct { int Unused; } BUS_INTERFACE_STANDARD, *PBUS_INTERFACE_STANDARD;
typedef struct
{
    const wchar_t *HardwareIds;
    ULONG HardwareIdsSize;
    BOOLEAN HasBusType;
    GUID BusType;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

#include <libernt/drivers/sd/sdhci.h>

typedef enum { SdBusHostSdhci, SdBusHostBcm2835 } SD_HOST_TYPE;
typedef struct _FDO_EXTENSION FDO_EXTENSION, *PFDO_EXTENSION;

typedef struct _SDBUS_HARDWARE_OPS
{
    VOID (*Release)(_In_ PFDO_EXTENSION FdoExtension);
    VOID (*InitializeController)(_In_ PFDO_EXTENSION FdoExtension);
    VOID (*SelectPins)(_In_ PFDO_EXTENSION FdoExtension, _In_ BOOLEAN MmcTiming);
    BOOLEAN (*CanVoltageSwitch)(_In_ PFDO_EXTENSION FdoExtension);
    NTSTATUS (*VoltageSwitch)(_In_ PFDO_EXTENSION FdoExtension, _In_ BOOLEAN To18);
    NTSTATUS (*QueryUhsModes)(_In_ PFDO_EXTENSION FdoExtension, _Out_ PULONG Modes);
    VOID (*GetSlotCapabilities)(_In_ PFDO_EXTENSION FdoExtension, _Inout_ PULONG Capabilities, _Inout_ PULONG Capabilities2);
    ULONG (*GetBaseClock)(_In_ PFDO_EXTENSION FdoExtension);
    NTSTATUS (*SetHs400EnhancedStrobe)(_In_ PFDO_EXTENSION FdoExtension, _In_ BOOLEAN Enable);
} SDBUS_HARDWARE_OPS, *PSDBUS_HARDWARE_OPS;

typedef struct _SDBUS_HARDWARE_EXTENSION
{
    const SDBUS_HARDWARE_OPS *Ops;
} SDBUS_HARDWARE_EXTENSION, *PSDBUS_HARDWARE_EXTENSION;

struct _FDO_EXTENSION
{
    PVOID HardwareExtension;
    PDEVICE_OBJECT PhysicalDevice;
    SD_HOST_TYPE HostType;
    BOOLEAN PciDevice;
    BOOLEAN DwordReadsOnly;
    BOOLEAN Adma2ViaAdapter;
    BOOLEAN Adma2NoZeroLengthDescriptor;
    BOOLEAN Gl9755Pll;
    BUS_INTERFACE_STANDARD Gl9755Bus;
};

static const GUID GUID_BUS_TYPE_PCI = { 0xc8ebdfb0, 0xb510, 0x11d0, { 0x80, 0xe5, 0x00, 0xa0, 0xc9, 0x25, 0x42, 0xe3 } };
static const GUID GUID_BUS_TYPE_ACPI = { 0xd7b46895, 0x001a, 0x4942, { 0x89, 0x1f, 0xa7, 0xd4, 0x66, 0x10, 0xa8, 0x43 } };
static SDBUS_HARDWARE_OPS SdBusBcm2847Ops, SdBusBrcmstbOps;
static VOID SdBusAmdEmmcGetSlotCapabilities(_In_ PFDO_EXTENSION FdoExtension, _Inout_ PULONG Capabilities, _Inout_ PULONG Capabilities2);

static PVOID ExAllocatePoolWithTag(int PoolType, size_t Size, ULONG Tag)
{
    (void)PoolType;
    (void)Tag;
    return malloc(Size);
}

static VOID ExFreePoolWithTag(PVOID Ptr, ULONG Tag)
{
    (void)Tag;
    free(Ptr);
}

static NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT Pdo, int Property, ULONG Size, PVOID Buffer, PULONG Length)
{
    if (Pdo == NULL)
        return STATUS_NOT_SUPPORTED;

    if (Property == DevicePropertyBusTypeGuid && Pdo->HasBusType)
    {
        if (Length != NULL)
            *Length = sizeof(GUID);
        if (Size < sizeof(GUID) || Buffer == NULL)
            return STATUS_BUFFER_TOO_SMALL;
        *(GUID *)Buffer = Pdo->BusType;
        return STATUS_SUCCESS;
    }

    if (Property == DevicePropertyHardwareID && Pdo->HardwareIds != NULL)
    {
        if (Length != NULL)
            *Length = Pdo->HardwareIdsSize;
        if (Size < Pdo->HardwareIdsSize || Buffer == NULL)
            return STATUS_BUFFER_TOO_SMALL;
        memcpy(Buffer, Pdo->HardwareIds, Pdo->HardwareIdsSize);
        return STATUS_SUCCESS;
    }

    return STATUS_NOT_SUPPORTED;
}

static BOOLEAN IsEqualGUID(const GUID *A, const GUID *B) { return memcmp(A, B, sizeof(*A)) == 0; }
static VOID SdBusGl9755ApplyPlatformConfig(PFDO_EXTENSION Fdo) { (void)Fdo; }
static NTSTATUS SdBusK1xAttach(PFDO_EXTENSION Fdo) { (void)Fdo; return STATUS_SUCCESS; }
static NTSTATUS SdBusJh7110Attach(PFDO_EXTENSION Fdo) { (void)Fdo; return STATUS_SUCCESS; }
static NTSTATUS SdBusBrcmDsmProbe(PFDO_EXTENSION Fdo, PULONG Modes) { (void)Fdo; *Modes = 0; return STATUS_NOT_SUPPORTED; }

#include "sdbus_amd_emmc_code.h"

static int Checks, Failures;

static void Check(int Condition, const char *What)
{
    Checks++;
    if (!Condition)
    {
        Failures++;
        printf("FAIL: %s\n", What);
    }
}

static void TestController(const wchar_t *HardwareIds, ULONG HardwareIdsSize, const GUID *BusType, BOOLEAN ExpectAmd, BOOLEAN ExpectPci)
{
    DEVICE_OBJECT Pdo;
    FDO_EXTENSION Fdo;
    ULONG Caps;
    ULONG Caps2;

    memset(&Fdo, 0, sizeof(Fdo));
    Pdo.HardwareIds = HardwareIds;
    Pdo.HardwareIdsSize = HardwareIdsSize;
    if (BusType != NULL)
    {
        Pdo.HasBusType = TRUE;
        Pdo.BusType = *BusType;
    }
    else
    {
        Pdo.HasBusType = FALSE;
        memset(&Pdo.BusType, 0, sizeof(Pdo.BusType));
    }
    Fdo.PhysicalDevice = &Pdo;

    Check(SdBusHardwareAttach(&Fdo) == STATUS_SUCCESS, "attach succeeds");
    Check(Fdo.PciDevice == ExpectPci, "PCI bus flag matches bus type");

    Caps = SDHCI_CAP_64BIT_SYSTEM_BUS | SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED;
    Caps2 = SDHCI_CAP2_SDR104_SUPPORT;
    SdBusHardwareGetSlotCapabilities(&Fdo, &Caps, &Caps2);

    if (ExpectAmd)
    {
        Check(Fdo.HardwareExtension != NULL, "AMD eMMC host attaches hardware ops");
        Check((Caps & SDHCI_CAP_64BIT_SYSTEM_BUS) == 0, "AMD eMMC host masks broken 64-bit DMA");
        Check((Caps & SDHCI_CAP_SLOT_TYPE_MASK) == SDHCI_CAP_SLOT_TYPE_EMBEDDED,
              "AMD eMMC host forces embedded slot type");
        Check((Caps & SDHCI_CAP_8BIT_SUPPORT) != 0, "AMD eMMC host advertises 8-bit bus support");
        Check((Caps & (SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED)) ==
                  (SDHCI_CAP_SDMA_SUPPORT | SDHCI_CAP_VOLTAGE_330 | SDHCI_CAP_HIGH_SPEED),
              "AMD eMMC host preserves unrelated capabilities");
    }
    else
    {
        Check(Fdo.HardwareExtension == NULL, "non-AMD or non-ACPI host attaches no AMD ops");
        Check((Caps & SDHCI_CAP_64BIT_SYSTEM_BUS) != 0, "non-AMD or non-ACPI host keeps 64-bit DMA bit");
        Check((Caps & SDHCI_CAP_SLOT_TYPE_MASK) == SDHCI_CAP_SLOT_TYPE_REMOVABLE,
              "non-AMD or non-ACPI host keeps slot type");
        Check((Caps & SDHCI_CAP_8BIT_SUPPORT) == 0, "non-AMD or non-ACPI host keeps 8-bit bit");
    }

    if (Fdo.HardwareExtension != NULL)
    {
        free(Fdo.HardwareExtension);
    }
}

int main(void)
{
    static const wchar_t IdAmd40[] = L"ACPI\\AMDI0040\0";
    static const wchar_t IdAmd41[] = L"*AMDI0041\0";
    static const wchar_t IdAmd40Pci[] = L"PCI\\AMDI0040\0";
    static const wchar_t IdAmd40Long[] = L"ACPI\\AMDI00400\0";
    static const wchar_t IdPnp[] = L"ACPI\\PNP0D40\0";

    TestController(IdAmd40, sizeof(IdAmd40), &GUID_BUS_TYPE_ACPI, TRUE, FALSE);
    TestController(IdAmd41, sizeof(IdAmd41), &GUID_BUS_TYPE_ACPI, TRUE, FALSE);
    TestController(IdAmd40Pci, sizeof(IdAmd40Pci), &GUID_BUS_TYPE_PCI, FALSE, TRUE);
    TestController(IdAmd40, sizeof(IdAmd40), NULL, FALSE, FALSE);
    TestController(IdAmd40Long, sizeof(IdAmd40Long), &GUID_BUS_TYPE_ACPI, FALSE, FALSE);
    TestController(IdPnp, sizeof(IdPnp), &GUID_BUS_TYPE_ACPI, FALSE, FALSE);
    printf("sdbus.amd_emmc: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
