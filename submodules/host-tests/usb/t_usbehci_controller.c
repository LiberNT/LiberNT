/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start, stop, power states and interrupts of the EHCI miniport, on a model of the controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci_fixture.h"

#define INTERRUPTS 0x3B
#define PORT(Number) HwOp(OP_PORT + ((Number) - 1) * 4)

static VOID SetPort(ULONG Port, ULONG Value) { HwSetOp(OP_PORT + (Port - 1) * 4, Value); }

/* What the port driver learns from the packet, beside the functions that the other cases call */
static VOID TestPacket(VOID)
{
    static const ULONG Needed = USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_MEMORY_IO | USB_MINIPORT_FLAGS_USB2 |
                                USB_MINIPORT_FLAGS_POLLING | USB_MINIPORT_FLAGS_WAKE_SUPPORT;

    LoadDriver();
    HOST_CHECK(Packet->MiniPortVersion == USB_MINIPORT_VERSION_EHCI && (Packet->MiniPortFlags & Needed) == Needed);
    HOST_CHECK(Packet->MiniPortBusBandwidth == TOTAL_USB20_BUS_BANDWIDTH);
    HOST_CHECK_MSG(Packet->MiniPortResourcesSize >= 0x1000 + 64, "%u bytes for the schedules", (ULONG)Packet->MiniPortResourcesSize);
}

/* One bulk transfer shows that the controller works */
static VOID Works(PCSTR Name)
{
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 3000);
    Pipe.Hw->Supply = 3000;
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    RunUntilDone(&Pipe, &Test);
    HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 3000 && DataIs(&Test, &Pipe, 0, 3000),
                   "%s: a transfer ends %u times with %#x and %u bytes", Name, Test.Completions, Test.Status, Test.Length);
    FreeTransfer(&Test);
    SetState(&Pipe, USBPORT_ENDPOINT_REMOVE);
    Packet->CloseEndpoint(Extension, Pipe.Endpoint, FALSE);
}

static VOID IsRunning(PCSTR Name)
{
    HOST_CHECK_MSG((HwOp(OP_COMMAND) & 0xFF0003) == 0x10001, "%s: command %#x", Name, HwOp(OP_COMMAND));
    HOST_CHECK_MSG(HwOp(OP_CONFIG) == 1, "%s: the ports are not routed here", Name);
    HOST_CHECK(HwOp(OP_PERIODIC) && !HwOp(OP_SEGMENT));
}

static VOID TestStart(VOID)
{
    ULONG Round;

    for (Round = 0; Round < 2; Round++)
    {
        HwResets = HwResetWhileRunning = 0;
        LoadDriver();
        if (Round)
        {
            /* The firmware has left it running, with interrupts */
            HwSetOp(OP_COMMAND, 0x00080001);
            HwSetOp(OP_STATUS, 0);
            HwSetOp(OP_INTERRUPT, 0x3F);
        }
        HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(HwResets == 1 && !HwResetWhileRunning, "%u resets, %u of a running controller", HwResets, HwResetWhileRunning);
        IsRunning("start");
        HOST_CHECK(!HwOp(OP_INTERRUPT));
        HOST_CHECK(WaitedMs <= 20);
        Packet->EnableInterrupts(Extension);
        HOST_CHECK_MSG(HwOp(OP_INTERRUPT) == INTERRUPTS, "interrupts %#x", HwOp(OP_INTERRUPT));
        Packet->DisableInterrupts(Extension);
        HOST_CHECK(!HwOp(OP_INTERRUPT));
        Works("start");
    }
}

static VOID TestBadStart(VOID)
{
    static const ULONG Types[] = { 0, USBPORT_RESOURCES_MEMORY, USBPORT_RESOURCES_INTERRUPT };
    ULONG64 Before;
    ULONG i;

    LoadDriver();
    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    {
        Resources.ResourcesTypes = Types[i];
        HOST_CHECK(Packet->StartController(Extension, &Resources) != MP_STATUS_SUCCESS && !HwResets);
    }
    Resources.ResourcesTypes = USBPORT_RESOURCES_MEMORY | USBPORT_RESOURCES_INTERRUPT;

    HwResetStuck = TRUE;
    Before = HostGetInterruptTime();
    HOST_CHECK(Packet->StartController(Extension, &Resources) != MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(HostGetInterruptTime() - Before < 10000000, "%llu ms for a reset that does not end", (HostGetInterruptTime() - Before) / 10000);
    HwResetStuck = FALSE;

    HwRegisters[1] &= ~0xF;
    HOST_CHECK(Packet->StartController(Extension, &Resources) != MP_STATUS_SUCCESS);
    HwRegisters[1] |= HwPorts;

    HwGone = TRUE;
    HOST_CHECK(Packet->StartController(Extension, &Resources) != MP_STATUS_SUCCESS);
    HwGone = FALSE;

    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    IsRunning("after failures");
    Works("after failures");
}

/* The firmware works with the controller until it is asked to stop */
static VOID TestHandOver(VOID)
{
    static const ULONG Times[] = { 0, 1, 5, 60, MAXULONG };
    ULONG i, Needed;
    ULONG64 Before;

    HwExtended = 0x60;
    LoadDriver();
    for (i = 0; i < RTL_NUMBER_OF(Times); i++)
    {
        memset(ConfigSpace, 0, sizeof(ConfigSpace));
        *(PULONG)&ConfigSpace[0x60] = 0x00006805;
        *(PULONG)&ConfigSpace[0x68] = 0x00010001;
        BiosReleasesAfter = Times[i];
        BiosReads = 0;
        Before = HostGetInterruptTime();
        HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
        Needed = (ULONG)((HostGetInterruptTime() - Before) / 10000);
        HOST_CHECK_MSG(ConfigSpace[0x68 + 3] & 1, "the firmware is not told, legacy register %#x", *(PULONG)&ConfigSpace[0x68]);
        if (Times[i] != MAXULONG)
        {
            HOST_CHECK_MSG(!(ConfigSpace[0x68 + 2] & 1), "the firmware needs %u reads, and still has the controller", Times[i]);
            HOST_CHECK_MSG(Needed <= Times[i] + 10, "the firmware needs %u reads, the start %u ms", Times[i], Needed);
        }
        else
        {
            HOST_CHECK_MSG(Needed >= 50, "the firmware has only %u ms", Needed);
        }
        HOST_CHECK_MSG(Needed <= 1000, "%u ms for a firmware that does not answer", Needed);
        IsRunning("hand-over");
    }

    /* One that has no interest in it is not asked */
    *(PULONG)&ConfigSpace[0x68] = 0x00000001;
    WaitedMs = 0;
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    HOST_CHECK(!WaitedMs);

    /* No list at all. The first register of the device is no capability, whatever is in it */
    memset(ConfigSpace, 0, sizeof(ConfigSpace));
    *(PULONG)&ConfigSpace[0] = 0x00010001;
    HwRegisters[2] = 0;
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    HOST_CHECK(!WaitedMs && *(PULONG)&ConfigSpace[0] == 0x00010001);
}

/* Lists that lead nowhere */
static VOID TestCapabilityLists(VOID)
{
    static const ULONG Links[] = { 0x00006805, 0x00000005, 0x0000FC05, MAXULONG, 0, 0x00001005, 0x00006105 };
    ULONG i;

    for (i = 0; i <= RTL_NUMBER_OF(Links); i++)
    {
        HwExtended = 0x68;
        LoadDriver();
        memset(ConfigSpace, i == RTL_NUMBER_OF(Links) ? 0xFF : 0, sizeof(ConfigSpace));
        ConfigFails = i == RTL_NUMBER_OF(Links);
        if (!ConfigFails)
            *(PULONG)&ConfigSpace[0x68] = Links[i];
        ConfigReads = WaitedMs = 0;
        HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(ConfigReads < 300 && WaitedMs <= 20, "list %u: %u reads, %u ms", i, ConfigReads, WaitedMs);
        IsRunning("capability list");
    }
}

static VOID TestStop(VOID)
{
    TEST_PIPE Pipes[3];
    TEST_TRANSFER Test;
    ULONG i;

    StartController();
    HwPlug(1, 3);
    Open(&Pipes[0], USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, TRUE, 64, 0, 0);
    Open(&Pipes[1], USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Open(&Pipes[2], USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 512);
    HOST_CHECK(SubmitLater(&Pipes[1], &Test) == MP_STATUS_SUCCESS);
    HwRun(16);

    /* The controller is stopped while it owes an answer */
    HwHoldDoorbell = TRUE;
    Packet->SetEndpointState(Extension, Pipes[0].Endpoint, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(Packet->GetEndpointState(Extension, Pipes[0].Endpoint) != USBPORT_ENDPOINT_PAUSED);
    HwHoldDoorbell = FALSE;
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 0x3F);
    Packet->StopController(Extension, TRUE);
    HwRun(16);
    HOST_CHECK_MSG(!(HwOp(OP_COMMAND) & 1) && (HwOp(OP_STATUS) & 0x1000), "stop: command %#x, status %#x", HwOp(OP_COMMAND), HwOp(OP_STATUS));
    HOST_CHECK(!HwOp(OP_INTERRUPT) && !(HwOp(OP_STATUS) & 0x3F));
    HOST_CHECK_MSG(!HwOp(OP_CONFIG) && (PORT(1) & 0x2000), "the ports stay with a stopped controller");

    /* The port driver takes the memory of the controller, ends what is left, and starts it again */
    memset((PVOID)Resources.StartVA, 0xCC, Packet->MiniPortResourcesSize);
    HwUnmapped = TRUE;
    SetState(&Pipes[1], USBPORT_ENDPOINT_PAUSED);
    Abort(&Pipes[1], &Test);
    FreeTransfer(&Test);
    for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
    {
        SetState(&Pipes[i], USBPORT_ENDPOINT_REMOVE);
        Packet->CloseEndpoint(Extension, Pipes[i].Endpoint, FALSE);
        memset((PVOID)Pipes[i].Properties.BufferVA, 0xCC, Pipes[i].Properties.BufferLength);
    }
    HwUnmapped = FALSE;
    Packet->StopController(Extension, TRUE);
    memset(Extension, 0, Packet->MiniPortExtensionSize);
    for (i = 0; i < Packet->MiniPortResourcesSize && ((PUCHAR)Resources.StartVA)[i] == 0xCC; i++);
    HOST_CHECK_MSG(i == Packet->MiniPortResourcesSize, "a stopped controller uses the memory at %#x that is no longer its own", i);
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    IsRunning("after a stop");
    Works("after a stop");

    /* It is stopped while a schedule still has to be switched, and the port driver polls once more */
    RegistryIdle = 1;
    Packet->StopController(Extension, TRUE);
    memset(Extension, 0, Packet->MiniPortExtensionSize);
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    Open(&Pipes[2], USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
    Packet->SetEndpointState(Extension, Pipes[2].Endpoint, USBPORT_ENDPOINT_PAUSED);
    Packet->SetEndpointState(Extension, Pipes[2].Endpoint, USBPORT_ENDPOINT_ACTIVE);
    Packet->StopController(Extension, TRUE);
    HwUnmapped = TRUE;
    Packet->PollEndpoint(Extension, Pipes[2].Endpoint);
    HwUnmapped = FALSE;
    RegistryIdle = MAXULONG;
    memset(Extension, 0, Packet->MiniPortExtensionSize);
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);

    /* One that does not halt is no reason to hang */
    HwNeverHalts = TRUE;
    Packet->StopController(Extension, TRUE);
    HwNeverHalts = FALSE;

    /* The timer of the port driver can come once more */
    HwGone = TRUE;
    Packet->CheckController(Extension);
    HOST_CHECK_MSG(!SurpriseRemovals, "a controller that is stopped is missed");
    Packet->StopController(Extension, TRUE);
}

static VOID TestInterrupts(VOID)
{
    ULONG Bit, Endpoints, Hubs;

    StartController();
    PowerPorts();
    HwRun(8);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x3F);
    HOST_CHECK(!Packet->InterruptService(Extension));
    for (Bit = 1; Bit < 0x40; Bit <<= 1)
    {
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) | Bit);
        Endpoints = EndpointCalls;
        Hubs = RootHubCalls;
        HOST_CHECK_MSG(Packet->InterruptService(Extension) == !!(Bit & INTERRUPTS), "status %#x: wrong answer", Bit);
        HOST_CHECK(!(HwOp(OP_STATUS) & Bit) == !!(Bit & INTERRUPTS));
        Packet->DisableInterrupts(Extension);
        Packet->InterruptDpc(Extension, TRUE);
        HOST_CHECK(HwOp(OP_INTERRUPT) == INTERRUPTS);
        HOST_CHECK_MSG((EndpointCalls != Endpoints) == !!(Bit & 0x23), "status %#x: %u calls for endpoints", Bit, EndpointCalls - Endpoints);
        HOST_CHECK(RootHubCalls == Hubs);
        HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x3F);
    }

    /* The changes of the ports once they are asked for */
    Packet->RH_EnableIrq(Extension);
    HOST_CHECK(HwOp(OP_INTERRUPT) == (INTERRUPTS | 4));
    HwPlug(2, 3);
    Hubs = RootHubCalls;
    HOST_CHECK(Interrupt() && RootHubCalls == Hubs + 1);
    HOST_CHECK(HwOp(OP_INTERRUPT) == (INTERRUPTS | 4) && !Packet->InterruptService(Extension));
    Packet->RH_DisableIrq(Extension);
    HOST_CHECK(HwOp(OP_INTERRUPT) == INTERRUPTS);

    /* Between the interrupt and its DPC the mask is off, and what happens to it then counts later */
    Packet->DisableInterrupts(Extension);
    Packet->RH_EnableIrq(Extension);
    HOST_CHECK_MSG(!HwOp(OP_INTERRUPT), "interrupts %#x while the port driver has them off", HwOp(OP_INTERRUPT));
    Packet->InterruptDpc(Extension, FALSE);
    HOST_CHECK(!HwOp(OP_INTERRUPT));
    Packet->EnableInterrupts(Extension);
    HOST_CHECK(HwOp(OP_INTERRUPT) == (INTERRUPTS | 4));

    /* Two interrupts before the DPC: neither is lost */
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
    HOST_CHECK(Packet->InterruptService(Extension));
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 1);
    HOST_CHECK(Packet->InterruptService(Extension));
    Endpoints = EndpointCalls;
    Hubs = RootHubCalls;
    Packet->InterruptDpc(Extension, TRUE);
    HOST_CHECK_MSG(EndpointCalls == Endpoints + 1 && RootHubCalls == Hubs + 1, "%u calls for endpoints, %u for the root hub",
                   EndpointCalls - Endpoints, RootHubCalls - Hubs);

    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 1);
    Packet->FlushInterrupts(Extension);
    HOST_CHECK(!Packet->InterruptService(Extension));

    /* The port driver polls a controller whose interrupt it does not trust */
    RootHubCalls = 0;
    Packet->PollController(Extension);
    HOST_CHECK(RootHubCalls == 1);

    Endpoints = SoftInterrupts;
    Packet->InterruptNextSOF(Extension);
    HOST_CHECK(SoftInterrupts == Endpoints + 1);

    HwGone = TRUE;
    HOST_CHECK(!Packet->InterruptService(Extension));
}

/* The register has 11 bits for the frame, the port driver gets 32 that never go back */
static VOID TestFrameNumber(VOID)
{
    ULONG64 Counted;
    ULONG Start, i, Late = 0, Wrong = 0, Frame;

    StartController();
    Start = Packet->Get32BitFrameNumber(Extension);
    Counted = HwFrames - (HwOp(OP_FRAME) & 7);
    for (i = 0; i < 20000; i++)
    {
        HwRun(1 + Random(23));
        /* The transfers have interrupts as well */
        if (!Random(4))
            HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 1);
        if (Late)
            Late--;
        else if (Interrupt())
            Late = Random(300);
        Frame = Packet->Get32BitFrameNumber(Extension);
        Wrong += Frame - Start != (HwFrames - Counted) / 8;
    }
    HOST_CHECK_MSG(!Wrong, "%u of 20000 frame numbers are wrong", Wrong);
    HOST_CHECK(Packet->Get32BitFrameNumber(Extension) - Start > 20000);
}

/* EHCI 4.15.2.4: after an error on the bus of the host the controller stands */
static VOID TestSystemError(VOID)
{
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    HwRun(8);
    HwSetOp(OP_COMMAND, HwOp(OP_COMMAND) & ~1);
    HwSetOp(OP_STATUS, 0x1010);
    HOST_CHECK(Interrupt());

    /* It works on no queue any more */
    Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(Packet->GetEndpointState(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_PAUSED);
    Packet->CheckController(Extension);
    HOST_CHECK_MSG(ResetRequests == 1, "%u requests for a reset", ResetRequests);
    HwRun(8);
    IsRunning("after a system error");
    Works("after a system error");
    Packet->CheckController(Extension);
    HOST_CHECK(ResetRequests == 1);

    HOST_CHECK(Packet->ResetController != NULL);
    if (!Packet->ResetController)
        return;
    Packet->ResetController(Extension);
    IsRunning("after a reset");
    HOST_CHECK(HwOp(OP_INTERRUPT) == INTERRUPTS && !HwResetWhileRunning);
    Works("after a reset");
    HOST_CHECK(!SurpriseRemovals);
}

static VOID TestGone(VOID)
{
    USB_PORT_STATUS_AND_CHANGE Status;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    Packet->CheckController(Extension);
    HOST_CHECK(!SurpriseRemovals);
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 512);
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);

    HwGone = TRUE;
    Packet->CheckController(Extension);
    HOST_CHECK_MSG(SurpriseRemovals == 1, "%u reports of a controller that is gone", SurpriseRemovals);
    HOST_CHECK(Packet->RH_GetPortStatus(Extension, 1, &Status) != MP_STATUS_SUCCESS);
    SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
    Abort(&Pipe, &Test);
    FreeTransfer(&Test);
    SetState(&Pipe, USBPORT_ENDPOINT_REMOVE);
    Packet->CloseEndpoint(Extension, Pipe.Endpoint, FALSE);
    Packet->PollController(Extension);
    Packet->StopController(Extension, TRUE);
}

static VOID TestSuspend(VOID)
{
    TEST_PIPE Pipe, Paused;
    TEST_TRANSFER Test;
    ULONG Round;

    StartController();
    PowerPorts();
    Packet->RH_EnableIrq(Extension);
    HwPlug(1, 3);
    HwPlug(2, 3);
    HwPlug(3, 2);
    SetPort(1, (PORT(1) & ~2) | 4);
    SetPort(2, (PORT(2) & ~2) | 4);
    SetPort(3, (PORT(3) & ~2) | 0x2000);
    HwUpdatePort(3, PORT(3));
    SetPort(3, PORT(3) & ~2);
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 2) == MP_STATUS_SUCCESS);
    HOST_CHECK(PORT(2) & 0x80);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x3F);
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Open(&Paused, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);

    for (Round = 0; Round < 3; Round++)
    {
        PrepareTransfer(&Test, TRUE, 0, 0, 1024);
        Pipe.Hw->Sent = 0;
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        HwRun(8);
        HwHoldDoorbell = TRUE;
        Packet->SetEndpointState(Extension, Paused.Endpoint, USBPORT_ENDPOINT_PAUSED);
        HOST_CHECK(Packet->GetEndpointState(Extension, Paused.Endpoint) != USBPORT_ENDPOINT_PAUSED);

        Packet->SuspendController(Extension);
        HOST_CHECK_MSG(!(HwOp(OP_COMMAND) & 1) && (HwOp(OP_STATUS) & 0x1000), "suspend: command %#x, status %#x", HwOp(OP_COMMAND), HwOp(OP_STATUS));
        HOST_CHECK_MSG(PORT(1) & 0x80, "a device is left on a bus without frames, port %#x", PORT(1));
        HOST_CHECK(PORT(2) & 0x80);
        HOST_CHECK_MSG(HwOp(OP_INTERRUPT) == 4, "interrupts %#x while suspended", HwOp(OP_INTERRUPT));
        HOST_CHECK(!Packet->InterruptService(Extension));
        Packet->CheckController(Extension);
        HwPass(5000);
        HOST_CHECK(!(HwOp(OP_COMMAND) & 1) && !ResetRequests && !SurpriseRemovals);
        HwGone = TRUE;
        Packet->CheckController(Extension);
        HwGone = FALSE;
        HOST_CHECK_MSG(!SurpriseRemovals, "the registers of a suspended controller are looked at");

        /* A device that is plugged in now wakes the system up */
        if (Round == 1)
        {
            HwPlug(4, 3);
            HOST_CHECK_MSG(Interrupt(), "no interrupt for a device that is plugged in");
            RootHubCalls = 0;
            Packet->PollController(Extension);
            HOST_CHECK(RootHubCalls == 1);
            SetPort(4, PORT(4) & ~2);
        }
        else
        {
            RootHubCalls = 0;
            Packet->PollController(Extension);
            HOST_CHECK_MSG(!RootHubCalls, "%u calls for a suspended root hub without a change", RootHubCalls);
        }

        WaitedMs = RootHubCalls = 0;
        HOST_CHECK(Packet->ResumeController(Extension) == MP_STATUS_SUCCESS);
        IsRunning("resume");
        HOST_CHECK_MSG(HwOp(OP_COMMAND) & 0x20, "the schedule does not go on after the resume, command %#x", HwOp(OP_COMMAND));
        HOST_CHECK_MSG((PORT(1) & 0xC5) == 5, "the device is not resumed, port %#x", PORT(1));
        HOST_CHECK_MSG(WaitedMs >= 20 && WaitedMs < 100, "%u ms of resume signal", WaitedMs);
        HOST_CHECK_MSG((PORT(2) & 0xC5) == 0x85, "a port that the hub driver has suspended is now %#x", PORT(2));
        HOST_CHECK(HwOp(OP_INTERRUPT) == (INTERRUPTS | 4) && RootHubCalls);
        HOST_CHECK_MSG(Packet->GetEndpointState(Extension, Paused.Endpoint) == USBPORT_ENDPOINT_PAUSED, "a pause is lost in the suspend");
        HwHoldDoorbell = FALSE;
        SetState(&Paused, USBPORT_ENDPOINT_ACTIVE);
        RootHubCalls = 0;
        Packet->PollController(Extension);
        HOST_CHECK_MSG(RootHubCalls == 1, "the controller still counts as suspended");

        Pipe.Hw->Supply = 1024;
        RunUntilDone(&Pipe, &Test);
        HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 1024 && DataIs(&Test, &Pipe, 0, 1024),
                       "a transfer from before ends %u times with %#x and %u bytes", Test.Completions, Test.Status, Test.Length);
        FreeTransfer(&Test);
    }

    /* The hub driver resumes port 2 and suspends port 1, which then stays so. Port 3 has come back */
    HOST_CHECK(Packet->RH_ClearFeaturePortSuspend(Extension, 2) == MP_STATUS_SUCCESS);
    RunCallbacks(200);
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    SetPort(3, PORT(3) & ~0x2000);
    Packet->SuspendController(Extension);
    HOST_CHECK(Packet->ResumeController(Extension) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG((PORT(1) & 0xC5) == 0x85 && (PORT(2) & 0xC5) == 5, "ports %#x and %#x after the resume", PORT(1), PORT(2));

    /* After another loss of power it is at the companion again */
    Packet->SuspendController(Extension);
    SetPort(3, PORT(3) | 0x2000);
    HOST_CHECK_MSG(Packet->ResumeController(Extension) != MP_STATUS_SUCCESS, "a port that a companion has taken is not noticed");
}

/* The device begins the resume itself, and the controller goes on with it */
static VOID TestWakeUp(VOID)
{
    StartController();
    PowerPorts();
    Packet->RH_EnableIrq(Extension);
    HwPlug(1, 3);
    SetPort(1, (PORT(1) & ~2) | 4);
    HOST_CHECK(Packet->RH_SetFeaturePortSuspend(Extension, 1) == MP_STATUS_SUCCESS);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x3F);
    Packet->SuspendController(Extension);
    SetPort(1, PORT(1) | 0x40);
    HwSetOp(OP_STATUS, HwOp(OP_STATUS) | 4);
    HOST_CHECK(Interrupt());
    WaitedMs = 0;
    HOST_CHECK(Packet->ResumeController(Extension) == MP_STATUS_SUCCESS);
    RunCallbacks(200);
    HOST_CHECK_MSG((PORT(1) & 0xC5) == 5, "the port of the device that wakes up is %#x", PORT(1));
}

/* EHCI 1.0, 2.3: the registers of the core power well are lost, the configure flag and the ports are in another well */
static VOID TestLostCorePower(VOID)
{
    static const ULONG Core[] = { OP_INTERRUPT, OP_FRAME, OP_SEGMENT, OP_PERIODIC, OP_ASYNC };
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;
    ULONG i;

    StartController();
    PowerPorts();
    Packet->RH_EnableIrq(Extension);
    HwPlug(1, 3);
    SetPort(1, (PORT(1) & ~2) | 4);
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 1024);
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    HwRun(8);

    Packet->SuspendController(Extension);
    for (i = 0; i < RTL_NUMBER_OF(Core); i++)
        HwSetOp(Core[i], 0);
    HwSetOp(OP_COMMAND, 0x00080000);
    HwSetOp(OP_STATUS, 0x1000);
    HOST_CHECK(HwOp(OP_CONFIG) == 1 && (PORT(1) & 0x1085) == 0x1085);

    HOST_CHECK_MSG(Packet->ResumeController(Extension) == MP_STATUS_SUCCESS, "the ports are kept, and the controller is not resumed");
    IsRunning("core power");
    HOST_CHECK_MSG(HwOp(OP_COMMAND) & 0x20, "the schedule does not go on, command %#x", HwOp(OP_COMMAND));
    HOST_CHECK_MSG((PORT(1) & 0xC5) == 5, "the device is not resumed, port %#x", PORT(1));
    HOST_CHECK(HwOp(OP_INTERRUPT) == (INTERRUPTS | 4));

    Pipe.Hw->Supply = 1024;
    RunUntilDone(&Pipe, &Test);
    HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 1024 && DataIs(&Test, &Pipe, 0, 1024),
                   "a transfer from before ends %u times with %#x and %u bytes", Test.Completions, Test.Status, Test.Length);
    FreeTransfer(&Test);
}

/* A controller without power forgets everything. The port driver has to know, and starts it again */
static VOID TestLostPower(VOID)
{
    static const PCSTR Kinds[] = { "all registers", "configuration flag", "port power", "taken by a companion", "over-current", "gone", "still running" };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        if (!i)
        {
            StartController();
            PowerPorts();
        }
        HwPlug(1, 3);
        SetPort(1, (PORT(1) & ~2) | 4);
        HOST_CHECK((HwOp(OP_COMMAND) & 1) && HwOp(OP_CONFIG));
        Packet->SuspendController(Extension);
        switch (i)
        {
            case 0: HwResetRegisters(); break;
            case 1: HwSetOp(OP_CONFIG, 0); break;
            case 2: SetPort(2, PORT(2) & ~0x1000); break;
            case 3: SetPort(2, PORT(2) | 0x2000); break;
            case 4: SetPort(2, PORT(2) | 0x20); break;
            case 5: HwGone = TRUE; break;
            case 6: HwSetOp(OP_STATUS, HwOp(OP_STATUS) & ~0x1000); HwSetOp(OP_COMMAND, HwOp(OP_COMMAND) | 1); break;
        }
        HOST_CHECK_MSG(Packet->ResumeController(Extension) != MP_STATUS_SUCCESS, "%s: the resume finds nothing", Kinds[i]);
        HwGone = FALSE;

        Packet->StopController(Extension, TRUE);
        memset(Extension, 0, Packet->MiniPortExtensionSize);
        memset(Memory + PA_RESOURCES, 0, Packet->MiniPortResourcesSize);
        Resources.IsChirpHandled = TRUE;
        HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
        Packet->EnableInterrupts(Extension);
        IsRunning(Kinds[i]);
        HwPlug(1, 0);
    }
    Works("after a loss of power");

    /* A port that was off before the sleep looks the same. The start switches it on, so the next resume finds everything */
    SetPort(2, PORT(2) & ~0x1000);
    Packet->SuspendController(Extension);
    HOST_CHECK(Packet->ResumeController(Extension) != MP_STATUS_SUCCESS);
    Packet->StopController(Extension, TRUE);
    memset(Extension, 0, Packet->MiniPortExtensionSize);
    memset(Memory + PA_RESOURCES, 0, Packet->MiniPortResourcesSize);
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    Packet->EnableInterrupts(Extension);
    HOST_CHECK(PORT(2) & 0x1000);
    Packet->SuspendController(Extension);
    HOST_CHECK(Packet->ResumeController(Extension) == MP_STATUS_SUCCESS);
    Works("after a port was off");
}

/* EHCI 2.2.3 and 2.2.5 */
static VOID TestCompanions(VOID)
{
    USBPORT_COMPANION_PORT_INFO Info;
    ULONG Port, Attributes;
    static const UCHAR Route[8] = { 1, 0, 2, 2, 0, 1, 1, 7 };
    static const UCHAR Numbers[8] = { 1, 1, 1, 2, 2, 2, 3, 0 };

    HwPorts = 8;
    HwCompanions = 3;
    HwPortsPerCompanion = 2;
    HwDebugPort = 5;
    StartController();
    for (Port = 0; Port <= 9; Port++)
    {
        BOOLEAN Expected = Port && Port <= 6;

        memset(&Info, 0, sizeof(Info));
        HOST_CHECK_MSG(Packet->QueryCompanionPortInfo(Extension, (USHORT)Port, &Info) == Expected, "port %u: wrong answer", Port);
        if (Expected)
            HOST_CHECK_MSG(Info.CompanionIndex == (Port + 1) / 2 && Info.CompanionPortNumber == 2 - (Port & 1), "port %u: port %u of companion %u",
                           Port, Info.CompanionPortNumber, Info.CompanionIndex);
        Attributes = 0;
        Packet->QueryPortAttributes(Extension, (USHORT)Port, &Attributes);
        HOST_CHECK_MSG(!!(Attributes & USB_PORTATTR_DEBUG_CAPABLE) == (Port == 5), "port %u: attributes %#x", Port, Attributes);
    }

    /* With an explicit route the companions are counted from 0 */
    HwRegisters[1] |= 0x80;
    for (Port = 1; Port <= 8; Port++)
        HwRegisters[3] |= (ULONG)Route[Port - 1] << (Port - 1) * 4;
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    for (Port = 1; Port <= 8; Port++)
    {
        memset(&Info, 0, sizeof(Info));
        HOST_CHECK(Packet->QueryCompanionPortInfo(Extension, (USHORT)Port, &Info) == (Port < 8));
        if (Port < 8)
            HOST_CHECK_MSG(Info.CompanionIndex == Route[Port - 1] + 1 && Info.CompanionPortNumber == Numbers[Port - 1],
                           "port %u with a route: port %u of companion %u", Port, Info.CompanionPortNumber, Info.CompanionIndex);
    }

    /* The register has 4 bits for each of 15 ports, this controller has no more than 8 */
    HwRegisters[3] = 0;
    HwRegisters[4] = 0x11111111;
    HOST_CHECK(!Packet->QueryCompanionPortInfo(Extension, 0, &Info) && !Packet->QueryCompanionPortInfo(Extension, 9, &Info));

    HwRegisters[1] &= ~0xF080;
    HOST_CHECK(Packet->StartController(Extension, &Resources) == MP_STATUS_SUCCESS);
    HOST_CHECK(!Packet->QueryCompanionPortInfo(Extension, 1, &Info));
}

/* Another driver of the ports is gone, they come back with their changes */
static VOID TestTakePorts(VOID)
{
    ULONG Port;

    StartController();
    for (Port = 1; Port <= HwPorts; Port++)
        SetPort(Port, 0x3000);
    HwPortDevice[2] = 3;
    HwSetOp(OP_CONFIG, 0);
    Packet->TakePortControl(Extension);
    HOST_CHECK(HwOp(OP_CONFIG) == 1);
    for (Port = 1; Port <= HwPorts; Port++)
        HOST_CHECK_MSG((PORT(Port) & 0x3000) == 0x1000, "port %u is %#x", Port, PORT(Port));
    HOST_CHECK_MSG((PORT(2) & 3) == 3, "the change of port 2 is lost, %#x", PORT(2));
    SetPort(1, 0x2000);
    Packet->TakePortControl(Extension);
    HOST_CHECK_MSG((PORT(1) & 0x3000) == 0x1000, "port 1 is %#x", PORT(1));
    HOST_CHECK_MSG((PORT(2) & 3) == 3, "the change of port 2 is lost, %#x", PORT(2));
}

/* A controller with a translator in its root hub: host mode after every reset, and no companions */
static VOID TestTranslator(VOID)
{
    ULONG Mode, Round;

    for (Round = 0; Round < 2; Round++)
    {
        HwTdi = TRUE;
        HwHostPc = Round;
        HwCompanions = HwPortsPerCompanion = 0;
        StartController();
        Mode = Round ? OP_LPM_MODE : OP_MODE;
        HOST_CHECK_MSG((HwOp(Mode) & 3) == 3, "the mode is %#x", HwOp(Mode));
        IsRunning("translator");
        HwSetOp(Mode, 0);
        HwModeReset = 0x18;
        if (Packet->ResetController)
            Packet->ResetController(Extension);
        else
            HwSetOp(Mode, 0x1B);
        HOST_CHECK_MSG(HwOp(Mode) == 0x1B, "the mode after a reset is %#x", HwOp(Mode));
        HwModeReset = 0;
        Works("translator");
        Packet->StopController(Extension, TRUE);
    }
}

static VOID (*const Cases[])(VOID) =
{
    TestStart, TestBadStart, TestHandOver, TestCapabilityLists, TestStop, TestInterrupts, TestFrameNumber, TestSystemError, TestGone,
    TestSuspend, TestWakeUp, TestLostCorePower, TestLostPower, TestCompanions, TestTakePorts, TestTranslator, TestPacket
};
static const PCSTR Names[] =
{
    "start", "bad start", "hand-over", "capability lists", "stop", "interrupts", "frame number", "system error", "gone", "suspend",
    "wake-up", "lost core power", "lost power", "companions", "take ports", "translator", "packet"
};

int main(int argc, char **argv)
{
    return RunCases(Cases, Names, RTL_NUMBER_OF(Cases), argc, argv);
}
