/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI namespace lookup and removal on overlapping bus numbers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>

typedef void VOID;
typedef uint32_t ULONG;
typedef struct _BUS_DEVICE
{
    struct _BUS_DEVICE *NextFunction, *Parent;
    struct { int OwnerThread; } Lock;
    int Pci, Fdo;
    AML_NODE *Node;
    ULONG Segment, BusNumber;
    struct { struct { struct { ULONG DeviceNumber, FunctionNumber; } bits; } u; } SlotNumber;
} BUS_DEVICE, *PBUS_DEVICE;

unsigned int HostChecks, HostCheckFailures;
static PBUS_DEVICE LbpFunctions;
static int Locked, WakeResets;
#define KeGetCurrentThread() 1
#define ASSERT HOST_CHECK
#define MAXUSHORT UINT16_MAX
#define MAXUCHAR UINT8_MAX
#define PCI_MAX_DEVICES 32
#define PCI_MAX_FUNCTION 8

static void LbpAcquireAml(void)
{
    HOST_CHECK(!Locked);
    Locked = 1;
}

static void LbpReleaseAml(void)
{
    HOST_CHECK(Locked);
    Locked = 0;
}

static void LbpResetWake(PBUS_DEVICE Device)
{
    HOST_CHECK(Locked && LbpFunctions == Device);
    WakeResets++;
}

#include "scope.h"

int main(void)
{
    AML_NODE Nodes[2] = {0};
    BUS_DEVICE Acpi = {0}, Bus = {0}, A = {0}, B;

    Acpi.Fdo = 1;
    Bus.Fdo = Bus.Pci = Bus.Lock.OwnerThread = 1;
    A.Parent = &Bus;
    A.Pci = 1;
    A.Node = &Nodes[0];
    A.BusNumber = 3;
    A.SlotNumber.u.bits.DeviceNumber = 5;
    B = A;
    B.Segment = 0xffff;
    B.Node = &Nodes[1];
    LbpBindFunction(&A);
    LbpBindFunction(&B);
    LbpAcquireAml();
    HOST_CHECK(WakeResets == 2);
    HOST_CHECK(LbpPciScope(&Acpi, 0, 3, 5, 0) == A.Node);
    HOST_CHECK(LbpPciScope(&Acpi, 0xffff, 3, 5, 0) == B.Node);
    HOST_CHECK(LbpPciScope(&A, 0xffff, 3, 5, 0) == A.Node);
    HOST_CHECK(!LbpPciScope(&Acpi, 0x10000, 3, 5, 0));
    HOST_CHECK(!LbpPciScope(&Acpi, 0, 3, 5, 8));
    HOST_CHECK(!LbpPciScope(&Bus, 0, 3, 5, 0));
    LbpReleaseAml();
    LbpUnbindFunction(&A);
    LbpAcquireAml();
    HOST_CHECK(!LbpPciScope(&Acpi, 0, 3, 5, 0));
    HOST_CHECK(LbpPciScope(&Acpi, 0xffff, 3, 5, 0) == B.Node);
    LbpReleaseAml();
    LbpUnbindFunction(&B);
    HOST_CHECK(!Locked && !LbpFunctions && !A.NextFunction && !B.NextFunction);
    return HOST_CHECK_DONE();
}
