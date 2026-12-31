/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PciPdoGetMsixTableAddress with ARM64 HAL multi-segment PCI window registration and translation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define FALSE 0
#define TRUE 1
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
typedef void *PLOADER_PARAMETER_BLOCK;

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

typedef struct _PCI_SLOT_NUMBER
{
    union
    {
        struct
        {
            ULONG DeviceNumber:5;
            ULONG FunctionNumber:3;
            ULONG Reserved:24;
        } bits;
        ULONG AsULONG;
    } u;
} PCI_SLOT_NUMBER, *PPCI_SLOT_NUMBER;

typedef struct _FDT
{
    ULONG Dummy;
} FDT, *PFDT;

/* Values from Windows WDK (wdm.h / iotypes.h) and drivers/bus/pci/pdo.c */
#define PCI_DEVICE_TYPE                     0x00
#define PCI_BRIDGE_TYPE                     0x01
#define PCI_MULTIFUNCTION                   0x80
#define PCI_TYPE0_ADDRESSES                 6
#define PCI_TYPE1_ADDRESSES                 2
#define PCI_ADDRESS_IO_SPACE                0x00000001UL
#define PCI_ADDRESS_MEMORY_TYPE_MASK        0x00000006UL
#define PCI_TYPE_64BIT                      0x00000004UL
#define PCI_ADDRESS_MEMORY_PREFETCHABLE     0x00000008UL
#define PCI_ADDRESS_MEMORY_ADDRESS_MASK_64  0xfffffffffffffff0ULL
#define MAXUSHORT                           0xffffU
#define MAXLONGLONG                         0x7fffffffffffffffLL
#define FIELD_OFFSET(type, field)           ((ULONG)offsetof(type, field))
#define RTL_NUMBER_OF(a)                    (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(dst, len)             memset((dst), 0, (len))
#define KeMemoryBarrier()                   __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define C_ASSERT(e)                         _Static_assert((e), #e)

#define PCI_CONFIGURATION_TYPE(PciData) \
    (((PPCI_COMMON_CONFIG)(PciData))->HeaderType & (~PCI_MULTIFUNCTION))

typedef struct _PCI_COMMON_CONFIG
{
    USHORT VendorID;
    USHORT DeviceID;
    USHORT Command;
    USHORT Status;
    UCHAR RevisionID;
    UCHAR ProgIf;
    UCHAR SubClass;
    UCHAR BaseClass;
    UCHAR CacheLineSize;
    UCHAR LatencyTimer;
    UCHAR HeaderType;
    UCHAR BIST;
    union
    {
        struct
        {
            ULONG BaseAddresses[PCI_TYPE0_ADDRESSES];
        } type0;
        struct
        {
            ULONG BaseAddresses[PCI_TYPE1_ADDRESSES];
        } type1;
    } u;
} PCI_COMMON_CONFIG, *PPCI_COMMON_CONFIG;

C_ASSERT(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[0]) == 0x10);
C_ASSERT(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.BaseAddresses[0]) == 0x10);

typedef struct _PCI_DEVICE
{
    ULONG BusNumber;
    USHORT Segment;
    PCI_SLOT_NUMBER SlotNumber;
    PCI_COMMON_CONFIG PciConfig;
    UCHAR MsixCapability;
    UCHAR MsixTableBir;
    ULONG MsixTableOffset;
} PCI_DEVICE, *PPCI_DEVICE;

typedef struct _PDO_DEVICE_EXTENSION
{
    PPCI_DEVICE PciDevice;
} PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;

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
static HALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocationStorage[1];

#include "pci_arm64_hal_code.h"

static BOOLEAN MockFdtEnabled;
static ULONG MockFdtSegment;
static UCHAR MockFdtBusRange[8];
static UCHAR MockFdtRanges[28];
static ULONG MockFdtRangesLength;

static void
WriteBe32(UCHAR *Dst, ULONG Value)
{
    Dst[0] = (UCHAR)(Value >> 24);
    Dst[1] = (UCHAR)(Value >> 16);
    Dst[2] = (UCHAR)(Value >> 8);
    Dst[3] = (UCHAR)Value;
}

static ULONG
FdtReadBigEndian32(const VOID *Ptr)
{
    const UCHAR *Bytes = (const UCHAR *)Ptr;
    return ((ULONG)Bytes[0] << 24) |
           ((ULONG)Bytes[1] << 16) |
           ((ULONG)Bytes[2] << 8) |
           (ULONG)Bytes[3];
}

static BOOLEAN
FdtReadCells(const VOID *Property, ULONG Length, ULONG StartCell, ULONG Cells, ULONG64 *Value)
{
    ULONG64 Result = 0;
    ULONG Index;

    if (!Property || !Value || Cells == 0 || Cells > 2 ||
        StartCell > Length / sizeof(ULONG) ||
        Cells > Length / sizeof(ULONG) - StartCell)
    {
        return FALSE;
    }

    for (Index = 0; Index < Cells; ++Index)
    {
        Result = (Result << 32) |
                 FdtReadBigEndian32((const UCHAR *)Property + (StartCell + Index) * sizeof(ULONG));
    }

    *Value = Result;
    return TRUE;
}

static BOOLEAN
HalpArm64OpenDeviceTree(PLOADER_PARAMETER_BLOCK LoaderBlock, PFDT Fdt)
{
    (void)LoaderBlock;
    if (!MockFdtEnabled)
        return FALSE;
    Fdt->Dummy = 1;
    return TRUE;
}

static BOOLEAN
HalpArm64FindDeviceTreeNode(
    PFDT Fdt,
    const PCSTR *Compatibles,
    ULONG CompatibleCount,
    PULONG Node,
    PULONG Parent,
    PULONG Match)
{
    (void)Fdt;
    (void)Compatibles;
    (void)CompatibleCount;
    *Node = 1;
    *Parent = 0;
    *Match = 0;
    return MockFdtEnabled;
}

static BOOLEAN
FdtReadReg(PFDT Fdt, ULONG Node, ULONG Parent, ULONG Index, ULONG64 *Address, ULONG64 *Size)
{
    (void)Fdt;
    (void)Node;
    (void)Parent;
    (void)Index;
    *Address = 0x0e0000000000ULL;
    *Size = 0x10000000ULL;
    return TRUE;
}

static const VOID *
FdtGetProperty(PFDT Fdt, ULONG Node, PCSTR Name, PULONG Length)
{
    (void)Fdt;
    (void)Node;
    if (strcmp(Name, "bus-range") == 0)
    {
        *Length = sizeof(MockFdtBusRange);
        return MockFdtBusRange;
    }
    if (strcmp(Name, "ranges") == 0)
    {
        *Length = MockFdtRangesLength;
        return MockFdtRanges;
    }
    *Length = 0;
    return NULL;
}

static BOOLEAN
FdtReadU32(PFDT Fdt, ULONG Node, PCSTR Name, PULONG Value)
{
    (void)Fdt;
    (void)Node;
    if (strcmp(Name, "linux,pci-domain") == 0)
    {
        *Value = MockFdtSegment;
        return TRUE;
    }
    return FALSE;
}

static VOID
FdtGetCellCounts(PFDT Fdt, ULONG Node, PULONG AddressCells, PULONG SizeCells)
{
    (void)Fdt;
    (void)Node;
    *AddressCells = 2;
    *SizeCells = 2;
}

#include "pci_arm64_hal_dt_code.h"

static ULONG MockBars[PCI_TYPE0_ADDRESSES];

static ULONG
PciReadDeviceConfig(
    _In_ PPCI_DEVICE Device,
    _Out_ PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    ULONG Index;

    CHECK(Device != NULL);
    CHECK(Buffer != NULL);
    CHECK(Length == sizeof(ULONG));
    CHECK(Offset >= 0x10 && (Offset - 0x10) % sizeof(ULONG) == 0);
    Index = (Offset - 0x10) / sizeof(ULONG);
    CHECK(Index < PCI_TYPE0_ADDRESSES);
    if (Index >= PCI_TYPE0_ADDRESSES)
        return 0;

    memcpy(Buffer, &MockBars[Index], sizeof(ULONG));
    return Length;
}

#include "pci_msix_translate_code.h"

static void
ResetHalState(void)
{
    memset(HalpArm64PciWindows, 0, sizeof(HalpArm64PciWindows));
    HalpArm64PciWindowCount = 0;
    memset(HalpArm64PciRootBridges, 0, sizeof(HalpArm64PciRootBridges));
    HalpArm64PciRootBridgeCount = 0;
    HalpAcpiMcfgAllocations = NULL;
    HalpAcpiMcfgAllocationCount = 0;
    memset(HalpAcpiMcfgAllocationStorage, 0, sizeof(HalpAcpiMcfgAllocationStorage));
    memset(MockBars, 0, sizeof(MockBars));
    MockFdtEnabled = FALSE;
    MockFdtSegment = 0;
    memset(MockFdtBusRange, 0, sizeof(MockFdtBusRange));
    memset(MockFdtRanges, 0, sizeof(MockFdtRanges));
    MockFdtRangesLength = 0;
}

static HAL_ACPI_PCI_ROOT_INFO
MakeMemoryRoot(
    ULONG Segment,
    ULONG BusStart,
    ULONG BusEnd,
    ULONGLONG Base,
    ULONGLONG Limit,
    BOOLEAN HasTranslation,
    ULONGLONG Translation)
{
    HAL_ACPI_PCI_ROOT_INFO Info;

    memset(&Info, 0, sizeof(Info));
    Info.Segment = Segment;
    Info.Bus = BusStart;
    Info.BusRangePresent = TRUE;
    Info.BusStart = BusStart;
    Info.BusEnd = BusEnd;
    Info.MemoryWindow.Present = TRUE;
    Info.MemoryWindow.HasTranslation = HasTranslation;
    Info.MemoryWindow.Base = Base;
    Info.MemoryWindow.Limit = Limit;
    Info.MemoryWindow.Translation = Translation;
    return Info;
}

static void
InitDevice(
    PPDO_DEVICE_EXTENSION Ext,
    PPCI_DEVICE Dev,
    USHORT Segment,
    ULONG BusNumber,
    UCHAR Bir,
    ULONG Offset)
{
    memset(Ext, 0, sizeof(*Ext));
    memset(Dev, 0, sizeof(*Dev));
    Ext->PciDevice = Dev;
    Dev->PciConfig.HeaderType = PCI_DEVICE_TYPE;
    Dev->Segment = Segment;
    Dev->BusNumber = BusNumber;
    Dev->SlotNumber.u.bits.DeviceNumber = 1;
    Dev->SlotNumber.u.bits.FunctionNumber = 0;
    Dev->MsixCapability = 0xA0;
    Dev->MsixTableBir = Bir;
    Dev->MsixTableOffset = Offset;
}

static void
TestOrder0Then2(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeMemoryRoot(0, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root0);
    HalpConfigurePciRootBridge(&Root2);
    CHECK(HalpArm64PciWindowCount == 2);

    MockBars[2] = 0x301e0000UL;

    InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);

    InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0xe00301e2000LL);
}

static void
TestOrder2Then0(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeMemoryRoot(0, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root2);
    HalpConfigurePciRootBridge(&Root0);
    CHECK(HalpArm64PciWindowCount == 2);

    MockBars[2] = 0x301e0000UL;

    InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);

    InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0xe00301e2000LL);
}

static void
TestOnlyRoot2(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root2);
    CHECK(HalpArm64PciWindowCount == 1);

    MockBars[2] = 0x301e0000UL;

    InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0xe00301e2000LL);

    InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);

    InitDevice(&Ext, &Dev, 1, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);
}

static void
TestImplicitIdentityRoot0(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0 = MakeMemoryRoot(0, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, FALSE, 0ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;
    int Order;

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
        CHECK(HalpArm64PciWindowCount == 1);

        MockBars[2] = 0x301e0000UL;

        InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
        CHECK(Out.QuadPart == 0x301e2000LL);

        InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
        Out.QuadPart = 0xDEADBEEFLL;
        CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
        CHECK(Out.QuadPart == 0xe00301e2000LL);
    }
}

static void
TestSameSegmentDedupAnd64BitPrefetch(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2 = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    HAL_ACPI_PCI_ROOT_INFO Root2Conflict = MakeMemoryRoot(2, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0x50000000000ULL);
    HAL_ACPI_PCI_ROOT_INFO Root0Prefetch;
    HAL_ACPI_PCI_ROOT_INFO Root2Prefetch;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetHalState();
    HalpConfigurePciRootBridge(&Root2);
    HalpConfigurePciRootBridge(&Root2);
    CHECK(HalpArm64PciWindowCount == 1);

    HalpConfigurePciRootBridge(&Root2Conflict);
    CHECK(HalpArm64PciWindowCount == 1);

    MockBars[2] = 0x301e0000UL;
    InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0xe00301e2000LL);

    memset(&Root0Prefetch, 0, sizeof(Root0Prefetch));
    Root0Prefetch.Segment = 0;
    Root0Prefetch.Bus = 0x45;
    Root0Prefetch.BusRangePresent = TRUE;
    Root0Prefetch.BusStart = 0x45;
    Root0Prefetch.BusEnd = 0x45;
    Root0Prefetch.PrefetchWindow.Present = TRUE;
    Root0Prefetch.PrefetchWindow.HasTranslation = TRUE;
    Root0Prefetch.PrefetchWindow.Base = 0x4000000000ULL;
    Root0Prefetch.PrefetchWindow.Limit = 0x40ffffffffULL;
    Root0Prefetch.PrefetchWindow.Translation = 0x10000000000ULL;

    Root2Prefetch = Root0Prefetch;
    Root2Prefetch.Segment = 2;
    Root2Prefetch.PrefetchWindow.Translation = 0x20000000000ULL;

    HalpConfigurePciRootBridge(&Root2Prefetch);
    HalpConfigurePciRootBridge(&Root0Prefetch);
    CHECK(HalpArm64PciWindowCount == 3);

    MockBars[4] = 0x001e0000UL | PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE;
    MockBars[5] = 0x00000040UL;

    InitDevice(&Ext, &Dev, 0, 0x45, 4, 0x4000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x140001e4000LL);

    InitDevice(&Ext, &Dev, 2, 0x45, 4, 0x4000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x240001e4000LL);
}

static void
TestIoWindowsAndSegmentBoundaries(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0;
    HAL_ACPI_PCI_ROOT_INFO Root2;
    HAL_ACPI_PCI_ROOT_INFO RootMax;
    HAL_ACPI_PCI_ROOT_INFO RootInvalid;
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS In;
    PHYSICAL_ADDRESS Out;
    ULONG Space;

    ResetHalState();
    memset(&Root0, 0, sizeof(Root0));
    Root0.Segment = 0;
    Root0.Bus = 0x45;
    Root0.BusRangePresent = TRUE;
    Root0.BusStart = 0x45;
    Root0.BusEnd = 0x45;
    Root0.IoWindow.Present = TRUE;
    Root0.IoWindow.HasTranslation = TRUE;
    Root0.IoWindow.Base = 0x1000ULL;
    Root0.IoWindow.Limit = 0x1fffULL;
    Root0.IoWindow.Translation = 0x3eff0000ULL;
    Root0.MemoryWindow.Present = TRUE;
    Root0.MemoryWindow.HasTranslation = TRUE;
    Root0.MemoryWindow.Base = 0x30000000ULL;
    Root0.MemoryWindow.Limit = 0x30ffffffULL;
    Root0.MemoryWindow.Translation = 0x100000000ULL;

    Root2 = Root0;
    Root2.Segment = 2;
    Root2.IoWindow.Translation = 0xe003eff0000ULL;
    Root2.MemoryWindow.Translation = 0xe0000000000ULL;

    HalpConfigurePciRootBridge(&Root2);
    HalpConfigurePciRootBridge(&Root0);
    CHECK(HalpArm64PciWindowCount == 4);

    In.QuadPart = 0x1200LL;
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(HalTranslateBusAddress(PCIBus, (0U << 8) | 0x45U, In, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0x3eff1200LL);

    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(HalTranslateBusAddress(PCIBus, (2U << 8) | 0x45U, In, &Space, &Out) == TRUE);
    CHECK(Space == 0);
    CHECK(Out.QuadPart == 0xe003eff1200LL);

    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(HalTranslateBusAddress(PCIBus, (1U << 8) | 0x45U, In, &Space, &Out) == FALSE);
    CHECK(Space == 1);

    /* BusNumber bits 31:24 non-zero must not truncate and alias segment 0 */
    Space = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(HalTranslateBusAddress(PCIBus, (0x10000U << 8) | 0x45U, In, &Space, &Out) == FALSE);
    CHECK(Space == 1);

    In.QuadPart = 0x301e2000LL;
    Space = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(HalTranslateBusAddress(PCIBus, (0x10000U << 8) | 0x45U, In, &Space, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);

    /* Maximum valid 16-bit segment 0xFFFF */
    RootMax = MakeMemoryRoot(MAXUSHORT, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0x90000000000ULL);
    HalpConfigurePciRootBridge(&RootMax);
    CHECK(HalpArm64PciWindowCount == 5);

    MockBars[2] = 0x301e0000UL;
    InitDevice(&Ext, &Dev, (USHORT)MAXUSHORT, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x900301e2000LL);

    /* Segment > MAXUSHORT must be rejected rather than truncated to segment 0 */
    ResetHalState();
    RootInvalid = MakeMemoryRoot(0x10000UL, 0x45, 0x45, 0x30000000ULL, 0x30ffffffULL, TRUE, 0xe0000000000ULL);
    HalpConfigurePciRootBridge(&RootInvalid);
    CHECK(HalpArm64PciWindowCount == 0);
    CHECK(HalpArm64PciRootBridgeCount == 0);

    MockBars[2] = 0x301e0000UL;
    InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);
}

static void
TestDeviceTreeSegmentWindow(void)
{
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetHalState();
    MockFdtEnabled = TRUE;
    MockFdtSegment = 2;
    WriteBe32(&MockFdtBusRange[0], 0x45);
    WriteBe32(&MockFdtBusRange[4], 0x45);
    WriteBe32(&MockFdtRanges[0], 0x02000000UL);
    WriteBe32(&MockFdtRanges[4], 0x00000000UL);
    WriteBe32(&MockFdtRanges[8], 0x30000000UL);
    WriteBe32(&MockFdtRanges[12], (ULONG)(0xe0030000000ULL >> 32));
    WriteBe32(&MockFdtRanges[16], (ULONG)0xe0030000000ULL);
    WriteBe32(&MockFdtRanges[20], 0x00000000UL);
    WriteBe32(&MockFdtRanges[24], 0x01000000UL);
    MockFdtRangesLength = sizeof(MockFdtRanges);

    HalpAcpiMcfgFromDeviceTree(NULL);
    CHECK(HalpArm64PciWindowCount == 1);

    MockBars[2] = 0x301e0000UL;

    InitDevice(&Ext, &Dev, 2, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0xe00301e2000LL);

    InitDevice(&Ext, &Dev, 0, 0x45, 2, 0x2000);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x301e2000LL);
}

int
main(void)
{
    TestOrder0Then2();
    TestOrder2Then0();
    TestOnlyRoot2();
    TestImplicitIdentityRoot0();
    TestSameSegmentDedupAnd64BitPrefetch();
    TestIoWindowsAndSegmentBoundaries();
    TestDeviceTreeSegmentWindow();

    printf("pci.msix_translate_arm64_hal: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
