/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Map registers for the crash dump: two sets for every adapter, with a count of their users
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

static ULONG GrantedRegisters;

static IO_ALLOCATION_ACTION NTAPI Granted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    *(PVOID *)Context = MapRegisterBase;
    GrantedRegisters++;
    return DeallocateObjectKeepRegisters;
}

/* The pool starts with 16 registers; without memory a request for some of them shows whether that many are free */
static BOOLEAN AreFree(PADAPTER_OBJECT Adapter, ULONG Count)
{
    DEVICE_OBJECT *Device = calloc(1, sizeof(*Device));
    LONG FailAfter = ContiguousFailAfter;
    KIRQL OldIrql;
    PVOID Base = NULL;

    ContiguousFailAfter = 0;
    GrantedRegisters = 0;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HOST_CHECK(IoAllocateAdapterChannel(Adapter, Device, Count, Granted, &Base) == STATUS_SUCCESS);
    if (GrantedRegisters)
        IoFreeMapRegisters(Adapter, Base, Count);
    KeLowerIrql(OldIrql);
    ContiguousFailAfter = FailAfter;
    return GrantedRegisters != 0;
}

static VOID TestSimple(VOID)
{
    PADAPTER_OBJECT Adapter, Free;
    ULONG Count = 5;
    PVOID Base;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 7 * PAGE_SIZE), NULL);
    Free = (PADAPTER_OBJECT)GetAdapter(MasterDescription(64, TRUE, 7 * PAGE_SIZE), NULL);
    HOST_CHECK(!HalAllocateCrashDumpRegisters(Free, &Count) && Count == 5);
    Base = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK(Base && Count == 5);
    IoFreeMapRegisters(Adapter, Base, Count);
    Count = 9;
    Base = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK_MSG(!Base && !Count, "%u registers beyond the limit", Count);
}

static VOID TestSimpleWithoutMemory(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Count = 16;
    PVOID Base, Second;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    ContiguousFailAfter = 0;
    Base = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK(Base && Count == 16);
    Second = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK_MSG(!Second && !Count, "registers in use are given to the dump: %p, %p", Base, Second);
    ContiguousFailAfter = -1;
    Count = 16;
    Second = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK(Second && Second != Base && Count == 16);
    HOST_CHECK(!LocksHeld && HostIrql == PASSIVE_LEVEL);
}

static VOID TestParameters(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available;
    PVOID Base;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 7 * PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(NULL, 1, 0, &Base, &Available) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 0, 0, &Base, &Available) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 1, 2, &Base, &Available) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 9, 0, &Base, &Available) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(NULL, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 2) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_UNSUCCESSFUL);
}

static VOID TestMissingResults(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available;
    PVOID Base;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 7 * PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 1, 0, NULL, &Available) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 1, 0, &Base, NULL) == STATUS_INVALID_PARAMETER);
}

static VOID TestSets(VOID)
{
    PADAPTER_OBJECT First, Second;
    ULONG Available = 0;
    PVOID Small, Big, Other, Again;

    InitializeDma();
    First = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    Second = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(First, 4, HalDmaCrashDumpRegisterSet1, &Small, &Available) == STATUS_SUCCESS);
    HOST_CHECK(Small && Available == 4);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Second, 2, HalDmaCrashDumpRegisterSet1, &Other, &Available) == STATUS_SUCCESS);
    HOST_CHECK(Other != Small && Available == 2);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(First, 1, HalDmaCrashDumpRegisterSet2, &Again, &Available) == STATUS_SUCCESS);
    HOST_CHECK(Again != Small && Again != Other);
    HOST_CHECK_MSG(!AreFree(Second, 11), "the registers of one adapter are free after a request of another");
}

static VOID TestUseCount(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available = 0;
    PVOID First, Second;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 16, 0, &First, &Available) == STATUS_SUCCESS && Available == 16);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 3, 0, &Second, &Available) == STATUS_SUCCESS && Available == 3);
    HOST_CHECK_MSG(First == Second, "a set that is large enough moves");
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_SUCCESS);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 1) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_SUCCESS);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(AreFree(Adapter, 16));
}

static VOID TestLargerSet(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available = 0;
    PVOID First, Second;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 1, 0, &First, &Available) == STATUS_SUCCESS);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 16, 0, &Second, &Available) == STATUS_SUCCESS);
    HOST_CHECK(First && Second && Second != First && Available == 16);
    ContiguousFailAfter = 0;
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_SUCCESS);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_SUCCESS);
    HOST_CHECK(AreFree(Adapter, 16));
}

static VOID TestSetWithoutMemory(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available = 0;
    PVOID First, Second;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    ContiguousFailAfter = 0;
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 12, 0, &First, &Available) == STATUS_SUCCESS);
    HOST_CHECK_MSG(HalDmaAllocateCrashDumpRegistersEx(Adapter, 12, 1, &Second, &Available) == STATUS_INSUFFICIENT_RESOURCES,
                   "both sets share registers: %p, %p", First, Second);
}

static VOID TestWithoutNeed(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Available = 0;
    PVOID Base = (PVOID)1;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 100, 0, &Base, &Available) == STATUS_SUCCESS);
    HOST_CHECK(!Base && Available == 100);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_SUCCESS);
    HOST_CHECK(HalDmaFreeCrashDumpRegistersEx(Adapter, 0) == STATUS_UNSUCCESSFUL);
}

/* The processors stand still: a lock that one of them held stays held */
static VOID TestHighLevel(VOID)
{
    PADAPTER_OBJECT Adapter;
    ULONG Count = 2, Available;
    PVOID First, Second;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(32, TRUE, 15 * PAGE_SIZE), NULL);
    HostIrql = HIGH_LEVEL;
    ContiguousCalls = 0;
    First = HalAllocateCrashDumpRegisters(Adapter, &Count);
    HOST_CHECK(First && Count == 2);
    HOST_CHECK(HalDmaAllocateCrashDumpRegistersEx(Adapter, 14, 0, &Second, &Available) == STATUS_SUCCESS);
    HOST_CHECK(Second && Second != First);
    Count = 1;
    HOST_CHECK(!HalAllocateCrashDumpRegisters(Adapter, &Count) && !Count);
    HOST_CHECK(!ContiguousCalls && HostIrql == HIGH_LEVEL);
}

int main(void)
{
    RUN_CASE(TestSimple);
    RUN_CASE(TestSimpleWithoutMemory);
    RUN_CASE(TestParameters);
    RUN_CASE(TestMissingResults);
    RUN_CASE(TestSets);
    RUN_CASE(TestUseCount);
    RUN_CASE(TestLargerSet);
    RUN_CASE(TestSetWithoutMemory);
    RUN_CASE(TestWithoutNeed);
    RUN_CASE(TestHighLevel);
    return HOST_CHECK_DONE();
}
