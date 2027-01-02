/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the address and data the ARM HAL returns for the messages of a PCI function behind an ITS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/halarm64.c"
#include "ntos/hal/armcommon/sysinfo.c"
#include <hostrt.h>

#define TRANSLATER 0x123456780ULL
#define SPI_BASE 64
#define SPI_COUNT 32
#define FRAME_BASE 0x8020000ULL
#define DOORBELL 0x1F0001000ULL
#define NEVER MAXULONG
#define UNTOUCHED 0x5A5A5A5AULL

BOOLEAN HalpGicItsPresent, HalpGicMsiPresent;
ULONGLONG HalpGicMsiFrameBase = FRAME_BASE;
USHORT HalpGicMsiSpiBase = SPI_BASE, HalpGicMsiSpiCount = SPI_COUNT;
const HAL_ARM64_MSI_DOORBELL *HalpArm64MsiDoorbell;
static const HAL_ARM64_INTERRUPT_CONTROLLER Controller = { .Name = "test", .DeliversToAnyProcessor = TRUE };
const HAL_ARM64_INTERRUPT_CONTROLLER *HalpArm64InterruptController = &Controller;
static ULONG Mapped, FailingEvent = NEVER;

KAFFINITY NTAPI KeQueryActiveProcessors(VOID) { return 0xF; }
ULONG NTAPI KeGetCurrentProcessorNumber(VOID) { return 0; }

NTSTATUS
HalpGicItsAllocateMsi(ULONG DeviceId, ULONG EventId, ULONG NrEvents, ULONG TargetCpu, ULONG RequestedLpi, PULONG Lpi,
                      PPHYSICAL_ADDRESS MsiAddress, PULONG MsiData)
{
    HOST_CHECK(EventId < NrEvents);
    if (EventId == FailingEvent)
        return STATUS_INSUFFICIENT_RESOURCES;
    ++Mapped;
    *Lpi = RequestedLpi;
    MsiAddress->QuadPart = TRANSLATER;
    *MsiData = EventId;
    return STATUS_SUCCESS;
}

static HAL_REQUESTER_ROUTING_INFO Info;

static NTSTATUS
Route(USHORT Requester, ULONG Vector, ULONG First, ULONG Count)
{
    memset(&Info, 0, sizeof(Info));
    Info.Routing.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
    Info.Routing.Flags = HAL_MSI_ROUTING_REQUESTER;
    Info.Routing.MessageCount = Count;
    Info.Routing.Vector = Vector;
    Info.Routing.TargetProcessors = 1;
    Info.Routing.MessageAddress.QuadPart = UNTOUCHED;
    Info.RequesterId = Requester;
    Info.MessageIndex = First;
    Info.RequesterMessages = 8;
    Mapped = 0;
    return HalGetMessageRoutingInfo(&Info.Routing);
}

#define CHECK_ROUTE(Requester, Vector, First, Count, Address, Data) \
    do { NTSTATUS Status = Route(Requester, Vector, First, Count); \
         HOST_CHECK_MSG(Status == STATUS_SUCCESS && (ULONGLONG)Info.Routing.MessageAddress.QuadPart == (Address) && \
                        Info.Routing.MessageData == (Data), "vector %lu: status 0x%lx, address 0x%llx, data %u", \
                        (unsigned long)(Vector), (unsigned long)Status, \
                        (unsigned long long)Info.Routing.MessageAddress.QuadPart, Info.Routing.MessageData); \
    } while (0)

static void
TestOtherControllers(void)
{
    static const HAL_ARM64_MSI_DOORBELL Doorbell =
    {
        .Name = "test",
        .Address = DOORBELL,
        .FirstVector = 512,
        .VectorCount = 16
    };

    HalpGicMsiPresent = TRUE;
    CHECK_ROUTE(0x0100, SPI_BASE + 3, 0, 1, FRAME_BASE + HAL_ARM64_GICV2M_SETSPI, SPI_BASE + 3);
    HOST_CHECK(Mapped == 0);
    HalpGicMsiPresent = FALSE;

    HalpArm64MsiDoorbell = &Doorbell;
    CHECK_ROUTE(0x0100, 512 + 5, 0, 1, DOORBELL, 5);
    HOST_CHECK(Mapped == 0);
    HalpArm64MsiDoorbell = NULL;
}

int main(void)
{
    ULONG Index, Next = HAL_ARM64_LPI_BASE + HALP_ARM64_MSI_ROUTE_CACHE_SIZE;

    TestOtherControllers();

    HalpGicItsPresent = TRUE;
    for (Index = 0; Index < HALP_ARM64_MSI_ROUTE_CACHE_SIZE; Index++)
        CHECK_ROUTE((USHORT)(0x0200 + Index / 8), HAL_ARM64_LPI_BASE + Index, Index % 8, 1, TRANSLATER, Index % 8);

    CHECK_ROUTE(0x0300, Next, 0, 1, TRANSLATER, 0);
    CHECK_ROUTE(0x0300, Next + 1, 1, 1, TRANSLATER, 1);
    CHECK_ROUTE(0x0400, HAL_ARM64_LPI_BASE, 2, 1, TRANSLATER, 2);

    CHECK_ROUTE(0x0500, Next + 8, 0, 4, TRANSLATER, 0);
    HOST_CHECK(Mapped == 4);
    CHECK_ROUTE(0x0500, Next + 12, 4, 4, TRANSLATER, 4);
    HOST_CHECK(Mapped == 4);

    FailingEvent = 2;
    HOST_CHECK(!NT_SUCCESS(Route(0x0600, Next + 16, 0, 4)));
    HOST_CHECK(Mapped == 2 && Info.Routing.MessageAddress.QuadPart == UNTOUCHED && Info.Routing.MessageData == 0);

    return HOST_CHECK_DONE();
}
