/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A stopped machine reads PCI configuration through the HAL's non-waiting path, never the locked one
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/kd64/kdbus.c"
#include <hostrt.h>

BOOLEAN KdEnteredDebugger;
static ULONG HelperResult, HalResult, HelperCalls, HalGetCalls, HalSetCalls;

ULONG NTAPI HalpKdReadPciConfig(ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(BusNumber == 0 && SlotNumber == 3 && Buffer && Offset == 0 && Length == 256);
    HelperCalls++;
    return HelperResult;
}

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)BusDataType; (void)BusNumber; (void)SlotNumber; (void)Buffer; (void)Offset; (void)Length;
    HalGetCalls++;
    return HalResult;
}

ULONG NTAPI HalSetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)BusDataType; (void)BusNumber; (void)SlotNumber; (void)Buffer; (void)Offset; (void)Length;
    HalSetCalls++;
    return HalResult;
}

static VOID Read(PCSTR Name, BOOLEAN Entered, BUS_DATA_TYPE Type, ULONG Helper, ULONG Hal,
                 NTSTATUS Status, ULONG Length, ULONG HelperCount, ULONG HalCount)
{
    UCHAR Buffer[256];
    ULONG Actual = 0x55;
    NTSTATUS Result;

    KdEnteredDebugger = Entered;
    HelperResult = Helper;
    HalResult = Hal;
    HelperCalls = HalGetCalls = 0;
    Result = KdpSysReadBusData(Type, 0, 3, 0, Buffer, sizeof(Buffer), &Actual);
    HOST_CHECK_MSG(Result == Status && Actual == Length && HelperCalls == HelperCount && HalGetCalls == HalCount,
                   "%s: status %#x length %u helper %u hal %u", Name, (unsigned)Result, Actual, HelperCalls, HalGetCalls);
}

int main(void)
{
    ULONG Actual = 0;
    UCHAR Buffer[4];

    Read("stopped, PCI lock held", TRUE, PCIConfiguration, MAXULONG, 64, STATUS_DEVICE_BUSY, 0, 1, 0);
    Read("stopped, PCI read", TRUE, PCIConfiguration, 64, 0, STATUS_SUCCESS, 64, 1, 0);
    Read("stopped, PCI slot empty", TRUE, PCIConfiguration, 0, 64, STATUS_UNSUCCESSFUL, 0, 1, 0);
    Read("stopped, CMOS", TRUE, Cmos, MAXULONG, 16, STATUS_SUCCESS, 16, 0, 1);
    Read("running, PCI", FALSE, PCIConfiguration, MAXULONG, 32, STATUS_SUCCESS, 32, 0, 1);
    Read("running, PCI slot empty", FALSE, PCIConfiguration, 64, 0, STATUS_UNSUCCESSFUL, 0, 0, 1);

    HalResult = 4;
    HalSetCalls = 0;
    HOST_CHECK(KdpSysWriteBusData(PCIConfiguration, 0, 3, 0, Buffer, sizeof(Buffer), &Actual) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Actual == 4 && HalSetCalls == 1, "write: length %u, %u calls", Actual, HalSetCalls);
    HalResult = 0;
    HOST_CHECK(KdpSysWriteBusData(PCIConfiguration, 0, 3, 0, Buffer, sizeof(Buffer), &Actual) == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Actual == 0, "failed write: length %u", Actual);
    return HOST_CHECK_DONE();
}
