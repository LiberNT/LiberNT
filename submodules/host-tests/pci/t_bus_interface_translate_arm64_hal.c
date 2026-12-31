/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify InterfaceBusTranslateBusAddress with ARM64 HAL single-root and multi-segment translation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define IN
#define OUT
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)

typedef char CHAR;
typedef const char *PCSTR;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, *PLONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG, ULONG64;
typedef UCHAR BOOLEAN, *PBOOLEAN;
typedef void *PVOID;

typedef union _LARGE_INTEGER
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;

typedef enum _INTERFACE_TYPE
{
    InterfaceTypeUndefined = -1,
    Internal,
    Isa,
    Eisa,
    MicroChannel,
    TurboChannel,
    PCIBus
} INTERFACE_TYPE;

/* Values from Windows WDK (wdm.h / iotypes.h) and drivers/bus/pci/pdo.c */
#define MAXUSHORT               0xffffU
#define RTL_NUMBER_OF(a)        (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(dst, len) memset((dst), 0, (len))
#define KeMemoryBarrier()       __atomic_thread_fence(__ATOMIC_SEQ_CST)

typedef struct _PCI_DEVICE
{
    ULONG BusNumber;
    USHORT Segment;
} PCI_DEVICE, *PPCI_DEVICE;

typedef struct _PDO_DEVICE_EXTENSION
{
    PPCI_DEVICE PciDevice;
} PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;

typedef struct _DEVICE_OBJECT
{
    PVOID DeviceExtension;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

static int Checks;
static int Failures;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

static inline LONG
ReadAcquire(const volatile LONG *Source)
{
    return __atomic_load_n(Source, __ATOMIC_ACQUIRE);
}

static inline void
WriteRelease(volatile LONG *Destination, LONG Value)
{
    __atomic_store_n(Destination, Value, __ATOMIC_RELEASE);
}

#include "pci_arm64_hal_acpi_types.h"
#include "pci_arm64_hal_acpip_types.h"

static HALP_ARM64_PCI_WINDOW HalpArm64PciWindows[HALP_ARM64_MAX_PCI_WINDOWS];
static ULONG HalpArm64PciWindowCount;
static PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations;
static ULONG HalpAcpiMcfgAllocationCount;

#include "pci_arm64_hal_code.h"
#include "pci_bus_interface_translate_code.h"

static void
ResetHalState(void)
{
    memset(HalpArm64PciWindows, 0, sizeof(HalpArm64PciWindows));
    HalpArm64PciWindowCount = 0;
    memset(HalpArm64PciRootBridges, 0, sizeof(HalpArm64PciRootBridges));
    HalpArm64PciRootBridgeCount = 0;
    HalpAcpiMcfgAllocations = NULL;
    HalpAcpiMcfgAllocationCount = 0;
}

static void
InitDeviceObject(
    PDEVICE_OBJECT DevObj,
    PPDO_DEVICE_EXTENSION Ext,
    PPCI_DEVICE Dev,
    USHORT Segment,
    ULONG BusNumber)
{
    memset(DevObj, 0, sizeof(*DevObj));
    memset(Ext, 0, sizeof(*Ext));
    memset(Dev, 0, sizeof(*Dev));
    Dev->Segment = Segment;
    Dev->BusNumber = BusNumber;
    Ext->PciDevice = Dev;
    DevObj->DeviceExtension = Ext;
}

static HAL_ACPI_PCI_ROOT_INFO
MakeRoot(
    ULONG Segment,
    ULONG BusStart,
    ULONG BusEnd,
    BOOLEAN HasMem,
    ULONGLONG MemBase,
    ULONGLONG MemLimit,
    ULONGLONG MemTranslation,
    BOOLEAN HasIo,
    ULONGLONG IoBase,
    ULONGLONG IoLimit,
    ULONGLONG IoTranslation)
{
    HAL_ACPI_PCI_ROOT_INFO Info;

    memset(&Info, 0, sizeof(Info));
    Info.Segment = Segment;
    Info.Bus = BusStart;
    Info.BusRangePresent = TRUE;
    Info.BusStart = BusStart;
    Info.BusEnd = BusEnd;
    if (HasMem)
    {
        Info.MemoryWindow.Present = TRUE;
        Info.MemoryWindow.HasTranslation = TRUE;
        Info.MemoryWindow.Base = MemBase;
        Info.MemoryWindow.Limit = MemLimit;
        Info.MemoryWindow.Translation = MemTranslation;
    }
    if (HasIo)
    {
        Info.IoWindow.Present = TRUE;
        Info.IoWindow.HasTranslation = TRUE;
        Info.IoWindow.Base = IoBase;
        Info.IoWindow.Limit = IoLimit;
        Info.IoWindow.Translation = IoTranslation;
    }
    return Info;
}

static void
TestSingleRootSegment0Memory(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeRoot(0, 0x45, 0x45,
                                            TRUE, 0x30000000ULL, 0x30ffffffULL, 0xe0000000000ULL,
                                            FALSE, 0, 0, 0);
    DEVICE_OBJECT DevObj;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS In;
    PHYSICAL_ADDRESS Out;
    ULONG Space;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root0);
    CHECK(HalpArm64PciWindowCount == 1);

    In.QuadPart = 0x301e2000LL;

    InitDeviceObject(&DevObj, &Ext, &Dev, 0, 0x45);
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 16, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0xe00301e2000LL);

    InitDeviceObject(&DevObj, &Ext, &Dev, 2, 0x45);
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 16, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x301e2000LL);
}

static void
TestSingleRootSegment2Memory(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeRoot(2, 0x45, 0x45,
                                            TRUE, 0x30000000ULL, 0x30ffffffULL, 0xe0000000000ULL,
                                            FALSE, 0, 0, 0);
    DEVICE_OBJECT DevObj;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS In;
    PHYSICAL_ADDRESS Out;
    ULONG Space;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root2);
    CHECK(HalpArm64PciWindowCount == 1);

    In.QuadPart = 0x301e2000LL;

    InitDeviceObject(&DevObj, &Ext, &Dev, 2, 0x45);
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 16, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0xe00301e2000LL);

    InitDeviceObject(&DevObj, &Ext, &Dev, 0, 0x45);
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 16, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x301e2000LL);
}

static void
TestSingleRootIo(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeRoot(0, 0x45, 0x45,
                                            FALSE, 0, 0, 0,
                                            TRUE, 0x1000ULL, 0x1fffULL, 0x3eff0000ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeRoot(2, 0x45, 0x45,
                                            FALSE, 0, 0, 0,
                                            TRUE, 0x1000ULL, 0x1fffULL, 0xe003eff0000ULL);
    DEVICE_OBJECT DevObj;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS In;
    PHYSICAL_ADDRESS Out;
    ULONG Space;

    In.QuadPart = 0x1200LL;

    /* Only root 0 I/O registered */
    ResetHalState();
    HalpConfigurePciRootBridge(&Root0);
    CHECK(HalpArm64PciWindowCount == 1);

    InitDeviceObject(&DevObj, &Ext, &Dev, 0, 0x45);
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 4, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x3eff1200LL);

    InitDeviceObject(&DevObj, &Ext, &Dev, 2, 0x45);
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 4, &Space, &Out) == FALSE);
    CHECK(Space == 1);

    /* Only root 2 I/O registered */
    ResetHalState();
    HalpConfigurePciRootBridge(&Root2);
    CHECK(HalpArm64PciWindowCount == 1);

    InitDeviceObject(&DevObj, &Ext, &Dev, 2, 0x45);
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 4, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0xe003eff1200LL);

    InitDeviceObject(&DevObj, &Ext, &Dev, 0, 0x45);
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 4, &Space, &Out) == FALSE);
    CHECK(Space == 1);
}

static void
TestDualRootsBothOrders(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeRoot(0, 0x45, 0x45,
                                            TRUE, 0x30000000ULL, 0x30ffffffULL, 0ULL,
                                            TRUE, 0x1000ULL, 0x1fffULL, 0x3eff0000ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeRoot(2, 0x45, 0x45,
                                            TRUE, 0x30000000ULL, 0x30ffffffULL, 0xe0000000000ULL,
                                            TRUE, 0x1000ULL, 0x1fffULL, 0xe003eff0000ULL);
    DEVICE_OBJECT DevObj;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS MemIn;
    PHYSICAL_ADDRESS IoIn;
    PHYSICAL_ADDRESS Out;
    ULONG Space;
    int Order;

    MemIn.QuadPart = 0x301e2000LL;
    IoIn.QuadPart = 0x1200LL;

    for (Order = 0; Order < 2; ++Order)
    {
        ResetHalState();
        if (Order == 0)
        {
            HalpConfigurePciRootBridge(&Root0);
            HalpConfigurePciRootBridge(&Root2);
        }
        else
        {
            HalpConfigurePciRootBridge(&Root2);
            HalpConfigurePciRootBridge(&Root0);
        }
        CHECK(HalpArm64PciWindowCount == 4);

        InitDeviceObject(&DevObj, &Ext, &Dev, 0, 0x45);
        Space = 0;
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(InterfaceBusTranslateBusAddress(&DevObj, MemIn, 16, &Space, &Out) == TRUE);
        CHECK(Space == 0);
        CHECK(Out.QuadPart == 0x301e2000LL);

        Space = 1;
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(InterfaceBusTranslateBusAddress(&DevObj, IoIn, 4, &Space, &Out) == TRUE);
        CHECK(Space == 0);
        CHECK(Out.QuadPart == 0x3eff1200LL);

        InitDeviceObject(&DevObj, &Ext, &Dev, 2, 0x45);
        Space = 0;
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(InterfaceBusTranslateBusAddress(&DevObj, MemIn, 16, &Space, &Out) == TRUE);
        CHECK(Space == 0);
        CHECK(Out.QuadPart == 0xe00301e2000LL);

        Space = 1;
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(InterfaceBusTranslateBusAddress(&DevObj, IoIn, 4, &Space, &Out) == TRUE);
        CHECK(Space == 0);
        CHECK(Out.QuadPart == 0xe003eff1200LL);

        InitDeviceObject(&DevObj, &Ext, &Dev, 1, 0x45);
        Space = 1;
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(InterfaceBusTranslateBusAddress(&DevObj, IoIn, 4, &Space, &Out) == FALSE);
        CHECK(Space == 1);
    }
}

static void
TestMaxSegment(void)
{
    HAL_ACPI_PCI_ROOT_INFO RootMax = MakeRoot(MAXUSHORT, 0x45, 0x45,
                                              TRUE, 0x30000000ULL, 0x30ffffffULL, 0x90000000000ULL,
                                              TRUE, 0x1000ULL, 0x1fffULL, 0x9003eff0000ULL);
    DEVICE_OBJECT DevObj;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS In;
    PHYSICAL_ADDRESS Out;
    ULONG Space;

    ResetHalState();
    HalpConfigurePciRootBridge(&RootMax);
    CHECK(HalpArm64PciWindowCount == 2);

    InitDeviceObject(&DevObj, &Ext, &Dev, (USHORT)MAXUSHORT, 0x45);

    In.QuadPart = 0x301e2000LL;
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 16, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x900301e2000LL);

    In.QuadPart = 0x1200LL;
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(InterfaceBusTranslateBusAddress(&DevObj, In, 4, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x9003eff1200LL);
}

int
main(void)
{
    TestSingleRootSegment0Memory();
    TestSingleRootSegment2Memory();
    TestSingleRootIo();
    TestDualRootsBothOrders();
    TestMaxSegment();

    printf("pci.bus_interface_translate_arm64_hal: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
