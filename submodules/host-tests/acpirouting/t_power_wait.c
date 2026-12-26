/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device power transitions whose firmware methods sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"

static BUS_DEVICE DeviceA, DeviceB;
static PEER Peer;
static PBUS_DEVICE PeerDevice;
static DEVICE_POWER_STATE PeerState;

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }

static VOID
Attach(PBUS_DEVICE Device, PCSTR Path)
{
    *Device = (BUS_DEVICE){.Parent = &Bus, .Node = Firmware(Path), .PowerState = PowerDeviceD3};
    Device->Node->Binding = Device;
}

static NTSTATUS
Switch(PVOID Parameter)
{
    return LbpSetPower(Parameter, PeerState, FALSE);
}

static VOID
SwitchPeer(VOID)
{
    StartPeer(&Peer, Switch, PeerDevice);
}

static VOID
StopBus(VOID)
{
    LbpStopAml(&Bus, TRUE);
}

static VOID
Reset(VOID)
{
    Firmware("\\RON")->Value.Number = Firmware("\\ROFF")->Value.Number = 0;
    Firmware("\\DON")->Value.Number = Firmware("\\DOFF")->Value.Number = 0;
    Slept = 0;
    DuringSleep = NULL;
}

static VOID
TestSleep(VOID)
{
    Reset();
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0);
    HOST_CHECK(Read("\\RON") == 1 && Read("\\DON") == 1 && Slept == 30);
    HOST_CHECK(Firmware("\\_SB.PWRA")->PowerUsers == 1);

    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3);
    HOST_CHECK(Read("\\ROFF") == 1 && Read("\\DOFF") == 1 && Slept == 75);
    HOST_CHECK(!Firmware("\\_SB.PWRA")->PowerUsers);
}

/* The other device needs the resource while its _ON or _OFF sleeps */
static VOID
TestShared(VOID)
{
    Reset();
    PeerDevice = &DeviceB;
    PeerState = PowerDeviceD0;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0 && DeviceB.PowerState == PowerDeviceD0);
    HOST_CHECK(Read("\\RON") == 1 && Firmware("\\_SB.PWRA")->PowerUsers == 2);

    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Read("\\ROFF") && Firmware("\\_SB.PWRA")->PowerUsers == 1);
    DeviceB.PowerState = PowerDeviceD3;
    DuringSleep = NULL;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Read("\\ROFF") == 1);

    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    PeerDevice = &DeviceA;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0 && DeviceB.PowerState == PowerDeviceD3);
    HOST_CHECK(Read("\\RON") == 3 && Read("\\ROFF") == 2 && Firmware("\\_SB.PWRA")->PowerUsers == 1);
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
}

/* Two transitions of one device: the second one waits and then has the last word */
static VOID
TestSameDevice(VOID)
{
    Reset();
    PeerDevice = &DeviceA;
    PeerState = PowerDeviceD3;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3 && Read("\\DON") == 1 && Read("\\DOFF") == 1);
    HOST_CHECK(Read("\\RON") == 1 && Read("\\ROFF") == 1 && !Firmware("\\_SB.PWRA")->PowerUsers);
}

static VOID
TestRemoval(VOID)
{
    Reset();
    DuringSleep = StopBus;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3 && !DeviceA.Power && !Firmware("\\_SB.PWRA")->PowerTransition);
    HOST_CHECK(!Read("\\RON") && !Firmware("\\_SB.PWRA")->PowerUsers);
    LbpStopAml(&Bus, FALSE);
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    LbpReleasePower(&DeviceA);
    HOST_CHECK(Read("\\ROFF") == 1 && !DeviceA.Power && !Firmware("\\_SB.PWRA")->PowerUsers);
}

int
main(void)
{
    LoadFirmware(TEST_AML);
    Attach(&DeviceA, "\\_SB.DEVA");
    Attach(&DeviceB, "\\_SB.DEVB");
    TestSleep();
    TestShared();
    TestSameDevice();
    TestRemoval();
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
