/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Endpoints and schedules of the EHCI miniport, on a model of the controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci_fixture.h"

/* To the begin of a round of 32 frames */
static VOID RunToRound(VOID)
{
    while (HwOp(OP_FRAME) & 0xFF)
        HwRun(1);
}

static VOID ClearVisits(PTEST_PIPE Pipe)
{
    Pipe->Hw->Visits = 0;
    memset(Pipe->Hw->VisitFrames, 0, sizeof(Pipe->Hw->VisitFrames));
    memset(Pipe->Hw->VisitMicroframes, 0, sizeof(Pipe->Hw->VisitMicroframes));
}

/* A transfer that the device has no data for */
static VOID StartWaiting(PTEST_PIPE Pipe, PTEST_TRANSFER Test)
{
    PrepareTransfer(Test, TRUE, 0, 0, 8);
    HOST_CHECK(SubmitLater(Pipe, Test) == MP_STATUS_SUCCESS);
}

static VOID EndWaiting(PTEST_PIPE Pipe, PTEST_TRANSFER Test)
{
    SetState(Pipe, USBPORT_ENDPOINT_PAUSED);
    Abort(Pipe, Test);
    HOST_CHECK(!Test->Completions);
    FreeTransfer(Test);
}

/* The driver has done with the memory of the endpoint, and nobody may look at it any more */
static VOID Close(PTEST_PIPE Pipe)
{
    SetState(Pipe, USBPORT_ENDPOINT_REMOVE);
    Packet->CloseEndpoint(Extension, Pipe->Endpoint, FALSE);
    memset(Pipe->Endpoint, 0xCC, Packet->MiniPortEndpointSize);
    memset((PVOID)Pipe->Properties.BufferVA, 0xCC, Pipe->Properties.BufferLength);
    free(Pipe->Endpoint);
    Pipe->Hw->Address = 0xFF;
}

/* Two rounds of 32 frames: which frames and how many microframes in them */
static VOID CheckVisits(PTEST_PIPE Pipe, ULONG Frames, ULONG Offset, ULONG PerFrame, PCSTR Name)
{
    ULONG i, Bad = 0;

    for (i = 0; i < 32; i++)
        Bad += Pipe->Hw->VisitFrames[i] != (i % Frames == Offset ? 2 * PerFrame : 0);
    HOST_CHECK_MSG(!Bad, "%s: every %u frames from %u, %u frames are wrong, %u visits instead of %u", Name, Frames, Offset, Bad,
                   Pipe->Hw->Visits, 64 / Frames * PerFrame);
}

/* The period in microframes and the offset choose the frames, then the microframes at even distances */
static VOID TestHighSpeedPeriods(VOID)
{
    static const UCHAR First[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
    ULONG Period, Offset, Frames, Step, Microframe, i, Start;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    for (Period = 1; Period <= 32; Period *= 2)
    {
        Frames = max(Period / 8, 1);
        Step = min(Period, 8);
        for (Offset = 0; Offset < Period; Offset++)
        {
            Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, (UCHAR)Period, Offset);
            StartWaiting(&Pipe, &Test);
            RunToRound();
            ClearVisits(&Pipe);
            HwRun(512);
            CheckVisits(&Pipe, Frames, Offset % Frames, 8 / Step, "high speed");
            Start = First[Offset / Frames * 8 / Step];
            for (i = Microframe = 0; Microframe < 8; Microframe++)
                i += (Pipe.Hw->VisitMicroframes[Microframe] != 0) != (Microframe % Step == Start % Step);
            HOST_CHECK_MSG(!i, "period %u, offset %u: %u microframes are wrong", Period, Offset, i);
            EndWaiting(&Pipe, &Test);
            Close(&Pipe);
            HwPipeCount--;
        }
    }
}

/* The port driver books the frames Offset, Offset + Period and so on in the translator */
static VOID TestSplitPeriods(VOID)
{
    ULONG Period, Offset;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    for (Period = 1; Period <= 32; Period *= 2)
    {
        for (Offset = 0; Offset < Period; Offset++)
        {
            Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, Offset & 1 ? UsbLowSpeed : UsbFullSpeed, TRUE, 8, (UCHAR)Period, Offset);
            StartWaiting(&Pipe, &Test);
            RunToRound();
            ClearVisits(&Pipe);
            HwRun(512);
            CheckVisits(&Pipe, Period, Offset, 1, "split");
            EndWaiting(&Pipe, &Test);
            Close(&Pipe);
            HwPipeCount--;
        }
    }
}

/* Endpoints of all periods together, opened and closed in any order, with transfers on some of them */
static VOID TestMixture(VOID)
{
    struct { TEST_PIPE Pipe; TEST_TRANSFER Test; ULONG Frames, Offset, PerFrame, Type; BOOLEAN IsOpen, IsPaused; } Slots[24] = { 0 };
    ULONG Round, i, n, Period;

    StartController();
    HwStaleRing = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Slots); i++)
        HwPipes[i].Address = 0xFF;
    HwPipeCount = RTL_NUMBER_OF(Slots);
    for (Round = 0; Round < 700; Round++)
    {
        n = Random(RTL_NUMBER_OF(Slots));
        if (!Slots[n].IsOpen)
        {
            Slots[n].Type = Random(4);
            Period = 1u << Random(6);
            OpenAt = n;
            PipesOpened = n;
            if (Slots[n].Type == 0)
            {
                Open(&Slots[n].Pipe, USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, TRUE, 64, 0, 0);
            }
            else if (Slots[n].Type == 1)
            {
                Open(&Slots[n].Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
            }
            else
            {
                Slots[n].Offset = Random(Period);
                Open(&Slots[n].Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, Slots[n].Type == 2 ? UsbHighSpeed : UsbFullSpeed, TRUE, 64, (UCHAR)Period,
                     Slots[n].Offset);
                Slots[n].Frames = Slots[n].Type == 2 ? max(Period / 8, 1) : Period;
                Slots[n].PerFrame = Slots[n].Type == 2 ? 8 / min(Period, 8) : 1;
                Slots[n].Offset %= Slots[n].Frames;
                StartWaiting(&Slots[n].Pipe, &Slots[n].Test);
            }
            Slots[n].IsOpen = TRUE;
            Slots[n].IsPaused = FALSE;
        }
        else if (Random(3))
        {
            Slots[n].IsPaused = !Slots[n].IsPaused;
            SetState(&Slots[n].Pipe, Slots[n].IsPaused ? USBPORT_ENDPOINT_PAUSED : USBPORT_ENDPOINT_ACTIVE);
        }
        else
        {
            if (Slots[n].Type >= 2)
                EndWaiting(&Slots[n].Pipe, &Slots[n].Test);
            Close(&Slots[n].Pipe);
            Slots[n].IsOpen = FALSE;
        }

        if (Round % 10 == 9)
        {
            RunToRound();
            for (i = 0; i < RTL_NUMBER_OF(Slots); i++)
            {
                if (Slots[i].IsOpen)
                    ClearVisits(&Slots[i].Pipe);
            }
            HwRun(512);
            for (i = 0; i < RTL_NUMBER_OF(Slots); i++)
            {
                if (!Slots[i].IsOpen || Slots[i].Type < 2)
                    continue;
                if (Slots[i].IsPaused)
                    HOST_CHECK(!Slots[i].Pipe.Hw->Visits);
                else
                    CheckVisits(&Slots[i].Pipe, Slots[i].Frames, Slots[i].Offset, Slots[i].PerFrame, "mixture");
            }
            for (i = 0; i < RTL_NUMBER_OF(Slots); i++)
            {
                TEST_TRANSFER Test;

                if (!Slots[i].IsOpen || Slots[i].Type != 1 || Slots[i].IsPaused)
                    continue;
                PrepareTransfer(&Test, TRUE, 0, 0, 2000);
                Slots[i].Pipe.Hw->Supply = 2000;
                HOST_CHECK(SubmitLater(&Slots[i].Pipe, &Test) == MP_STATUS_SUCCESS);
                RunUntilDone(&Slots[i].Pipe, &Test);
                HOST_CHECK(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 2000);
                FreeTransfer(&Test);
            }
        }
        if (HostCheckFailures > 10)
            return;
    }
}

/* The transfer in the queue goes on at the new place, and a paused endpoint stays out of the schedule */
static VOID TestRebalance(VOID)
{
    static const struct { UCHAR Period, Offset, Start, Complete; } Places[] =
        { { 8, 5, 0x01, 0x1C }, { 4, 1, 0x02, 0x38 }, { 4, 2, 0x08, 0xE0 }, { 1, 0, 0x10, 0xC0 }, { 32, 31, 0x04, 0x70 } };
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;
    ULONG i;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, TRUE, 8, 2, 1);
    for (i = 0; i < RTL_NUMBER_OF(Places) * 2; i++)
    {
        BOOLEAN IsPaused = i & 1;

        PrepareTransfer(&Test, TRUE, 0, 0, 100);
        Pipe.Hw->Sent = 0;
        Pipe.Hw->Supply = 24;
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        HwRun(2000);
        HOST_CHECK(!Pipe.Hw->Supply);
        if (IsPaused)
            SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);

        Pipe.Properties.Period = Places[i / 2].Period;
        Pipe.Properties.ScheduleOffset = Places[i / 2].Offset;
        Pipe.Hw->StartMask = Pipe.Properties.InterruptScheduleMask = Places[i / 2].Start;
        Pipe.Hw->CompleteMask = Pipe.Properties.SplitCompletionMask = Places[i / 2].Complete;
        Packet->RebalanceEndpoint(Extension, &Pipe.Properties, Pipe.Endpoint);

        RunToRound();
        ClearVisits(&Pipe);
        HwRun(512);
        if (IsPaused)
        {
            HOST_CHECK_MSG(!Pipe.Hw->Visits, "a paused endpoint is polled after a rebalance");
            SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);
            RunToRound();
            ClearVisits(&Pipe);
            HwRun(512);
        }
        CheckVisits(&Pipe, Places[i / 2].Period, Places[i / 2].Offset, 1, "after a rebalance");
        Pipe.Hw->Supply = 76;
        RunUntilDone(&Pipe, &Test);
        HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 100 && DataIs(&Test, &Pipe, 0, 100),
                       "place %u: the transfer ends %u times with %#x and %u bytes", i / 2, Test.Completions, Test.Status, Test.Length);
        HOST_CHECK(!Pipe.Hw->ToggleErrors);
        FreeTransfer(&Test);
        if (HostCheckFailures > 10)
            return;
    }
}

/* Endpoint 0 before and after the address, and the pipes of a device that was reset */
static VOID TestReopen(VOID)
{
    ULONG Type, i;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    for (Type = USBPORT_TRANSFER_TYPE_CONTROL; Type <= USBPORT_TRANSFER_TYPE_INTERRUPT; Type++)
    {
        if (Type == USBPORT_TRANSFER_TYPE_CONTROL)
            Open(&Pipe, Type, UsbFullSpeed, TRUE, 8, 0, 0);
        else
            Open(&Pipe, Type, UsbHighSpeed, TRUE, 512, Type == USBPORT_TRANSFER_TYPE_INTERRUPT ? 8 : 0, 0);
        for (i = 0; i < 4; i++)
        {
            SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
            Pipe.Properties.DeviceAddress = 40 + i;
            Pipe.Hw->Address = (UCHAR)(40 + i);
            if (Type == USBPORT_TRANSFER_TYPE_CONTROL)
                Pipe.Properties.MaxPacketSize = Pipe.Hw->MaxPacket = 8u << i;
            Packet->ReopenEndpoint(Extension, &Pipe.Properties, Pipe.Endpoint);
            if (Type != USBPORT_TRANSFER_TYPE_CONTROL)
            {
                Packet->SetEndpointDataToggle(Extension, Pipe.Endpoint, 0);
                Packet->SetEndpointStatus(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_RUN);
                Pipe.Hw->Toggle = 0;
            }
            SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);

            PrepareTransfer(&Test, TRUE, 0, 0, 200);
            Test.Parameters.SetupPacket.bmRequestType.B = 0x80;
            Test.Parameters.SetupPacket.wLength = 200;
            Pipe.Hw->Sent = 0;
            Pipe.Hw->Supply = 200;
            HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
            RunUntilDone(&Pipe, &Test);
            HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 200 && DataIs(&Test, &Pipe, 0, 200),
                           "type %u, address %u: %u times, %#x with %u bytes", Type, 40 + i, Test.Completions, Test.Status, Test.Length);
            HOST_CHECK(!Pipe.Hw->ToggleErrors && !Pipe.Hw->OrderErrors);
            FreeTransfer(&Test);
        }
        Close(&Pipe);
    }
}

/* A queue head is only free when the controller has said so, or its schedule stands */
static VOID TestLetGo(VOID)
{
    ULONG i, Waits, Packets;
    TEST_TRANSFER Test;
    TEST_PIPE Pipes[3];

    HwStaleRing = TRUE;
    StartController();
    for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
        Open(&Pipes[i], USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 0x1000);
    HOST_CHECK(SubmitLater(&Pipes[1], &Test) == MP_STATUS_SUCCESS);
    HwRun(8);

    /* A controller that answers keeps its schedule */
    SetState(&Pipes[0], USBPORT_ENDPOINT_PAUSED);
    SetState(&Pipes[0], USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK_MSG(!HwAsyncStops, "the schedule is stopped %u times", HwAsyncStops);

    HwHoldDoorbell = TRUE;
    Packet->SetEndpointState(Extension, Pipes[1].Endpoint, USBPORT_ENDPOINT_PAUSED);
    for (i = 0; i < 80; i++)
    {
        HwPass(1000);
        Packet->CheckController(Extension);
        if (Packet->GetEndpointState(Extension, Pipes[1].Endpoint) == USBPORT_ENDPOINT_PAUSED)
            break;
    }
    HOST_CHECK_MSG(i == 80, "paused after %u ms, while the controller still holds the queue head", i);

    /* It works on it, too */
    Packets = Pipes[1].Hw->Packets;
    Pipes[1].Hw->Supply = 512;
    HwRun(8);
    HOST_CHECK(Pipes[1].Hw->Packets == Packets + 1);

    for (Waits = 0; Waits < 100 && Packet->GetEndpointState(Extension, Pipes[1].Endpoint) != USBPORT_ENDPOINT_PAUSED; Waits++)
    {
        HwPass(1000);
        Packet->CheckController(Extension);
    }
    HOST_CHECK_MSG(Waits && Waits < 100, "%u ms later the endpoint is %s", Waits, Waits < 100 ? "paused" : "still not paused");
    HOST_CHECK(Abort(&Pipes[1], &Test) == 512);
    FreeTransfer(&Test);
    Packets = Pipes[1].Hw->Packets;
    HwRun(100);
    HOST_CHECK(Pipes[1].Hw->Packets == Packets);

    /* The others go on, with a doorbell that is answered or not */
    for (i = 0; i < 4; i++)
    {
        TEST_TRANSFER Next;
        PTEST_PIPE Pipe = &Pipes[i & 2];

        HwHoldDoorbell = i & 1;
        if (i == 2)
            Close(&Pipes[1]);
        PrepareTransfer(&Next, TRUE, 0, 0, 1024);
        Pipe->Hw->Sent = 0;
        Pipe->Hw->Supply = 1024;
        HOST_CHECK(SubmitLater(Pipe, &Next) == MP_STATUS_SUCCESS);
        for (Waits = 0; Waits < 300 && !Next.Completions; Waits++)
        {
            HwPass(1000);
            Packet->CheckController(Extension);
            Packet->PollEndpoint(Extension, Pipe->Endpoint);
        }
        HOST_CHECK_MSG(Next.Completions == 1 && Next.Status == USBD_STATUS_SUCCESS && Next.Length == 1024 && DataIs(&Next, Pipe, 0, 1024),
                       "transfer %u ends %u times, %#x with %u bytes", i, Next.Completions, Next.Status, Next.Length);
        FreeTransfer(&Next);
    }
}

/* The schedule is stopped because the doorbell has no answer. A new endpoint does not start it before that is over */
static VOID TestLateDoorbell(VOID)
{
    TEST_PIPE Paused, Other;
    ULONG i;

    StartController();
    Open(&Paused, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    HOST_CHECK(TryOpen(&Other, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0) == MP_STATUS_SUCCESS);
    HwHoldDoorbell = TRUE;
    Packet->SetEndpointState(Extension, Paused.Endpoint, USBPORT_ENDPOINT_PAUSED);
    for (i = 0; i < 1000 && (HwOp(OP_COMMAND) & 0x20); i++)
    {
        HwPass(1000);
        Packet->CheckController(Extension);
    }
    HOST_CHECK_MSG(i < 1000, "the schedule is not stopped");
    Packet->SetEndpointState(Extension, Other.Endpoint, USBPORT_ENDPOINT_ACTIVE);
    HwRun(8);
    Packet->PollEndpoint(Extension, Other.Endpoint);
    HwRun(8);
    HOST_CHECK_MSG(Packet->GetEndpointState(Extension, Paused.Endpoint) == USBPORT_ENDPOINT_PAUSED, "the schedule runs again, command %#x",
                   HwOp(OP_COMMAND));
    HwRun(8);
    HOST_CHECK(HwOp(OP_COMMAND) & 0x20);
}

static BOOLEAN IsPaused(PTEST_PIPE Pipe)
{
    Packet->CheckController(Extension);
    return Packet->GetEndpointState(Extension, Pipe->Endpoint) == USBPORT_ENDPOINT_PAUSED;
}

/* The status bit of the schedule comes long after the command, or never */
static VOID TestSlowSchedule(VOID)
{
    ULONG Mode, i, Asked;
    TEST_PIPE Pipes[3];

    HwStaleRing = TRUE;
    RegistryIdle = 1;
    StartController();
    for (Mode = 0; Mode < 2; Mode++)
    {
        HwScheduleLag = Mode ? MAXULONG : 400;
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
            HOST_CHECK(TryOpen(&Pipes[i], USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0) == MP_STATUS_SUCCESS);
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
            Packet->SetEndpointState(Extension, Pipes[i].Endpoint, USBPORT_ENDPOINT_ACTIVE);
        HwRun(8);
        HOST_CHECK((HwOp(OP_COMMAND) & 0x20) && !(HwOp(OP_STATUS) & 0x8000));

        /* The controller can begin with the endpoint at any time */
        Packet->SetEndpointState(Extension, Pipes[0].Endpoint, USBPORT_ENDPOINT_PAUSED);
        for (i = 0; i < 40; i++)
        {
            Asked = SoftInterrupts;
            if (IsPaused(&Pipes[0]))
                break;
            HOST_CHECK(SoftInterrupts > Asked);
            HwPass(1000);
        }
        HOST_CHECK_MSG(i == 40, "mode %u: paused after %u ms, command %#x, status %#x", Mode, i, HwOp(OP_COMMAND), HwOp(OP_STATUS));
        for (; i < 400 && !IsPaused(&Pipes[0]); i++)
            HwPass(1000);
        HOST_CHECK_MSG(i < 400, "mode %u: never paused, command %#x, status %#x", Mode, HwOp(OP_COMMAND), HwOp(OP_STATUS));

        HwScheduleLag = 0;
        for (i = 0; i < 8; i++)
        {
            HwRun(8);
            Packet->CheckController(Extension);
            Packet->PollEndpoint(Extension, Pipes[1].Endpoint);
        }
        HOST_CHECK_MSG((HwOp(OP_COMMAND) & 0x20) && (HwOp(OP_STATUS) & 0x8000), "mode %u: command %#x, status %#x", Mode, HwOp(OP_COMMAND),
                       HwOp(OP_STATUS));
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
            Close(&Pipes[i]);
        HwPipeCount -= RTL_NUMBER_OF(Pipes);
        HwRun(16);
        Packet->CheckController(Extension);
    }
}

/* What the controller has not answered in time: its schedule goes on for a while after the command to stop */
static VOID TestSlowStop(VOID)
{
    TEST_PIPE Pipes[3];
    ULONG Mode, i;

    HwStaleRing = TRUE;
    StartController();
    for (Mode = 0; Mode < 2; Mode++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
            Open(&Pipes[i], USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
        HwRun(8);
        HwDoorbellClears = Mode;
        HwHoldDoorbell = TRUE;
        HwScheduleLag = 400;
        Packet->SetEndpointState(Extension, Pipes[0].Endpoint, USBPORT_ENDPOINT_PAUSED);
        for (i = 0; i < 300 && (HwOp(OP_COMMAND) & 0x20); i++)
        {
            HwPass(1000);
            HOST_CHECK(!IsPaused(&Pipes[0]));
        }
        HOST_CHECK_MSG(i < 300, "mode %u: the schedule is not stopped", Mode);
        for (i = 0; i < 300 && !IsPaused(&Pipes[0]); i++)
            HwPass(1000);
        HOST_CHECK_MSG(i >= 45 && i < 60, "mode %u: paused %u ms after the command, the schedule stops after 50", Mode, i);

        /* The answer comes in time, but nobody looks at it before the time is over. The next one gets its own time */
        HwHoldDoorbell = FALSE;
        HwScheduleLag = 0;
        HwRun(8);
        Packet->PollEndpoint(Extension, Pipes[1].Endpoint);
        HwRun(8);
        HOST_CHECK((HwOp(OP_COMMAND) & 0x20) && (HwOp(OP_STATUS) & 0x8000));
        HwHoldDoorbell = TRUE;
        Packet->SetEndpointState(Extension, Pipes[1].Endpoint, USBPORT_ENDPOINT_PAUSED);
        HOST_CHECK(!IsPaused(&Pipes[1]));
        Packet->SetEndpointState(Extension, Pipes[2].Endpoint, USBPORT_ENDPOINT_PAUSED);
        HOST_CHECK(!IsPaused(&Pipes[2]));
        HwHoldDoorbell = FALSE;
        HwPass(200000);
        HOST_CHECK(IsPaused(&Pipes[1]));
        HOST_CHECK_MSG(HwOp(OP_COMMAND) & 0x20, "mode %u: the schedule is stopped, command %#x", Mode, HwOp(OP_COMMAND));
        HwRun(8);
        HOST_CHECK(IsPaused(&Pipes[2]));
        HwDoorbellClears = FALSE;
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
            Close(&Pipes[i]);
        HwPipeCount -= RTL_NUMBER_OF(Pipes);
    }
}

/* The last word counts when the state changes while the controller has not let go */
static VOID ChangeOfMind(VOID)
{
    static const ULONG States[] = { USBPORT_ENDPOINT_PAUSED, USBPORT_ENDPOINT_ACTIVE, USBPORT_ENDPOINT_REMOVE };
    TEST_PIPE Pipes[4];
    TEST_TRANSFER Test;
    ULONG Round, i, Wanted[4], Visits, Schedules;

    HwStaleRing = TRUE;
    StartController();
    for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
    {
        Open(&Pipes[i], i == 3 ? USBPORT_TRANSFER_TYPE_INTERRUPT : USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, i == 3 ? 1 : 0, 0);
        Wanted[i] = USBPORT_ENDPOINT_ACTIVE;
    }
    for (Round = 0; Round < 4000; Round++)
    {
        i = Random(RTL_NUMBER_OF(Pipes));
        HwHoldDoorbell = Round % 100 < 50;
        Wanted[i] = States[Random(RTL_NUMBER_OF(States))];
        Packet->SetEndpointState(Extension, Pipes[i].Endpoint, Wanted[i]);
        HwRun(Random(4));
        if (!Random(3))
            Packet->CheckController(Extension);
        if (!Random(3))
            Packet->PollEndpoint(Extension, Pipes[Random(RTL_NUMBER_OF(Pipes))].Endpoint);
        if (Round % 50 != 49)
            continue;

        HwHoldDoorbell = FALSE;
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
        {
            for (Visits = 0; Visits < 2000 && Packet->GetEndpointState(Extension, Pipes[i].Endpoint) != Wanted[i]; Visits++)
                HwRun(1);
            HOST_CHECK_MSG(Visits < 2000, "round %u: endpoint %u never gets to state %u", Round, i, Wanted[i]);
        }
        for (i = 0; i < 4; i++)
        {
            HwRun(4);
            Packet->CheckController(Extension);
        }
        Schedules = 0x30;
        if (RegistryIdle == 1)
        {
            for (i = Schedules = 0; i < RTL_NUMBER_OF(Pipes); i++)
                Schedules |= Wanted[i] != USBPORT_ENDPOINT_ACTIVE ? 0 : i == 3 ? 0x10 : 0x20;
        }
        HOST_CHECK_MSG((HwOp(OP_COMMAND) & 0x30) == Schedules, "round %u: command %#x, the endpoints need %#x", Round, HwOp(OP_COMMAND), Schedules);
        for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
        {
            Visits = Pipes[i].Hw->Packets;
            PrepareTransfer(&Test, TRUE, 0, 0, 512);
            HOST_CHECK(SubmitLater(&Pipes[i], &Test) == MP_STATUS_SUCCESS);
            Pipes[i].Hw->Supply = 512;
            HwRun(64);
            HOST_CHECK_MSG((Pipes[i].Hw->Packets != Visits) == (Wanted[i] == USBPORT_ENDPOINT_ACTIVE), "round %u: endpoint %u in state %u has %u packets",
                           Round, i, Wanted[i], Pipes[i].Hw->Packets - Visits);
            if (Wanted[i] == USBPORT_ENDPOINT_ACTIVE)
                RunUntilDone(&Pipes[i], &Test);
            else
                Abort(&Pipes[i], &Test);
            FreeTransfer(&Test);
        }
        if (HostCheckFailures > 10)
            return;
    }
}

static VOID TestChangeOfMind(VOID)
{
    ChangeOfMind();
}

static VOID TestChangeWhenIdle(VOID)
{
    RegistryIdle = 1;
    ChangeOfMind();
}

static ULONG NeededLength(PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    USBPORT_ENDPOINT_REQUIREMENTS Requirements = { 0 };

    Packet->QueryEndpointRequirements(Extension, Properties, &Requirements);
    return Requirements.HeaderBufferSize;
}

static VOID TestRefusals(VOID)
{
    static const struct { ULONG Type; USB_DEVICE_SPEED Speed; UCHAR Period; ULONG Offset; } Bad[] =
    {
        { USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, 0, 0 }, { USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, 0, 0 },
        { USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, 3, 0 }, { USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, 4, 4 },
        { USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, 32, 32 }
    };
    USBPORT_ENDPOINT_PROPERTIES Properties;
    TEST_PIPE Pipe, Good;
    TEST_TRANSFER Test;
    ULONG i;

    StartController();
    for (i = USBPORT_TRANSFER_TYPE_ISOCHRONOUS; i <= USBPORT_TRANSFER_TYPE_INTERRUPT; i++)
    {
        USBPORT_ENDPOINT_REQUIREMENTS Requirements;

        memset(&Properties, 0, sizeof(Properties));
        memset(&Requirements, 0xCC, sizeof(Requirements));
        Properties.TransferType = i;
        Packet->QueryEndpointRequirements(Extension, &Properties, &Requirements);
        if (i == USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
            HOST_CHECK(!Requirements.HeaderBufferSize && !Requirements.MaxTransferSize);
        else
            HOST_CHECK_MSG(Requirements.MaxTransferSize >= 0x1000 && Requirements.MaxTransferSize <= 0x400000, "type %u: transfers of %#x bytes",
                           i, Requirements.MaxTransferSize);
    }

    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
    {
        HOST_CHECK_MSG(TryOpen(&Pipe, Bad[i].Type, Bad[i].Speed, TRUE, 64, Bad[i].Period, Bad[i].Offset) != MP_STATUS_SUCCESS, "case %u is opened", i);
        HwPipeCount--;
    }

    /* Without memory */
    for (i = 0; i < 6; i++)
    {
        HOST_CHECK(TryOpen(&Pipe, USBPORT_TRANSFER_TYPE_CONTROL + i / 2, UsbHighSpeed, TRUE, 64, 1, 0) == MP_STATUS_SUCCESS);
        Properties = Pipe.Properties;
        if (i & 1)
            Properties.BufferVA = 0;
        else
            Properties.BufferLength = NeededLength(&Properties) - 1;
        HOST_CHECK_MSG(Packet->OpenEndpoint(Extension, &Properties, Pipe.Endpoint) != MP_STATUS_SUCCESS, "case %u is opened without memory", i);
        HwPipeCount--;
    }

    /* A period beyond the frame list is polled more often than the device asks for */
    Open(&Good, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, TRUE, 8, 128, 3);
    StartWaiting(&Good, &Test);
    RunToRound();
    ClearVisits(&Good);
    HwRun(512);
    CheckVisits(&Good, 32, 3, 1, "period 128");
    EndWaiting(&Good, &Test);

    /* The schedules are as good as before */
    Open(&Good, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 512);
    Good.Hw->Supply = 512;
    HOST_CHECK(SubmitLater(&Good, &Test) == MP_STATUS_SUCCESS);
    RunUntilDone(&Good, &Test);
    HOST_CHECK(Test.Completions == 1);
    FreeTransfer(&Test);
}

/* With the setting for it, a schedule without endpoints does not keep the memory bus busy */
static VOID TestIdleSchedule(VOID)
{
    TEST_PIPE Bulk, Interrupt;
    TEST_TRANSFER Tests[2];
    ULONG Round, i;

    RegistryIdle = 1;
    StartController();
    HwRun(16);
    HOST_CHECK(!(HwOp(OP_COMMAND) & 0x30));
    for (Round = 0; Round < 10; Round++)
    {
        Open(&Bulk, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
        StartWaiting(&Bulk, &Tests[0]);
        HwRun(4);
        HOST_CHECK((HwOp(OP_COMMAND) & 0x20) && (HwOp(OP_STATUS) & 0x8000));
        Open(&Interrupt, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
        StartWaiting(&Interrupt, &Tests[1]);
        HwRun(4);
        HOST_CHECK((HwOp(OP_COMMAND) & 0x30) == 0x30 && (HwOp(OP_STATUS) & 0xC000) == 0xC000);
        EndWaiting(&Bulk, &Tests[0]);
        Close(&Bulk);
        Packet->CheckController(Extension);
        HwRun(4);
        Packet->CheckController(Extension);
        HwRun(4);
        HOST_CHECK_MSG((HwOp(OP_COMMAND) & 0x30) == 0x10, "round %u: command %#x after the last bulk endpoint", Round, HwOp(OP_COMMAND));
        EndWaiting(&Interrupt, &Tests[1]);
        Close(&Interrupt);
        Packet->CheckController(Extension);
        HwRun(4);
        HOST_CHECK_MSG(!(HwOp(OP_COMMAND) & 0x30), "round %u: command %#x after the last endpoint", Round, HwOp(OP_COMMAND));
        HwPipeCount -= 2;
    }

    /* Wanted again before the controller has stopped: the next look at the endpoint sees to it */
    Open(&Interrupt, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
    Round = SoftInterrupts;
    Packet->SetEndpointState(Extension, Interrupt.Endpoint, USBPORT_ENDPOINT_PAUSED);
    Packet->SetEndpointState(Extension, Interrupt.Endpoint, USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK_MSG(SoftInterrupts > Round, "nobody comes back for the schedule");
    HwRun(8);
    Packet->PollEndpoint(Extension, Interrupt.Endpoint);
    HOST_CHECK_MSG(HwOp(OP_COMMAND) & 0x10, "nobody starts the schedule again, command %#x", HwOp(OP_COMMAND));
    Close(&Interrupt);

    /* The other endpoint of the same schedule goes on */
    for (Round = 0; Round < 2; Round++)
    {
        Open(&Bulk, Round ? USBPORT_TRANSFER_TYPE_INTERRUPT : USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, Round ? 1 : 0, 0);
        Open(&Interrupt, Round ? USBPORT_TRANSFER_TYPE_INTERRUPT : USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, Round ? 1 : 0, 0);
        SetState(&Bulk, USBPORT_ENDPOINT_PAUSED);
        PrepareTransfer(&Tests[0], TRUE, 0, 0, 1024);
        Interrupt.Hw->Supply = 1024;
        HOST_CHECK(SubmitLater(&Interrupt, &Tests[0]) == MP_STATUS_SUCCESS);
        RunUntilDone(&Interrupt, &Tests[0]);
        HOST_CHECK_MSG(Tests[0].Completions == 1 && Tests[0].Length == 1024, "%u ends, %u bytes beside a paused endpoint", Tests[0].Completions,
                       Tests[0].Length);
        FreeTransfer(&Tests[0]);
        HOST_CHECK_MSG((HwOp(OP_COMMAND) & 0x30) == (Round ? 0x10 : 0x20), "command %#x with one endpoint paused", HwOp(OP_COMMAND));
        Close(&Bulk);
        Close(&Interrupt);
        for (i = 0; i < 4; i++)
        {
            HwRun(8);
            Packet->CheckController(Extension);
        }
        HwPipeCount -= 2;
    }

    /* Closed while the controller owes an answer, and nobody asks for the endpoints any more */
    Open(&Bulk, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Open(&Interrupt, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    HwHoldDoorbell = TRUE;
    Packet->SetEndpointState(Extension, Bulk.Endpoint, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(Packet->GetEndpointState(Extension, Bulk.Endpoint) != USBPORT_ENDPOINT_PAUSED);
    Packet->CloseEndpoint(Extension, Bulk.Endpoint, FALSE);
    Packet->CloseEndpoint(Extension, Interrupt.Endpoint, FALSE);
    HwHoldDoorbell = FALSE;
    for (Round = 0; Round < 4; Round++)
    {
        HwRun(8);
        Packet->CheckController(Extension);
    }
    HOST_CHECK_MSG(!(HwOp(OP_COMMAND) & 0x30), "command %#x after the last endpoint is closed", HwOp(OP_COMMAND));
}

/* Without it they stay on, and nothing asks for more interrupts */
static VOID TestBusySchedule(VOID)
{
    TEST_PIPE Bulk, Interrupt;
    TEST_TRANSFER Tests[2];
    ULONG Calls;

    StartController();
    Open(&Bulk, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Open(&Interrupt, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 64, 8, 0);
    StartWaiting(&Bulk, &Tests[0]);
    StartWaiting(&Interrupt, &Tests[1]);
    HwRun(16);
    EndWaiting(&Bulk, &Tests[0]);
    EndWaiting(&Interrupt, &Tests[1]);
    Close(&Bulk);
    Close(&Interrupt);
    HwRun(16);
    Packet->CheckController(Extension);
    HwRun(16);
    HOST_CHECK((HwOp(OP_COMMAND) & 0x30) == 0x30);
    Calls = SoftInterrupts;
    for (HwRun(16); HwOp(OP_FRAME) & 0x3FF; HwRun(1))
        Packet->CheckController(Extension);
    HOST_CHECK_MSG(SoftInterrupts == Calls, "%u calls for an interrupt without a cause", SoftInterrupts - Calls);
}

/* The port driver may give no more memory than the miniport asks for */
static VOID TestExactBuffers(VOID)
{
    ULONG Type, Speed, i;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    ExactBuffers = TRUE;
    StartController();
    for (Type = USBPORT_TRANSFER_TYPE_CONTROL; Type <= USBPORT_TRANSFER_TYPE_INTERRUPT; Type++)
    {
        for (Speed = UsbLowSpeed; Speed <= UsbHighSpeed; Speed++)
        {
            Open(&Pipe, Type, Speed, TRUE, 8, 1, 0);
            for (i = 0; i < 3; i++)
            {
                PrepareTransfer(&Test, TRUE, 0, 0xFFF, 0x1000);
                Test.Parameters.SetupPacket.bmRequestType.B = 0x80;
                Test.Parameters.SetupPacket.wLength = 0x1000;
                Pipe.Hw->Sent = 0;
                Pipe.Hw->Supply = 0x1000;
                HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
                RunUntilDone(&Pipe, &Test);
                HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 0x1000 && DataIs(&Test, &Pipe, 0, 0x1000),
                               "type %u, speed %u: %u times, %#x with %u bytes", Type, Speed, Test.Completions, Test.Status, Test.Length);
                FreeTransfer(&Test);
            }
        }
    }
}

/* A queue head changes only when the controller is through with the frame in which it could see it */
static VOID TestChangeInUse(VOID)
{
    ULONG i, Frame;
    ULONG64 Before;
    PULONG Qh;
    TEST_PIPE Pipe;

    StartController();
    for (i = 0; i < 2; i++)
    {
        Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbFullSpeed, TRUE, 8, 1, 0);
        HwRun(20);

        /* EHCI 3.6: what the controller keeps of a split transaction that is half done */
        Qh = (PULONG)Pipe.Properties.BufferVA;
        Qh[6] = (Qh[6] & ~0xC00) | 0x80000402;
        Qh[8] |= 0x5C;
        Qh[9] |= 0x165;
        Frame = HwOp(OP_FRAME) >> 3;
        if (i)
            Packet->RebalanceEndpoint(Extension, &Pipe.Properties, Pipe.Endpoint);
        else
            HOST_CHECK(Packet->ReopenEndpoint(Extension, &Pipe.Properties, Pipe.Endpoint) == MP_STATUS_SUCCESS);
        HOST_CHECK_MSG(HwOp(OP_FRAME) >> 3 != Frame && (HwOp(OP_FRAME) >> 3) - Frame <= 2, "changed in the same frame, or after %u",
                       (HwOp(OP_FRAME) >> 3) - Frame);
        HOST_CHECK_MSG((Qh[6] & 0x80000C06) == 0x80000C00 && !(Qh[8] & 0xFF) && !(Qh[9] & 0xFFF), "the old split transaction goes on, %#x %#x %#x",
                       Qh[6], Qh[8], Qh[9]);
        Close(&Pipe);
    }

    /* A controller that stands does not come to the next frame */
    Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, UsbHighSpeed, TRUE, 8, 1, 0);
    HwRun(20);
    HwSetOp(OP_COMMAND, HwOp(OP_COMMAND) & ~1);
    HwRun(1);
    Before = HostGetInterruptTime();
    HOST_CHECK(Packet->ReopenEndpoint(Extension, &Pipe.Properties, Pipe.Endpoint) == MP_STATUS_SUCCESS);
    HOST_CHECK_MSG(HostGetInterruptTime() - Before < 1000, "%u us for a controller that stands", (ULONG)(HostGetInterruptTime() - Before) / 10);
}

/* The port driver does not always ask for the state, and it can close an endpoint that it has not removed */
static VOID TestStates(VOID)
{
    ULONG Type, i;
    TEST_PIPE Pipe, Other;
    TEST_TRANSFER Test;

    StartController();
    Open(&Other, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    StartWaiting(&Other, &Test);
    AgeTickets(Extension);
    for (i = 0; i < 6; i++)
    {
        Type = i & 1 ? USBPORT_TRANSFER_TYPE_BULK : USBPORT_TRANSFER_TYPE_INTERRUPT;
        HOST_CHECK(TryOpen(&Pipe, Type, UsbHighSpeed, TRUE, 512, 1, 0) == MP_STATUS_SUCCESS);
        HOST_CHECK(Packet->GetEndpointState(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_PAUSED);
        Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_ACTIVE);
        Pipe.Hw->Supply = 512;
        PrepareTransfer(&Test, TRUE, 0, 0, 512);
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        RunUntilDone(&Pipe, &Test);
        HOST_CHECK_MSG(Test.Completions == 1, "round %u: an active endpoint does not work before somebody asks for its state", i);
        FreeTransfer(&Test);

        /* The controller is slow with another queue head, and an interrupt endpoint has nothing to do with that */
        HwHoldDoorbell = TRUE;
        if (Type == USBPORT_TRANSFER_TYPE_INTERRUPT)
        {
            Packet->SetEndpointState(Extension, Other.Endpoint, USBPORT_ENDPOINT_PAUSED);
            Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_PAUSED);
            HOST_CHECK_MSG(Packet->GetEndpointState(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_PAUSED, "round %u: the interrupt endpoint waits", i);
            HOST_CHECK(Packet->GetEndpointState(Extension, Other.Endpoint) != USBPORT_ENDPOINT_PAUSED);
            HwHoldDoorbell = FALSE;
            SetState(&Other, USBPORT_ENDPOINT_ACTIVE);
        }
        HwHoldDoorbell = FALSE;

        if (i >= 4)
            Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_ACTIVE);
        Packet->CloseEndpoint(Extension, Pipe.Endpoint, FALSE);
        HwRun(64);
        Packet->CheckController(Extension);
        HwRun(64);
        memset(Pipe.Endpoint, 0xCC, Packet->MiniPortEndpointSize);
        memset((PVOID)Pipe.Properties.BufferVA, 0xCC, Pipe.Properties.BufferLength);
        free(Pipe.Endpoint);
        Pipe.Hw->Address = 0xFF;
        HwRun(64);
        Packet->CheckController(Extension);
    }
}

static VOID (*const Cases[])(VOID) =
{
    TestHighSpeedPeriods, TestSplitPeriods, TestMixture, TestRebalance, TestReopen, TestLetGo, TestChangeOfMind, TestRefusals, TestIdleSchedule,
    TestBusySchedule, TestExactBuffers, TestChangeInUse, TestStates, TestChangeWhenIdle, TestLateDoorbell,
    TestSlowSchedule, TestSlowStop
};
static const PCSTR Names[] =
{
    "high speed periods", "split periods", "mixture", "rebalance", "reopen", "let go", "change of mind", "refusals", "idle schedule", "busy schedule",
    "exact buffers", "change in use", "states", "change when idle", "late doorbell", "slow schedule", "slow stop"
};

int main(int argc, char **argv)
{
    return RunCases(Cases, Names, RTL_NUMBER_OF(Cases), argc, argv);
}
