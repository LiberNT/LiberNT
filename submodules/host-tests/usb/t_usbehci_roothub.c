/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The root hub of the EHCI miniport, on a model of the controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci_fixture.h"

#define PORT(Number) HwOp(OP_PORT + ((Number) - 1) * 4)
#define LOW 1
#define FULL 2
#define HIGH 3

/* Bits of the port status and of its changes, USB 2.0 11.24.2.7 */
#define CONNECTED 0x0001
#define ENABLED 0x0002
#define SUSPENDED 0x0004
#define OVERCURRENT 0x0008
#define IN_RESET 0x0010
#define POWERED 0x0100
#define LOW_SPEED 0x0200
#define HIGH_SPEED 0x0400
#define CONNECT_CHANGE 0x00010000
#define ENABLE_CHANGE 0x00020000
#define SUSPEND_CHANGE 0x00040000
#define OVERCURRENT_CHANGE 0x00080000
#define RESET_CHANGE 0x00100000
#define KNOWN 0x001F071F

static VOID SetPort(ULONG Port, ULONG Value) { HwSetOp(OP_PORT + (Port - 1) * 4, Value); }

static ULONG GetStatus(USHORT Port)
{
    USB_PORT_STATUS_AND_CHANGE Status;

    Status.AsUlong32 = 0xCCCCCCCC;
    HOST_CHECK(Packet->RH_GetPortStatus(Extension, Port, &Status) == MP_STATUS_SUCCESS);
    return Status.AsUlong32;
}

static VOID StatusIs(USHORT Port, ULONG Expected, PCSTR Name)
{
    ULONG Status = GetStatus(Port) & KNOWN;

    HOST_CHECK_MSG(Status == Expected, "%s: port %u has status %#x, not %#x", Name, Port, Status, Expected);
}

static BOOLEAN IsAtCompanion(USHORT Port)
{
    USB_PORT_STATUS_AND_CHANGE Status;

    Packet->RH_GetPortStatus(Extension, Port, &Status);
    HOST_CHECK(!(PORT(Port) & 0x2000) == !(Status.PortStatus.Usb20PortStatus.Reserved1 & USB20_PORT_STATUS_RESERVED1_OWNED_BY_COMPANION));
    return (PORT(Port) & 0x2000) != 0;
}

/* What the hub driver does with a change, after it has read the status */
static VOID ClearChanges(USHORT Port)
{
    GetStatus(Port);
    Packet->RH_ClearFeaturePortConnectChange(Extension, Port);
    Packet->RH_ClearFeaturePortEnableChange(Extension, Port);
    Packet->RH_ClearFeaturePortSuspendChange(Extension, Port);
    Packet->RH_ClearFeaturePortOvercurrentChange(Extension, Port);
    Packet->RH_ClearFeaturePortResetChange(Extension, Port);
    HOST_CHECK(!(GetStatus(Port) >> 16));
}

static VOID Start(VOID)
{
    StartController();
    PowerPorts();
    HwRun(16);
    Packet->RH_EnableIrq(Extension);
}

static VOID Reset(USHORT Port, PCSTR Name)
{
    ULONG Waits;

    RootHubCalls = 0;
    HOST_CHECK_MSG(Packet->RH_SetFeaturePortReset(Extension, Port) == MP_STATUS_SUCCESS, "%s: the reset is refused", Name);
    for (Waits = 0; Waits < 400 && !(GetStatus(Port) & RESET_CHANGE); Waits++)
        RunCallbacks(1);
    HOST_CHECK_MSG(Waits < 400, "%s: the reset of port %u never ends", Name, Port);
    HOST_CHECK_MSG(RootHubCalls, "%s: nobody tells the hub driver about the end of the reset", Name);
}

static VOID TestDescription(VOID)
{
    USBPORT_ROOT_HUB_DATA Data;
    USB_HUB_STATUS_AND_CHANGE HubStatus;
    USHORT Status, Port;
    ULONG Power;

    for (Power = 0; Power < 2; Power++)
    {
        HwPorts = 15;
        HwPortPower = Power;
        Start();
        memset(&Data, 0xCC, sizeof(Data));
        Packet->RH_GetRootHubData(Extension, &Data);
        HOST_CHECK_MSG(Data.NumberOfPorts == 15 && Data.PowerOnToPowerGood == 2, "%u ports, power is good after %u", Data.NumberOfPorts,
                       Data.PowerOnToPowerGood);
        HOST_CHECK(!Data.HubControlCurrent);
        HOST_CHECK_MSG(Data.HubCharacteristics.AsUSHORT == Power, "characteristics %#x", Data.HubCharacteristics.AsUSHORT);
        Status = 0xCCCC;
        HOST_CHECK(Packet->RH_GetStatus(Extension, &Status) == MP_STATUS_SUCCESS && Status == USB_GETSTATUS_SELF_POWERED);
        HubStatus.AsUlong32 = 0xCCCCCCCC;
        HOST_CHECK(Packet->RH_GetHubStatus(Extension, &HubStatus) == MP_STATUS_SUCCESS && !HubStatus.AsUlong32);
        for (Port = 1; Port <= 15; Port++)
            StatusIs(Port, POWERED, "no device");
        Packet->StopController(Extension, TRUE);
    }
}

static VOID TestConnect(VOID)
{
    USHORT Port;

    HwPorts = 15;
    Start();
    for (Port = 1; Port <= 15; Port++)
    {
        HwPlug(Port, HIGH);
        StatusIs(Port, CONNECTED | POWERED | CONNECT_CHANGE, "arrival");
        StatusIs(Port, CONNECTED | POWERED | CONNECT_CHANGE, "arrival, second look");
        Packet->RH_ClearFeaturePortConnectChange(Extension, Port);
        StatusIs(Port, CONNECTED | POWERED, "arrival, known");
        HwPlug(Port, 0);
        StatusIs(Port, POWERED | CONNECT_CHANGE, "removal");
        Packet->RH_ClearFeaturePortConnectChange(Extension, Port);
        StatusIs(Port, POWERED, "removal, known");

        /* The change bit can be lost with the power, the state tells it as well */
        HwPlug(Port, HIGH);
        SetPort(Port, PORT(Port) & ~2);
        StatusIs(Port, CONNECTED | POWERED | CONNECT_CHANGE, "arrival without a change bit");
        Packet->RH_ClearFeaturePortConnectChange(Extension, Port);
        StatusIs(Port, CONNECTED | POWERED, "arrival without a change bit, known");
    }
}

static VOID TestResetHighSpeed(VOID)
{
    USHORT Port;

    HwPorts = 15;
    Start();
    for (Port = 1; Port <= 15; Port += 7)
    {
        HwPlug(Port, HIGH);
        ClearChanges(Port);
        HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, Port) == MP_STATUS_SUCCESS);
        HOST_CHECK(GetStatus(Port) & IN_RESET);
        RunCallbacks(20);
        HOST_CHECK(!(GetStatus(Port) & RESET_CHANGE));
        Reset(Port, "high speed");
        StatusIs(Port, CONNECTED | ENABLED | POWERED | HIGH_SPEED | RESET_CHANGE, "high speed after a reset");
        HOST_CHECK_MSG(HwPortResets[Port] && HwPortResetTime[Port] >= 50000 && HwPortResetTime[Port] < 100000, "%u resets, the last for %u us",
                       HwPortResets[Port], HwPortResetTime[Port]);
        HOST_CHECK(!IsAtCompanion(Port));
        ClearChanges(Port);
        StatusIs(Port, CONNECTED | ENABLED | POWERED | HIGH_SPEED, "high speed in use");

        /* Once more, as after an error */
        Reset(Port, "high speed again");
        StatusIs(Port, CONNECTED | ENABLED | POWERED | HIGH_SPEED | RESET_CHANGE, "high speed after another reset");
        ClearChanges(Port);
        Packet->RH_ClearFeaturePortEnable(Extension, Port);
        StatusIs(Port, CONNECTED | POWERED, "high speed, disabled");
        HwPlug(Port, 0);
        ClearChanges(Port);
    }
}

/* EHCI 4.2.2: whoever does not answer the chirp belongs to the companion controller */
static VOID TestResetOthers(VOID)
{
    Start();
    HwPlug(1, FULL);
    ClearChanges(1);
    HOST_CHECK(!IsAtCompanion(1));
    Reset(1, "full speed");
    HOST_CHECK_MSG(IsAtCompanion(1), "the full speed device stays, port %#x", PORT(1));
    HOST_CHECK(HwPortResets[1] == 1);
    ClearChanges(1);
    StatusIs(1, POWERED, "full speed, at the companion");

    /* As long as the hub driver does not know the device, the port stays */
    HwPlug(2, LOW);
    Reset(2, "unknown device");
    HOST_CHECK_MSG(!IsAtCompanion(2) && (GetStatus(2) & CONNECT_CHANGE), "a device that is not known yet goes to the companion");
    HwPortResets[2] = 0;
    ClearChanges(2);
    Reset(2, "low speed");
    HOST_CHECK_MSG(IsAtCompanion(2), "the low speed device stays, port %#x", PORT(2));
    HOST_CHECK_MSG(!HwPortResets[2], "the low speed device gets %u resets first", HwPortResets[2]);
    ClearChanges(2);

    Reset(3, "no device");
    HOST_CHECK(!IsAtCompanion(3));
    StatusIs(3, POWERED | RESET_CHANGE, "no device after a reset");
    ClearChanges(3);

    /* The port of the companion is not ours */
    Reset(1, "at the companion");
    HOST_CHECK(IsAtCompanion(1) && HwPortResets[1] == 1);

    /* Pulled out in the middle */
    HwPlug(4, HIGH);
    ClearChanges(4);
    HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, 4) == MP_STATUS_SUCCESS);
    RunCallbacks(10);
    HwPlug(4, 0);
    RunCallbacks(200);
    HOST_CHECK(!IsAtCompanion(4) && !(PORT(4) & 0x100));
    HOST_CHECK(GetStatus(4) & RESET_CHANGE);
    HOST_CHECK(GetStatus(4) & CONNECT_CHANGE);
    ClearChanges(4);

    /* Another device in its place, before the end of the recovery */
    HwPlug(4, HIGH);
    ClearChanges(4);
    HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, 4) == MP_STATUS_SUCCESS);
    RunCallbacks(70);
    HwPlug(4, HIGH);
    RunCallbacks(100);
    HOST_CHECK_MSG(!IsAtCompanion(4), "a new device goes to the companion with the reset of the old one");
    HOST_CHECK((GetStatus(4) & (CONNECTED | CONNECT_CHANGE | RESET_CHANGE)) == (CONNECTED | CONNECT_CHANGE | RESET_CHANGE));
}

static VOID TestResetFailures(VOID)
{
    ULONG64 Before;
    ULONG Round, i;

    Start();
    HwPlug(1, HIGH);
    ClearChanges(1);
    CallbackFails = TRUE;
    HOST_CHECK_MSG(Packet->RH_SetFeaturePortReset(Extension, 1) != MP_STATUS_SUCCESS, "a reset that nobody ends is a success");
    HOST_CHECK_MSG(!(PORT(1) & 0x100), "the port stays in reset, %#x", PORT(1));
    CallbackFails = FALSE;
    Reset(1, "after a failure");
    HOST_CHECK(GetStatus(1) & ENABLED);
    ClearChanges(1);

    /* Fails later, when the reset is over */
    HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, 1) == MP_STATUS_SUCCESS);
    CallbackFails = TRUE;
    RunCallbacks(200);
    HOST_CHECK(!(PORT(1) & 0x100));
    HOST_CHECK_MSG(GetStatus(1) & RESET_CHANGE, "the hub driver waits for ever");
    CallbackFails = FALSE;
    ClearChanges(1);

    /* The end takes a while, EHCI 2.3.9: up to 2 ms */
    HwPortResetLag = 1900;
    for (Round = 0; Round < 2; Round++)
    {
        HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, 1) == MP_STATUS_SUCCESS);
        CallbackFails = Round;
        RootHubCalls = 0;
        for (i = 0; i < 200 && !RootHubCalls; i++)
            RunCallbacks(1);
        HOST_CHECK_MSG((GetStatus(1) & (RESET_CHANGE | ENABLED | IN_RESET)) == (RESET_CHANGE | ENABLED), "round %u: nobody waits for the end of the reset", Round);
        CallbackFails = FALSE;
        ClearChanges(1);
    }
    HwPortResetLag = 0;

    HwPortResetStuck = 1u << 1;
    HOST_CHECK(Packet->RH_SetFeaturePortReset(Extension, 1) == MP_STATUS_SUCCESS);
    Before = HostGetInterruptTime();
    RunCallbacks(300);
    HOST_CHECK_MSG(HostGetInterruptTime() - Before < 4000000, "%llu ms at a port that stays in reset", (HostGetInterruptTime() - Before) / 10000);
    HOST_CHECK(GetStatus(1) & RESET_CHANGE);
    HwPortResetStuck = 0;
}

/* The change bits are cleared with a 1. Whoever writes back what it has read loses them */
static VOID TestChangeBits(VOID)
{
    static const PCSTR Names[] =
        { "set power", "clear power", "set enable", "clear enable", "set suspend", "clear suspend", "reset", "chirp", "poll", "status" };
    ULONG i, Before, Changes = CONNECT_CHANGE | ENABLE_CHANGE | OVERCURRENT_CHANGE;

    Start();
    HwPlug(1, HIGH);
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        SetPort(1, 0x1000 | 0x2A | 5 | (i == 5 ? 0x80 : 0));
        if (i == 7)
            SetPort(1, 0x1000 | 0x2A | 1);
        switch (i)
        {
            case 0: Packet->RH_SetFeaturePortPower(Extension, 1); break;
            case 1: Packet->RH_ClearFeaturePortPower(Extension, 1); break;
            case 2: Packet->RH_SetFeaturePortEnable(Extension, 1); break;
            case 3: Packet->RH_ClearFeaturePortEnable(Extension, 1); break;
            case 4: Packet->RH_SetFeaturePortSuspend(Extension, 1); break;
            case 5: Packet->RH_ClearFeaturePortSuspend(Extension, 1); break;
            case 6: Packet->RH_SetFeaturePortReset(Extension, 1); break;
            case 7: Packet->RH_ChirpRootPort(Extension, 1); break;
            case 8: Packet->PollController(Extension); break;
            case 9: GetStatus(1); break;
        }
        HOST_CHECK_MSG((PORT(1) & 0x2A) == 0x2A, "%s: the changes %#x are lost", Names[i], ~PORT(1) & 0x2A);
        RunCallbacks(300);
        HOST_CHECK_MSG((PORT(1) & 0x2A) == 0x2A, "%s, later: the changes %#x are lost", Names[i], ~PORT(1) & 0x2A);
        SetPort(1, PORT(1) & ~0x2A);
        ClearChanges(1);
    }

    /* And each is cleared alone */
    for (i = 0; i < 3; i++)
    {
        SetPort(1, 0x1000 | 0x2A | 5);
        HOST_CHECK((GetStatus(1) & Changes) == Changes);
        if (i == 0)
            Packet->RH_ClearFeaturePortConnectChange(Extension, 1);
        else if (i == 1)
            Packet->RH_ClearFeaturePortEnableChange(Extension, 1);
        else
            Packet->RH_ClearFeaturePortOvercurrentChange(Extension, 1);
        Before = Changes & ~(i == 0 ? CONNECT_CHANGE : i == 1 ? ENABLE_CHANGE : OVERCURRENT_CHANGE);
        HOST_CHECK_MSG((GetStatus(1) & Changes) == Before, "change %u: %#x are left", i, GetStatus(1) & Changes);
        ClearChanges(1);
    }
    SetPort(1, 0x1000 | 0x15);
    HOST_CHECK(GetStatus(1) & OVERCURRENT);
}

static VOID TestSuspend(VOID)
{
    ULONG64 Before;
    ULONG Round;

    Start();
    HwPlug(1, HIGH);
    Reset(1, "suspend");
    ClearChanges(1);
    for (Round = 0; Round < 3; Round++)
    {
        Before = HostGetInterruptTime();
        HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(HostGetInterruptTime() - Before >= 1250, "the microframe has not ended");
        StatusIs(1, CONNECTED | ENABLED | SUSPENDED | POWERED | HIGH_SPEED, "suspended");
        RootHubCalls = 0;
        HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
        HOST_CHECK(PORT(1) & 0x40);
        RunCallbacks(10);
        HOST_CHECK(!(GetStatus(1) & SUSPEND_CHANGE));

        /* Asked twice, it is still one resume */
        if (Round == 1)
            HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
        RunCallbacks(150);
        StatusIs(1, CONNECTED | ENABLED | POWERED | HIGH_SPEED | SUSPEND_CHANGE, "resumed");
        HOST_CHECK_MSG(HwPortResumes[1] == Round + 1 && HwPortResumeTime[1] >= 20000 && HwPortResumeTime[1] < 100000, "%u resumes, the last for %u us",
                       HwPortResumes[1], HwPortResumeTime[1]);
        HOST_CHECK_MSG(RootHubCalls, "nobody tells the hub driver about the end of the resume");
        ClearChanges(1);
    }

    /* One end is one change, also when the hub driver has not looked before it clears it */
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    RunCallbacks(150);
    Packet->RH_ClearFeaturePortSuspendChange(Extension, 1);
    StatusIs(1, CONNECTED | ENABLED | POWERED | HIGH_SPEED, "resumed, and known");

    /* EHCI 2.3.9: no resume for a port that is not suspended */
    HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    RunCallbacks(150);
    HOST_CHECK_MSG(HwPortResumes[1] == 4 && (PORT(1) & 0xC5) == 5, "%u resumes, port %#x", HwPortResumes[1], PORT(1));
    ClearChanges(1);

    /* Pulled out while suspended */
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    HwPlug(1, 0);
    HOST_CHECK((GetStatus(1) & (CONNECTED | SUSPENDED | CONNECT_CHANGE)) == CONNECT_CHANGE);
    HOST_CHECK_MSG(GetStatus(1) & SUSPEND_CHANGE, "the end of the suspended state is not told");
    ClearChanges(1);

    /* The callback cannot be had */
    HwPlug(1, HIGH);
    Reset(1, "suspend");
    ClearChanges(1);
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    CallbackFails = TRUE;
    HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) != MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(!(PORT(1) & 0x40), "the resume signal stays on, port %#x", PORT(1));
    CallbackFails = FALSE;
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    RunCallbacks(150);
    HOST_CHECK_MSG((PORT(1) & 0xC5) == 5, "a resume after one that has failed does not end, port %#x", PORT(1));
}

/* USB 2.0, 11.9: a device asks for the resume of its port, and the hub ends it */
static VOID TestRemoteWakeUp(VOID)
{
    ULONG Round;

    Start();
    HwPlug(1, HIGH);
    HwPlug(2, HIGH);
    Reset(1, "wake-up");
    Reset(2, "wake-up");
    ClearChanges(1);
    ClearChanges(2);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x3F);
    for (Round = 0; Round < 3; Round++)
    {
        HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
        HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 2) == MP_STATUS_SUCCESS);

        /* The K state is the resume signal, not a low speed device */
        SetPort(1, (PORT(1) & ~0xC00) | 0x440);
        HwPortSince[1] = HostGetInterruptTime();
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
        GetStatus(1);
        HOST_CHECK_MSG(!IsAtCompanion(1), "a device that wakes up goes to the companion");
        RootHubCalls = 0;
        HOST_CHECK(Interrupt());
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
        Interrupt();
        RunCallbacks(200);
        SetPort(1, (PORT(1) & ~0xC00) | 0x800);
        HOST_CHECK_MSG((PORT(1) & 0xC5) == 5, "the resume does not end, port %#x", PORT(1));
        HOST_CHECK_MSG(HwPortResumeTime[1] >= 20000, "the resume ends after %u us", HwPortResumeTime[1]);
        HOST_CHECK((GetStatus(1) & (ENABLED | SUSPENDED | SUSPEND_CHANGE)) == (ENABLED | SUSPEND_CHANGE));
        HOST_CHECK(RootHubCalls >= 1);
        HOST_CHECK_MSG(PORT(2) & 0x80, "the other port is resumed as well");
        ClearChanges(1);
        HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 2) == MP_STATUS_SUCCESS);
        RunCallbacks(200);
        ClearChanges(2);
        HOST_CHECK(HwPortResumes[1] == Round + 1 && HwPortResumes[2] == Round + 1);
    }

    /* Other changes are no resume, and neither is a controller that is gone */
    HwPlug(3, HIGH);
    HOST_CHECK(Interrupt());
    HOST_CHECK_MSG(!CallbackCount, "%u callbacks for a device that is plugged in", CallbackCount);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
    HOST_CHECK(Packet->InterruptService(Extension));
    HwGone = TRUE;
    Packet->InterruptDpc(Extension, TRUE);
    HOST_CHECK_MSG(!CallbackCount, "%u callbacks for a controller that is gone", CallbackCount);
}

static VOID UnplugPort4(VOID) { HwPlug(4, 0); }

/* Before the root hub is enumerated the ports find out who is high speed */
static VOID TestChirp(VOID)
{
    ULONG Round, Resets;
    USHORT Port;

    for (Round = 0; Round < 2; Round++)
    {
        HwPorts = 5;
        HwPortsPerCompanion = 3;
        LoadDriver();
        memset(HwPortDevice, 0, sizeof(HwPortDevice));
        memset(HwPortResets, 0, sizeof(HwPortResets));
        HwPlug(1, HIGH);
        HwPlug(2, FULL);
        HwPlug(3, LOW);
        HwPlug(5, HIGH);
        WaitedMs = 0;
        Resources.IsChirpHandled = TRUE;
        if (Round)
            Resources.IsChirpHandled = FALSE;
        HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
        if (Round)
        {
            PowerPorts();
            HwRun(16);
            for (Port = 1; Port <= 5; Port++)
            {
                WaitedMs = 0;
                HOST_CHECK(Packet->RH_ChirpRootPort(Extension, Port) == MP_STATUS_SUCCESS);
                HOST_CHECK_MSG(HwPortDevice[Port] != HIGH || WaitedMs >= 20, "port %u: %u ms for the reset and the recovery", Port, WaitedMs);
            }
        }
        else
        {
            HOST_CHECK_MSG(WaitedMs >= 100 && WaitedMs < 1000, "%u ms for the ports", WaitedMs);
        }
        Packet->EnableInterrupts(Extension);

        HOST_CHECK_MSG(!IsAtCompanion(1) && !IsAtCompanion(5) && !IsAtCompanion(4), "a high speed or empty port goes to the companion");
        HOST_CHECK_MSG(IsAtCompanion(2) && IsAtCompanion(3), "ports %#x and %#x are not high speed", PORT(2), PORT(3));
        HOST_CHECK(!HwPortResets[3] && !HwPortResets[4] && HwPortResets[1] == 1 && HwPortResetTime[1] >= 10000);
        HOST_CHECK_MSG(!(PORT(1) & 0x104) && !(PORT(5) & 0x104), "ports %#x and %#x after the chirp", PORT(1), PORT(5));

        /* A second time does nothing, and the hub driver resets them as ever */
        Resets = HwPortResets[1];
        for (Port = 1; Port <= 5; Port++)
            HOST_CHECK(Packet->RH_ChirpRootPort(Extension, Port) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(HwPortResets[1] == Resets, "a second chirp");
        HOST_CHECK(GetStatus(1) & CONNECT_CHANGE);
        ClearChanges(1);
        Reset(1, "after a chirp");
        StatusIs(1, CONNECTED | ENABLED | POWERED | HIGH_SPEED | RESET_CHANGE, "after a chirp");
        HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 1) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(PORT(1) & 4, "a chirp takes a device out of use");

        /* Another device at the port, which the ports are asked about once more */
        HwPlug(1, FULL);
        ClearChanges(1);
        HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 1) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(IsAtCompanion(1), "a full speed device after a high speed one stays, port %#x", PORT(1));

        HwPlug(4, HIGH);
        WaitHook = UnplugPort4;
        HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 4) != MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(!IsAtCompanion(4), "an empty port goes to the companion");

        HwPortResetStuck = 1u << 4;
        HwPlug(4, HIGH);
        HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 4) != MP_STATUS_SUCCESS);
        HwPortResetStuck = 0;
        if (Round)
        {
            HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 0) != MP_STATUS_SUCCESS);
            HOST_CHECK(Packet->RH_ChirpRootPort(Extension, 6) != MP_STATUS_SUCCESS);
        }
        Packet->StopController(Extension, TRUE);
    }

    /* A port without a companion has nobody to give its device to */
    HwPortsPerCompanion = 2;
    LoadDriver();
    memset(HwPortDevice, 0, sizeof(HwPortDevice));
    memset(HwPortResets, 0, sizeof(HwPortResets));
    HwPlug(5, FULL);
    Resources.IsChirpHandled = TRUE;
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(!IsAtCompanion(5) && !HwPortResets[5], "port %#x after %u resets", PORT(5), HwPortResets[5]);
}

/* All speeds stay with a controller that has a translator, and it tells them itself */
static VOID TestTranslator(VOID)
{
    static const ULONG Speeds[] = { 0, LOW_SPEED, 0, HIGH_SPEED };
    ULONG Round, Speed;

    for (Round = 0; Round < 2; Round++)
    {
        HwTdi = TRUE;
        HwHostPc = Round;
        HwPorts = 3;
        HwCompanions = HwPortsPerCompanion = 0;
        Start();
        for (Speed = LOW; Speed <= HIGH; Speed++)
        {
            HwPlug((USHORT)Speed, (UCHAR)Speed);
            StatusIs((USHORT)Speed, CONNECTED | POWERED | CONNECT_CHANGE | Speeds[Speed], "translator, arrival");
            ClearChanges((USHORT)Speed);
            HOST_CHECK(Packet->RH_ChirpRootPort(Extension, (USHORT)Speed) == MP_STATUS_SUCCESS);
            HOST_CHECK_MSG(HwPortResets[Speed] == Round, "a chirp at a port that takes every speed");
            Reset((USHORT)Speed, "translator");
            StatusIs((USHORT)Speed, CONNECTED | ENABLED | POWERED | RESET_CHANGE | Speeds[Speed], "translator, after a reset");
            HOST_CHECK(!(PORT(Speed) & 0x2000));
            HwPlug((USHORT)Speed, 0);
        }

        /* A device that does not answer the reset stays as well */
        HwPlug(1, FULL);
        ClearChanges(1);
        HwPortResetStuck = 1u << 1;
        Reset(1, "translator, no answer");
        HwPortResetStuck = 0;
        HOST_CHECK((GetStatus(1) & (CONNECTED | ENABLED)) == CONNECTED);
        SetPort(1, PORT(1) & ~0x100);
        HwPortResets[1] = Round + 1;
        HwPlug(1, 0);
        Packet->StopController(Extension, TRUE);
    }
}

static VOID TestPower(VOID)
{
    StartController();
    HwPlug(1, HIGH);
    StatusIs(1, 0, "no power");
    PowerPorts();
    StatusIs(1, CONNECTED | POWERED | CONNECT_CHANGE, "power on");
    ClearChanges(1);
    HOST_CHECK(Packet->RH_SetFeaturePortEnable(Extension, 1) == MP_STATUS_SUCCESS);
    RunCallbacks(200);
    HOST_CHECK_MSG(!HwPortResets[1], "a request to enable the port resets it");
    HOST_CHECK(Packet->RH_ClearFeaturePortPower(Extension, 1) == MP_STATUS_SUCCESS);
    HOST_CHECK(!(GetStatus(1) & (CONNECTED | POWERED)));

    /* The port driver means the hub with port 0 */
    HOST_CHECK(Packet->RH_ClearFeaturePortOvercurrentChange(Extension, 0) == MP_STATUS_SUCCESS);
    HOST_CHECK(HwOp(OP_CONFIG) == 1);
}

static VOID (*const Cases[])(VOID) =
{
    TestDescription, TestConnect, TestResetHighSpeed, TestResetOthers, TestResetFailures, TestChangeBits, TestSuspend, TestRemoteWakeUp, TestChirp,
    TestTranslator, TestPower
};
static const PCSTR Names[] =
{
    "description", "connect", "reset", "reset of others", "reset failures", "change bits", "suspend", "remote wake-up", "chirp", "translator", "power"
};

int main(int argc, char **argv)
{
    return RunCases(Cases, Names, RTL_NUMBER_OF(Cases), argc, argv);
}
