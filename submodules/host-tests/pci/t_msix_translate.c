/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PciPdoGetMsixTableAddress BAR bounds, overflow checks, and HalTranslateBusAddress translation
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

typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, *PLONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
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

/* Values from Windows WDK (wdm.h / iotypes.h) and drivers/bus/pci/pdo.c */
#define PCI_DEVICE_TYPE                     0x00
#define PCI_BRIDGE_TYPE                     0x01
#define PCI_CARDBUS_BRIDGE_TYPE             0x02
#define PCI_MULTIFUNCTION                   0x80
#define PCI_TYPE0_ADDRESSES                 6
#define PCI_TYPE1_ADDRESSES                 2
#define PCI_ADDRESS_IO_SPACE                0x00000001UL
#define PCI_ADDRESS_MEMORY_TYPE_MASK        0x00000006UL
#define PCI_TYPE_32BIT                      0x00000000UL
#define PCI_TYPE_20BIT                      0x00000002UL
#define PCI_TYPE_64BIT                      0x00000004UL
#define PCI_ADDRESS_MEMORY_PREFETCHABLE     0x00000008UL
#define PCI_ADDRESS_MEMORY_ADDRESS_MASK_64  0xfffffffffffffff0ULL
#define MAXLONGLONG                         0x7fffffffffffffffLL
#define FIELD_OFFSET(type, field)           ((ULONG)offsetof(type, field))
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

/* Mock PCI config space and HAL bus address translation state */
static ULONG MockBars[PCI_TYPE0_ADDRESSES];
static int MockReadCalls;
static ULONG MockReadOffsets[8];
static int MockFailReadAtCall; /* 1-based call index to fail, 0 = never */
static ULONG MockFailReadReturnLen;

static int MockTranslateCalls;
static INTERFACE_TYPE MockLastInterfaceType;
static ULONG MockLastBusKey;
static PHYSICAL_ADDRESS MockLastRawAddress;
static ULONG MockLastInAddressSpace;

static BOOLEAN MockTranslateResult;
static ULONG MockTranslateOutAddressSpace;
static LONGLONG MockTranslateAddOffset;
static BOOLEAN MockTranslateUseFixed;
static LONGLONG MockTranslateFixedAddress;

static void
ResetMocks(void)
{
    memset(MockBars, 0, sizeof(MockBars));
    MockReadCalls = 0;
    memset(MockReadOffsets, 0, sizeof(MockReadOffsets));
    MockFailReadAtCall = 0;
    MockFailReadReturnLen = 0;

    MockTranslateCalls = 0;
    MockLastInterfaceType = InterfaceTypeUndefined;
    MockLastBusKey = 0;
    MockLastRawAddress.QuadPart = 0;
    MockLastInAddressSpace = 0xFFFFFFFFU;

    MockTranslateResult = TRUE;
    MockTranslateOutAddressSpace = 0;
    MockTranslateAddOffset = 0x0e0000000000LL; /* LS7A2000 PCIe MEM window offset */
    MockTranslateUseFixed = FALSE;
    MockTranslateFixedAddress = 0;
}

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

    MockReadCalls++;
    if (MockReadCalls <= (int)(sizeof(MockReadOffsets) / sizeof(MockReadOffsets[0])))
        MockReadOffsets[MockReadCalls - 1] = Offset;

    if (MockFailReadAtCall == MockReadCalls)
        return MockFailReadReturnLen;

    CHECK(Offset >= 0x10 && (Offset - 0x10) % sizeof(ULONG) == 0);
    Index = (Offset - 0x10) / sizeof(ULONG);
    CHECK(Index < PCI_TYPE0_ADDRESSES);
    if (Index >= PCI_TYPE0_ADDRESSES)
        return 0;

    memcpy(Buffer, &MockBars[Index], sizeof(ULONG));
    return Length;
}

BOOLEAN
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    MockTranslateCalls++;
    MockLastInterfaceType = InterfaceType;
    MockLastBusKey = BusNumber;
    MockLastRawAddress = BusAddress;
    MockLastInAddressSpace = AddressSpace ? *AddressSpace : 0xFFFFFFFFU;

    if (!MockTranslateResult)
        return FALSE;

    if (AddressSpace)
        *AddressSpace = MockTranslateOutAddressSpace;

    if (TranslatedAddress)
    {
        if (MockTranslateUseFixed)
            TranslatedAddress->QuadPart = MockTranslateFixedAddress;
        else
            TranslatedAddress->QuadPart = BusAddress.QuadPart + MockTranslateAddOffset;
    }

    return TRUE;
}

/* Compile the REAL PciPdoGetMsixTableAddress extracted verbatim from drivers/bus/pci/pdo.c */
#include "pci_msix_translate_code.h"

static void
InitDevice(
    PPDO_DEVICE_EXTENSION Ext,
    PPCI_DEVICE Dev,
    UCHAR HeaderType,
    USHORT Segment,
    ULONG BusNumber,
    UCHAR Bir,
    ULONG Offset)
{
    memset(Ext, 0, sizeof(*Ext));
    memset(Dev, 0, sizeof(*Dev));
    Ext->PciDevice = Dev;
    Dev->PciConfig.HeaderType = HeaderType;
    Dev->Segment = Segment;
    Dev->BusNumber = BusNumber;
    Dev->SlotNumber.u.bits.DeviceNumber = 1;
    Dev->SlotNumber.u.bits.FunctionNumber = 0;
    Dev->MsixCapability = 0xA0;
    Dev->MsixTableBir = Bir;
    Dev->MsixTableOffset = Offset;
}

/* 1. 32-bit BAR translation on LS7A2000 (0x301e0000 -> 0x0e00301e0000), BusKey & AddressSpace */
static void
TestLs7a32BitTranslation(void)
{
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    /* LS7A2000 Segment 0, Bus 3, 32-bit BAR3 = 0x301e0000, offset 0 */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 3, 0);
    MockBars[3] = 0x301e0000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x0e00301e0000LL);
    CHECK(MockReadCalls == 1);
    CHECK(MockReadOffsets[0] == 0x10 + 3 * 4);
    CHECK(MockTranslateCalls == 1);
    CHECK(MockLastInterfaceType == PCIBus);
    CHECK(MockLastBusKey == ((0U << 8) | 3U));
    CHECK(MockLastInAddressSpace == 0);
    CHECK(MockLastRawAddress.QuadPart == 0x301e0000LL);

    /* Non-zero PCI segment (Segment 2, Bus 0x45), prefetchable flag masked off, non-zero offset */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE | PCI_MULTIFUNCTION, 2, 0x45, 2, 0x2000);
    MockBars[2] = 0x301e0000UL | PCI_ADDRESS_MEMORY_PREFETCHABLE;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x0e00301e2000LL);
    CHECK(MockLastBusKey == ((2U << 8) | 0x45U));
    CHECK(MockLastInAddressSpace == 0);
    CHECK(MockLastRawAddress.QuadPart == 0x301e2000LL);
}

/* 2. 64-bit BAR translation + non-zero MsixTableOffset */
static void
Test64BitBarAndOffset(void)
{
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 1, 0x12, 4, 0x4000);
    MockBars[4] = 0x301e0000UL | PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE;
    MockBars[5] = 0x00000003UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(MockReadCalls == 2);
    CHECK(MockReadOffsets[0] == 0x10 + 4 * 4);
    CHECK(MockReadOffsets[1] == 0x10 + 5 * 4);
    CHECK(MockLastInterfaceType == PCIBus);
    CHECK(MockLastBusKey == ((1U << 8) | 0x12U));
    CHECK(MockLastInAddressSpace == 0);
    CHECK(MockLastRawAddress.QuadPart == 0x00000003301e4000LL);
    CHECK(Out.QuadPart == 0x0e03301e4000LL);

    /* 64-bit BAR with low 32 bits == 0 (only type bits set) and high 32 bits != 0 is valid */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 1, 0, 0x1000);
    MockBars[0] = PCI_TYPE_64BIT;
    MockBars[1] = 0x00000001UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(MockLastRawAddress.QuadPart == 0x0000000100001000LL);
    CHECK(Out.QuadPart == 0x0e0100001000LL);
}

/* 3. Type-1 bridge BAR bounds and Type-0 endpoint BAR bounds */
static void
TestBarBounds(void)
{
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    /* Type-1 bridge: BIR=1 (32-bit) ok */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_BRIDGE_TYPE, 0, 0, 1, 0x100);
    MockBars[1] = 0x40000000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x0e0040000100LL);

    /* Type-1 bridge with multifunction bit: BIR=0 (64-bit) ok */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_BRIDGE_TYPE | PCI_MULTIFUNCTION, 0, 0, 0, 0x200);
    MockBars[0] = 0x40000000UL | PCI_TYPE_64BIT;
    MockBars[1] = 0x00000002UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x0e0240000200LL);

    /* Type-1 bridge: BIR=2 rejected */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_BRIDGE_TYPE, 0, 0, 2, 0);
    MockBars[2] = 0x40000000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 0);
    CHECK(MockTranslateCalls == 0);

    /* Type-1 bridge: 64-bit BAR at BIR=1 rejected */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_BRIDGE_TYPE, 0, 0, 1, 0);
    MockBars[1] = 0x40000000UL | PCI_TYPE_64BIT;
    MockBars[2] = 0x00000001UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 1);
    CHECK(MockTranslateCalls == 0);

    /* Type-0 endpoint: BIR=5 (32-bit) ok */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 4, 5, 0x800);
    MockBars[5] = 0x30200000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(Out.QuadPart == 0x0e0030200800LL);

    /* Type-0 endpoint: BIR=6 rejected */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 4, 6, 0);
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 0);

    /* Type-0 endpoint: 64-bit BAR at BIR=5 rejected */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 4, 5, 0);
    MockBars[5] = 0x30200000UL | PCI_TYPE_64BIT;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 1);
    CHECK(MockTranslateCalls == 0);

    /* Type-2 CardBus header rejected */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_CARDBUS_BRIDGE_TYPE, 0, 4, 0, 0);
    MockBars[0] = 0x30200000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 0);
}

/* 4 & 5. All failure paths: verify FALSE return AND TableAddress.QuadPart == 0 (pre-filled 0xDEADBEEF) */
static void
TestFailurePathsAndZeroing(void)
{
    PDO_DEVICE_EXTENSION Ext;
    PCI_DEVICE Dev;
    PHYSICAL_ADDRESS Out;

    /* NULL DeviceExtension */
    ResetMocks();
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(NULL, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);

    /* NULL TableAddress */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 0, 0, 0);
    CHECK(PciPdoGetMsixTableAddress(&Ext, NULL) == FALSE);

    /* NULL PciDevice */
    ResetMocks();
    memset(&Ext, 0, sizeof(Ext));
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);

    /* MsixCapability == 0 */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 0, 0, 0);
    Dev.MsixCapability = 0;
    MockBars[0] = 0x301e0000UL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 0);

    /* Unprogrammed BAR (0) */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* Unprogrammed 32-bit BAR with prefetchable attribute only (masked base == 0) */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0x100);
    MockBars[0] = PCI_ADDRESS_MEMORY_PREFETCHABLE;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* Unprogrammed 64-bit BAR (low has 64-bit flag only, high == 0 -> masked base == 0) */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0x100);
    MockBars[0] = PCI_TYPE_64BIT;
    MockBars[1] = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* IO BAR (PCI_ADDRESS_IO_SPACE) */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 1, 0);
    MockBars[1] = 0x0000C000UL | PCI_ADDRESS_IO_SPACE;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* Overflow: BarValue + MsixTableOffset > MAXLONGLONG */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0x1000);
    MockBars[0] = 0xFFFFF000UL | PCI_TYPE_64BIT;
    MockBars[1] = 0x7FFFFFFFUL; /* 0x7FFFFFFFFFFFF000 + 0x1000 = 0x8000000000000000 > MAXLONGLONG */
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* High 64-bit wraparound: BarValue > MAXLONGLONG */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0x2000);
    MockBars[0] = 0xFFFFF000UL | PCI_TYPE_64BIT;
    MockBars[1] = 0xFFFFFFFFUL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* Boundary check: BarValue + Offset == MAXLONGLONG - 0xFFF succeeds when HAL returns valid address */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0x1000);
    MockBars[0] = 0xFFFFE000UL | PCI_TYPE_64BIT;
    MockBars[1] = 0x7FFFFFFFUL;
    MockTranslateUseFixed = TRUE;
    MockTranslateFixedAddress = 0x7FFFFFFFFFFFF000LL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == TRUE);
    CHECK(MockLastRawAddress.QuadPart == 0x7FFFFFFFFFFFF000LL);
    CHECK(Out.QuadPart == 0x7FFFFFFFFFFFF000LL);

    /* PciReadDeviceConfig failure on LowPart */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL;
    MockFailReadAtCall = 1;
    MockFailReadReturnLen = 2; /* Short read */
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 0);

    /* PciReadDeviceConfig failure on HighPart of 64-bit BAR */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL | PCI_TYPE_64BIT;
    MockBars[1] = 0x00000001UL;
    MockFailReadAtCall = 2;
    MockFailReadReturnLen = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockReadCalls == 2);
    CHECK(MockTranslateCalls == 0);

    /* HalTranslateBusAddress failure (returns FALSE) */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL;
    MockTranslateResult = FALSE;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 1);

    /* HalTranslateBusAddress returns non-memory AddressSpace != 0 */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL;
    MockTranslateOutAddressSpace = 1;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
    CHECK(MockTranslateCalls == 1);

    /* HalTranslateBusAddress returns TranslatedAddress == 0 */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL;
    MockTranslateUseFixed = TRUE;
    MockTranslateFixedAddress = 0;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);

    /* HalTranslateBusAddress returns TranslatedAddress < 0 */
    ResetMocks();
    InitDevice(&Ext, &Dev, PCI_DEVICE_TYPE, 0, 3, 0, 0);
    MockBars[0] = 0x301e0000UL;
    MockTranslateUseFixed = TRUE;
    MockTranslateFixedAddress = -0x1000LL;
    Out.QuadPart = 0xDEADBEEFLL;
    CHECK(PciPdoGetMsixTableAddress(&Ext, &Out) == FALSE);
    CHECK(Out.QuadPart == 0);
}

int
main(void)
{
    TestLs7a32BitTranslation();
    Test64BitBarAndOffset();
    TestBarBounds();
    TestFailurePathsAndZeroing();

    printf("pci.msix_translate: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
