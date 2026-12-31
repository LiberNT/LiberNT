/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PciPdoIoBarReachable encodes PCI segment and bus in BusKey and checks AddressSpace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define FALSE 0
#define TRUE 1

typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef UCHAR BOOLEAN;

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

typedef struct _PCI_DEVICE
{
    ULONG BusNumber;
    USHORT Segment;
} PCI_DEVICE, *PPCI_DEVICE;

static int Checks;
static int Failures;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #c); } } while (0)

static int MockCalls;
static INTERFACE_TYPE MockInterfaceType;
static ULONG MockBusKey;
static LONGLONG MockBusAddress;
static ULONG MockInSpace;
static BOOLEAN MockResult;
static ULONG MockOutSpace;
static ULONG MockExpectedBusKey;

static void
ResetMock(BOOLEAN Result, ULONG OutSpace, ULONG ExpectedBusKey)
{
    MockCalls = 0;
    MockInterfaceType = InterfaceTypeUndefined;
    MockBusKey = 0;
    MockBusAddress = 0;
    MockInSpace = 0xFFFFFFFFU;
    MockResult = Result;
    MockOutSpace = OutSpace;
    MockExpectedBusKey = ExpectedBusKey;
}

static BOOLEAN
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    MockCalls++;
    MockInterfaceType = InterfaceType;
    MockBusKey = BusNumber;
    MockBusAddress = BusAddress.QuadPart;
    MockInSpace = AddressSpace ? *AddressSpace : 0xFFFFFFFFU;

    if (!MockResult || BusNumber != MockExpectedBusKey)
        return FALSE;

    if (AddressSpace)
        *AddressSpace = MockOutSpace;
    if (TranslatedAddress)
        TranslatedAddress->QuadPart = BusAddress.QuadPart;
    return TRUE;
}

#include "pci_io_bar_reachable_code.h"

int
main(void)
{
    PCI_DEVICE Dev;

    ResetMock(TRUE, 1, 0);
    CHECK(PciPdoIoBarReachable(NULL, 0x1200ULL) == FALSE);
    CHECK(MockCalls == 0);

    /* Segment 2, bus 0x45 with native I/O space (AddressSpace stays 1) */
    memset(&Dev, 0, sizeof(Dev));
    Dev.Segment = 2;
    Dev.BusNumber = 0x45;
    ResetMock(TRUE, 1, (2U << 8) | 0x45U);
    CHECK(PciPdoIoBarReachable(&Dev, 0x1200ULL) == TRUE);
    CHECK(MockCalls == 1);
    CHECK(MockInterfaceType == PCIBus);
    CHECK(MockBusKey == ((2U << 8) | 0x45U));
    CHECK(MockBusAddress == 0x1200LL);
    CHECK(MockInSpace == 1);

    /* Segment 0 device does not match segment 2 window */
    Dev.Segment = 0;
    Dev.BusNumber = 0x45;
    ResetMock(TRUE, 1, (2U << 8) | 0x45U);
    CHECK(PciPdoIoBarReachable(&Dev, 0x1200ULL) == FALSE);
    CHECK(MockCalls == 1);
    CHECK(MockBusKey == ((0U << 8) | 0x45U));

    /* MMIO-translated I/O (AddressSpace becomes 0, as on ARM64) returns FALSE */
    Dev.Segment = 2;
    Dev.BusNumber = 0x45;
    ResetMock(TRUE, 0, (2U << 8) | 0x45U);
    CHECK(PciPdoIoBarReachable(&Dev, 0x1200ULL) == FALSE);
    CHECK(MockCalls == 1);
    CHECK(MockBusKey == ((2U << 8) | 0x45U));

    /* Maximum 16-bit segment 0xFFFF encodes cleanly without upper-bus overflow */
    Dev.Segment = 0xFFFFU;
    Dev.BusNumber = 0x1FFU;
    ResetMock(TRUE, 1, (0xFFFFU << 8) | 0xFFU);
    CHECK(PciPdoIoBarReachable(&Dev, 0x2000ULL) == TRUE);
    CHECK(MockBusKey == ((0xFFFFU << 8) | 0xFFU));

    printf("pci.io_bar_reachable: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
