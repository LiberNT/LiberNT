/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfers of the EHCI miniport, on a model of the controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci_fixture.h"

static VOID PipeIsClean(PTEST_PIPE Pipe, PCSTR Name)
{
    HOST_CHECK_MSG(!Pipe->Hw->ToggleErrors && !Pipe->Hw->OrderErrors, "%s: %u toggle errors, %u packets out of order", Name,
                   Pipe->Hw->ToggleErrors, Pipe->Hw->OrderErrors);
}

/* One transfer from its submit to its end. A device sends Sent bytes, a host all of them */
static VOID Transfer(PTEST_PIPE Pipe, ULONG Offset, ULONG Length, ULONG Sent, PCSTR Name)
{
    BOOLEAN In = Pipe->Hw->In;
    ULONG Before = In ? Pipe->Hw->Sent : Pipe->Hw->Received, Packets = Pipe->Hw->Packets, Expected, Interrupts = HwInterrupts;
    TEST_TRANSFER Test;
    MPSTATUS Status;

    PrepareTransfer(&Test, In, 0, Offset, Length);
    if (In)
    {
        Pipe->Hw->Supply = Sent;
        Pipe->Hw->Ends = Sent < Length || !Length ? Sent % Pipe->Hw->MaxPacket == 0 : 0;
    }
    else
    {
        FillData(&Test, Pipe, Before);
    }

    Status = SubmitLater(Pipe, &Test);
    HOST_CHECK_MSG(Status == MP_STATUS_SUCCESS, "%s: %u bytes at %#x, submit gives %u", Name, Length, Offset, Status);
    if (Status)
        return;
    RunUntilDone(Pipe, &Test);

    HOST_CHECK_MSG(HwInterrupts == Interrupts + 1, "%s: %u bytes at %#x, %u interrupts", Name, Length, Offset, HwInterrupts - Interrupts);
    HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == (In ? Sent : Length),
                   "%s: %u bytes at %#x end %u times with %#x and %u bytes", Name, Length, Offset, Test.Completions, Test.Status, Test.Length);
    Expected = In ? Sent / Pipe->Hw->MaxPacket + (Sent < Length || !Length || Sent % Pipe->Hw->MaxPacket ? 1 : 0) :
                    max(1, (Length + Pipe->Hw->MaxPacket - 1) / Pipe->Hw->MaxPacket);
    HOST_CHECK_MSG(Pipe->Hw->Packets - Packets == Expected, "%s: %u bytes at %#x take %u packets, not %u", Name, Length, Offset,
                   Pipe->Hw->Packets - Packets, Expected);
    if (In)
        HOST_CHECK_MSG(DataIs(&Test, Pipe, Before, Sent), "%s: %u bytes at %#x have come wrong", Name, Length, Offset);
    else
        HOST_CHECK(Pipe->Hw->Received - Before == Length);
    PipeIsClean(Pipe, Name);
    HwRun(8);
    Packet->PollEndpoint(Extension, Pipe->Endpoint);
    HOST_CHECK(Test.Completions == 1);
    FreeTransfer(&Test);
}

static const ULONG Lengths[] =
{
    1, 7, 8, 63, 64, 65, 511, 512, 513, 1024, 4095, 4096, 4097, 0x4000, 0x4001, 0x4FFF, 0x5000, 0x5001, 0x5200, 0x9C00, 0x10000
};
static const ULONG Offsets[] = { 0, 1, 0x10, 0x200, 0x7FF, 0xE00, 0xFFF };

static VOID AllLengths(PTEST_PIPE Pipe, ULONG Most, PCSTR Name)
{
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Lengths) && Lengths[i] <= Most; i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Offsets); j++)
        {
            Transfer(Pipe, Offsets[j], Lengths[i], Lengths[i], Name);
            if (HostCheckFailures > 40)
                return;
        }
    }
}

static VOID TestBulk(VOID)
{
    static const struct { USB_DEVICE_SPEED Speed; ULONG MaxPacket; } Kinds[] = { { UsbHighSpeed, 512 }, { UsbFullSpeed, 64 }, { UsbFullSpeed, 8 } };
    TEST_PIPE In, Out;
    ULONG i;

    StartController();
    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        Open(&In, USBPORT_TRANSFER_TYPE_BULK, Kinds[i].Speed, TRUE, Kinds[i].MaxPacket, 0, 0);
        Open(&Out, USBPORT_TRANSFER_TYPE_BULK, Kinds[i].Speed, FALSE, Kinds[i].MaxPacket, 0, 0);
        AllLengths(&In, i ? 0x5200 : 0x10000, "bulk in");
        AllLengths(&Out, i ? 0x5200 : 0x10000, "bulk out");
    }
}

/* The most that a request can have, at any offset in a page */
static VOID TestLargest(VOID)
{
    TEST_PIPE In, Out;
    ULONG i;

    HwAsyncBurst = 64;
    StartController();
    Open(&In, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Open(&Out, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, FALSE, 512, 0, 0);
    HOST_CHECK(In.Properties.MaxTransferSize >= 0x10000 && In.Properties.MaxTransferSize <= 0x700000);
    for (i = 0; i < 3; i++)
    {
        Transfer(&Out, Offsets[i * 3], Out.Properties.MaxTransferSize, 0, "largest bulk out");
        Transfer(&In, Offsets[i * 3], In.Properties.MaxTransferSize, In.Properties.MaxTransferSize, "largest bulk in");
    }
}

static VOID TestShort(VOID)
{
    static const ULONG Parts[] = { 0, 1, 511, 512, 1024, 0x4E00, 0x4FFF, 0x5000, 0x5001, 0x9FFF };
    TEST_PIPE Pipe;
    ULONG i;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    for (i = 0; i < RTL_NUMBER_OF(Parts); i++)
    {
        Transfer(&Pipe, 0, 0xA000, Parts[i], "short bulk in");
        Transfer(&Pipe, 0x234, 0xA000, Parts[i], "short bulk in");
        Transfer(&Pipe, 0, 512, 512, "the next bulk in");
    }
}

/* A transfer without data is one empty packet */
static VOID TestEmpty(VOID)
{
    TEST_PIPE Pipe;
    ULONG Type, In;

    StartController();
    for (Type = USBPORT_TRANSFER_TYPE_BULK; Type <= USBPORT_TRANSFER_TYPE_INTERRUPT; Type++)
    {
        for (In = 0; In < 2; In++)
        {
            PCSTR Name = Type == USBPORT_TRANSFER_TYPE_BULK ? "empty bulk" : "empty interrupt";

            Open(&Pipe, Type, UsbHighSpeed, In, 64, Type == USBPORT_TRANSFER_TYPE_INTERRUPT ? 8 : 0, 0);
            Transfer(&Pipe, 0, 0, 0, Name);
            HOST_CHECK_MSG(Pipe.Hw->EmptyPackets == 1, "%s: %u empty packets", Name, Pipe.Hw->EmptyPackets);
            Transfer(&Pipe, 0, 64, 64, Name);
            Transfer(&Pipe, 0, 0, 0, Name);
            Transfer(&Pipe, 0, 5, 5, Name);
        }
    }
}

static VOID TestInterrupt(VOID)
{
    static const struct { USB_DEVICE_SPEED Speed; ULONG MaxPacket; } Kinds[] =
        { { UsbHighSpeed, 1024 }, { UsbHighSpeed, 100 }, { UsbFullSpeed, 64 }, { UsbLowSpeed, 8 }, { UsbFullSpeed, 3 } };
    TEST_PIPE Pipe;
    ULONG i, In;

    StartController();
    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        for (In = 0; In < 2; In++)
        {
            Open(&Pipe, USBPORT_TRANSFER_TYPE_INTERRUPT, Kinds[i].Speed, In, Kinds[i].MaxPacket, 1, 0);
            Transfer(&Pipe, 0, Kinds[i].MaxPacket, Kinds[i].MaxPacket, "one interrupt packet");
            Transfer(&Pipe, 0x123, 1, 1, "one interrupt byte");
            Transfer(&Pipe, 0xFFF, 10 * Kinds[i].MaxPacket + 1, 10 * Kinds[i].MaxPacket + 1, "ten interrupt packets");
            Transfer(&Pipe, 0xFFF, min(Pipe.Properties.MaxTransferSize, 3000 * Kinds[i].MaxPacket),
                     min(Pipe.Properties.MaxTransferSize, 3000 * Kinds[i].MaxPacket), "the longest interrupt transfer");
            if (In)
                Transfer(&Pipe, 0, 3 * Kinds[i].MaxPacket, Kinds[i].MaxPacket + 1, "a short interrupt transfer");
        }
    }
}

static VOID Control(PTEST_PIPE Pipe, BOOLEAN In, ULONG Offset, ULONG Length, ULONG Sent)
{
    ULONG Setups = Pipe->Hw->Setups, Ends = Pipe->Hw->StatusStages, Before;
    TEST_TRANSFER Test;
    MPSTATUS Status;
    ULONG i;

    PrepareTransfer(&Test, In, 0x4000, Offset, Length);
    for (i = 0; i < 6; i++)
        ((PUCHAR)&Test.Parameters.SetupPacket)[i] = (UCHAR)(i * 37 + Length);
    Test.Parameters.SetupPacket.bmRequestType.B = In ? 0xA1 : 0x21;
    Test.Parameters.SetupPacket.wLength = (USHORT)min(Length, 0xFFFF);
    if (Length)
        Pipe->Hw->Setup[6] = 1;

    Before = In ? Pipe->Hw->Sent : Pipe->Hw->Received;
    Pipe->Hw->Supply = In ? Sent : 0;
    Pipe->Hw->Ends = In && Sent < Length && Sent % Pipe->Hw->MaxPacket == 0;
    if (!In)
        FillData(&Test, Pipe, Before);

    Status = SubmitLater(Pipe, &Test);
    HOST_CHECK_MSG(Status == MP_STATUS_SUCCESS, "control: %u bytes at %#x, submit gives %u", Length, Offset, Status);
    if (Status)
        return;
    RunUntilDone(Pipe, &Test);
    HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == Sent,
                   "control %s: %u bytes at %#x end %u times with %#x and %u bytes, not %u", In ? "in" : "out", Length, Offset, Test.Completions,
                   Test.Status, Test.Length, Sent);
    HOST_CHECK_MSG(Pipe->Hw->Setups == Setups + 1 && Pipe->Hw->StatusStages == Ends + 1, "control: %u setup, %u status stages",
                   Pipe->Hw->Setups - Setups, Pipe->Hw->StatusStages - Ends);
    HOST_CHECK(!memcmp(Pipe->Hw->Setup, &Test.Parameters.SetupPacket, 8));
    HOST_CHECK((In ? Pipe->Hw->DataSent : Pipe->Hw->DataReceived) == Sent);
    if (In)
        HOST_CHECK(DataIs(&Test, Pipe, Before, Sent));
    PipeIsClean(Pipe, "control");
    FreeTransfer(&Test);
}

static VOID TestControl(VOID)
{
    static const struct { USB_DEVICE_SPEED Speed; ULONG MaxPacket; } Kinds[] =
        { { UsbHighSpeed, 64 }, { UsbFullSpeed, 64 }, { UsbFullSpeed, 8 }, { UsbLowSpeed, 8 } };
    TEST_PIPE Pipe;
    ULONG i, j, k;

    HwAsyncBurst = 64;
    StartController();
    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    {
        Open(&Pipe, USBPORT_TRANSFER_TYPE_CONTROL, Kinds[i].Speed, TRUE, Kinds[i].MaxPacket, 0, 0);
        Control(&Pipe, FALSE, 0, 0, 0);
        Control(&Pipe, TRUE, 0, 18, 18);
        Control(&Pipe, TRUE, 0, 255, 18);
        Control(&Pipe, TRUE, 0, 255, 0);
        Control(&Pipe, TRUE, 0, 0x6000, 0x1000);
        Control(&Pipe, TRUE, 0x40, 0x6000, 0x5010);
        for (j = 0; j < RTL_NUMBER_OF(Lengths) && Lengths[j] <= (i ? 0x5200 : 0x10000); j++)
        {
            for (k = 0; k < RTL_NUMBER_OF(Offsets); k++)
            {
                Control(&Pipe, TRUE, Offsets[k], Lengths[j], Lengths[j]);
                Control(&Pipe, FALSE, Offsets[k], Lengths[j], Lengths[j]);
                if (HostCheckFailures > 40)
                    return;
            }
        }
    }
}

/* Pages that lie side by side can come as one piece, and the last one can be longer than the transfer */
static VOID TestPieces(VOID)
{
    static const ULONG Sizes[] = { 0x1800, 0x5000, 0x5800, 0xC345 };
    ULONG i, j, Received;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, FALSE, 512, 0, 0);
    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        PrepareTransfer(&Test, FALSE, 0, 0x300, Sizes[i]);
        Test.Sg->SgElementCount = 2;
        Test.Sg->SgElement[0].SgPhysicalAddress.QuadPart = PA_BASE + PA_DATA + 0x300;
        Test.Sg->SgElement[0].SgTransferLength = 0xD00;
        Test.Sg->SgElement[1].SgPhysicalAddress.QuadPart = PA_BASE + PA_DATA + 0x20000;
        Test.Sg->SgElement[1].SgTransferLength = Sizes[i] - 0xD00 + i * 0x100;
        Test.Sg->SgElement[1].SgOffset = 0xD00;
        Received = Pipe.Hw->Received;
        for (j = 0; j < Sizes[i]; j++)
            Memory[PA_DATA + (j < 0xD00 ? 0x300 + j : 0x20000 + j - 0xD00)] = HwPattern(Pipe.Hw->Address + Pipe.Hw->Endpoint, Received + j);
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        RunUntilDone(&Pipe, &Test);
        HOST_CHECK(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == Sizes[i]);
        HOST_CHECK(Pipe.Hw->Received - Received == Sizes[i]);
        PipeIsClean(&Pipe, "pieces");
        FreeTransfer(&Test);
    }
}

/* Several transfers in a queue, in random lengths. More than there is room for are refused, and none is lost */
static VOID TestQueue(VOID)
{
    TEST_TRANSFER Tests[80];
    ULONG Round, i, Count, Order, Left, Sent, Before;
    MPSTATUS Status;
    TEST_PIPE Pipe;

    HwAsyncBurst = 2;
    StartController();
    for (Round = 0; Round < 2; Round++)
    {
        BOOLEAN In = Round & 1;

        Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, In, 512, 0, 0);

        Count = Order = Left = Sent = 0;
        Before = In ? Pipe.Hw->Sent : Pipe.Hw->Received;
        CompletionOrder = 0;
        while (Count < RTL_NUMBER_OF(Tests) || Left)
        {
            if (Count < RTL_NUMBER_OF(Tests) && Random(3))
            {
                ULONG Length = 1 + Random(0x9000);

                PrepareTransfer(&Tests[Count], In, Count * 0x10000, Random(0x1000), Length);
                if (!In)
                    FillData(&Tests[Count], &Pipe, Before + Sent);
                Status = Submit(&Pipe, &Tests[Count]);
                if (Status == MP_STATUS_SUCCESS)
                {
                    /* A packet that is not full ends each of them */
                    Sent += Length;
                    if (In)
                    {
                        while (Pipe.Hw->Supply)
                        {
                            HwRun(1);
                            Packet->PollEndpoint(Extension, Pipe.Endpoint);
                        }
                        Pipe.Hw->Supply = Length;
                    }
                    Count++;
                    Left++;
                }
                else
                {
                    HOST_CHECK_MSG(Status == MP_STATUS_BUSY || Status == MP_STATUS_NO_RESOURCES, "submit gives %u, %u wait", Status, Left);
                    FreeTransfer(&Tests[Count]);
                    HwRun(1);
                }
            }
            else
            {
                HwRun(Random(4));
            }
            Packet->PollEndpoint(Extension, Pipe.Endpoint);
            for (i = 0; i < Count; i++)
            {
                if (Tests[i].Miniport && Tests[i].Completions)
                {
                    HOST_CHECK(Tests[i].Order == i + 1 && Tests[i].Completions == 1 && Tests[i].Status == USBD_STATUS_SUCCESS);
                    HOST_CHECK(Tests[i].Length == Tests[i].Parameters.TransferBufferLength);
                    FreeTransfer(&Tests[i]);
                    Left--;
                }
            }
        }
        HOST_CHECK((In ? Pipe.Hw->Sent : Pipe.Hw->Received) - Before == Sent);
        PipeIsClean(&Pipe, "queue");
    }
}

/* The driver looks after every packet, while the controller is already at the next request */
static VOID TestControlQueue(VOID)
{
    TEST_TRANSFER Tests[4];
    TEST_PIPE Pipe;
    ULONG i;

    HwAsyncBurst = 1;
    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, TRUE, 64, 0, 0);
    /* Five packets each, and a look after every seven: the next request is in its middle when one ends */
    Pipe.Hw->Supply = RTL_NUMBER_OF(Tests) * 192;
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        PrepareTransfer(&Tests[i], TRUE, i * 0x1000, 0, 192);
        Tests[i].Parameters.SetupPacket.bmRequestType.B = 0x80;
        Tests[i].Parameters.SetupPacket.wLength = 192;
        HOST_CHECK(SubmitLater(&Pipe, &Tests[i]) == MP_STATUS_SUCCESS);
    }
    for (i = 0; i < 100; i++)
    {
        HwRun(7);
        Packet->PollEndpoint(Extension, Pipe.Endpoint);
    }
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        HOST_CHECK_MSG(Tests[i].Completions == 1 && Tests[i].Status == USBD_STATUS_SUCCESS && Tests[i].Length == 192 &&
                       DataIs(&Tests[i], &Pipe, i * 192, 192), "request %u ends %u times with %#x and %u bytes", i, Tests[i].Completions,
                       Tests[i].Status, Tests[i].Length);
        FreeTransfer(&Tests[i]);
    }
    HOST_CHECK_MSG(Pipe.Hw->Setups == RTL_NUMBER_OF(Tests) && Pipe.Hw->StatusStages == RTL_NUMBER_OF(Tests), "%u requests, %u ends",
                   Pipe.Hw->Setups, Pipe.Hw->StatusStages);
}

/* Every room in the queue comes back, also after transfers that did not fit */
static VOID TestRoom(VOID)
{
    static TEST_TRANSFER Tests[1000];
    TEST_TRANSFER Empty;
    ULONG Round, Count, First = 0, i;
    TEST_PIPE Pipe;

    StartController();
    for (Round = 0; Round < 80; Round++)
    {
        if (Round % 40 == 0)
            Open(&Pipe, Round ? USBPORT_TRANSFER_TYPE_BULK : USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, !Round, 64, 0, 0);
        for (Count = 0; Count < RTL_NUMBER_OF(Tests); Count++)
        {
            PrepareTransfer(&Tests[Count], FALSE, 0, 0, 0);
            if (Submit(&Pipe, &Tests[Count]) != MP_STATUS_SUCCESS)
                break;
        }
        HOST_CHECK(Count && Count < RTL_NUMBER_OF(Tests));
        if (Round % 40 == 0)
            First = Count;
        HOST_CHECK_MSG(Count == First, "round %u: room for %u, not %u", Round, Count, First);

        /* One that needs more descriptors than are left, and one that the list does not cover */
        PrepareTransfer(&Empty, TRUE, 0, 1, 0x10000);
        HOST_CHECK(Submit(&Pipe, &Empty) != MP_STATUS_SUCCESS);
        for (i = 0; i < Count; i++)
        {
            RunUntilDone(&Pipe, &Tests[i]);
            HOST_CHECK(Tests[i].Completions == 1 && Tests[i].Status == USBD_STATUS_SUCCESS);
            FreeTransfer(&Tests[i]);
        }
        Empty.Sg->SgElementCount = Round % 4;
        HOST_CHECK(Submit(&Pipe, &Empty) == MP_STATUS_FAILURE);
        Empty.Sg->SgElementCount = 0;
        HOST_CHECK(Submit(&Pipe, &Empty) == MP_STATUS_FAILURE);
        FreeTransfer(&Empty);
        if (HostCheckFailures)
            return;
    }
}

static const struct { ULONG Answer; USBD_STATUS Status; } Errors[] =
{
    { HW_ANSWER_STALL, USBD_STATUS_STALL_PID }, { HW_ANSWER_ERROR, USBD_STATUS_XACT_ERROR }, { HW_ANSWER_BABBLE, USBD_STATUS_BABBLE_DETECTED },
    { HW_ANSWER_MISSED, USBD_STATUS_XACT_ERROR }, { HW_ANSWER_BUFFER, USBD_STATUS_DATA_BUFFER_ERROR }
};

/* An error ends the transfer with the bytes before it. The endpoint then waits for the reset of the pipe */
static VOID TestErrors(VOID)
{
    TEST_TRANSFER Test, Next;
    ULONG i, Type, Good;
    TEST_PIPE Pipe;

    StartController();
    for (Type = USBPORT_TRANSFER_TYPE_BULK; Type <= USBPORT_TRANSFER_TYPE_INTERRUPT; Type++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Errors) * 4; i++)
        {
            ULONG Answer = Errors[i / 4].Answer;

            Good = i % 4 == 0 ? 0 : i % 4 == 1 ? 1 : i % 4 == 2 ? 40 : 45;
            Open(&Pipe, Type, UsbHighSpeed, TRUE, 512, Type == USBPORT_TRANSFER_TYPE_INTERRUPT ? 1 : 0, 0);
            PrepareTransfer(&Test, TRUE, 0, 0, 0x8000);
            Pipe.Hw->Supply = 0x10000;
            Pipe.Hw->Answer = Answer;
            Pipe.Hw->AnswerAfter = Good;
            Pipe.Hw->AnswerCount = Answer == HW_ANSWER_ERROR ? 3 : 1;
            HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
            RunUntilDone(&Pipe, &Test);
            HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == Errors[i / 4].Status && Test.Length == Good * 512,
                           "answer %u after %u packets: %u times, %#x with %u bytes", Answer, Good, Test.Completions, Test.Status, Test.Length);
            HOST_CHECK(Packet->GetEndpointStatus(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_HALT);
            FreeTransfer(&Test);

            /* What is sent now waits */
            PrepareTransfer(&Next, TRUE, 0, 0, 1024);
            HOST_CHECK(SubmitLater(&Pipe, &Next) == MP_STATUS_SUCCESS);
            HwRun(40);
            Packet->PollEndpoint(Extension, Pipe.Endpoint);
            HOST_CHECK(!Next.Completions && Pipe.Hw->Packets == Good);

            /* The device begins again with DATA0 */
            Pipe.Hw->Toggle = 0;
            Pipe.Hw->Supply = 1024;
            Pipe.Hw->Sent = 0;
            Packet->SetEndpointDataToggle(Extension, Pipe.Endpoint, 0);
            Packet->SetEndpointStatus(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_RUN);
            HOST_CHECK(Packet->GetEndpointStatus(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_RUN);
            RunUntilDone(&Pipe, &Next);
            HOST_CHECK_MSG(Next.Completions == 1 && Next.Status == USBD_STATUS_SUCCESS && Next.Length == 1024 && DataIs(&Next, &Pipe, 0, 1024),
                           "after answer %u: %u times, %#x with %u bytes", Answer, Next.Completions, Next.Status, Next.Length);
            PipeIsClean(&Pipe, "after an error");
            FreeTransfer(&Next);
            SetState(&Pipe, USBPORT_ENDPOINT_REMOVE);
            Packet->CloseEndpoint(Extension, Pipe.Endpoint, FALSE);
            HwPipeCount--;
        }
    }
}

/* Two bad packets in a row are none for the driver */
static VOID TestRetries(VOID)
{
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    Pipe.Hw->Answer = HW_ANSWER_ERROR;
    Pipe.Hw->AnswerAfter = 1;
    Pipe.Hw->AnswerCount = 2;
    Transfer(&Pipe, 0, 2048, 2048, "two bad packets");
    HOST_CHECK(Packet->GetEndpointStatus(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_RUN);
}

/* A device can refuse a packet whose first try went wrong on the bus. That is its answer, and no error of the bus */
static VOID TestRefusedRetry(VOID)
{
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    PrepareTransfer(&Test, TRUE, 0, 0, 512);
    Pipe.Hw->Answer = HW_ANSWER_ERROR;
    Pipe.Hw->AnswerCount = 1;
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    HwRun(16);
    HOST_CHECK(!Pipe.Hw->AnswerCount && !Test.Completions);
    Pipe.Hw->Answer = HW_ANSWER_STALL;
    Pipe.Hw->AnswerCount = 1;
    RunUntilDone(&Pipe, &Test);
    HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == USBD_STATUS_STALL_PID, "%u times, %#x", Test.Completions, Test.Status);
    FreeTransfer(&Test);
}

/* The crash dump has no other way to end a transfer than to start the endpoint again. All others stay where they are */
static VOID TestDroppedDump(VOID)
{
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;
    ULONG i;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    for (i = 0; i < 4; i++)
    {
        const BOOLEAN IsDump = i & 1, IsHalted = i >= 2;

        if (IsHalted)
        {
            PrepareTransfer(&Test, TRUE, 0, 0, 512);
            Pipe.Hw->Answer = HW_ANSWER_STALL;
            Pipe.Hw->AnswerAfter = Pipe.Hw->Packets;
            Pipe.Hw->AnswerCount = 1;
            HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
            RunUntilDone(&Pipe, &Test);
            FreeTransfer(&Test);
        }
        PrepareTransfer(&Test, TRUE, 0, 0, 1024);
        if (IsDump)
            Test.Parameters.TransferFlags |= USBPORT_TRANSFER_FLAG_DUMP;
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        HwRun(16);
        HOST_CHECK(!Test.Completions);
        Packet->SetEndpointDataToggle(Extension, Pipe.Endpoint, 0);
        Packet->SetEndpointStatus(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_RUN);
        Pipe.Hw->Toggle = 0;
        HOST_CHECK_MSG(Test.Completions == (IsDump ? 1 : 0) && (!IsDump || (Test.Status == USBD_STATUS_CANCELED && !Test.Length)),
                       "round %u: %u times, %#x with %u bytes", i, Test.Completions, Test.Status, Test.Length);
        Pipe.Hw->Sent = 0;
        if (!IsDump)
        {
            Pipe.Hw->Supply = 1024;
            RunUntilDone(&Pipe, &Test);
            HOST_CHECK(Test.Completions == 1 && Test.Length == 1024 && DataIs(&Test, &Pipe, 0, 1024));
        }
        FreeTransfer(&Test);
        Pipe.Hw->Sent = 0;
        Transfer(&Pipe, 0, 3000, 3000, "after a restart");
    }
}

/* The next request ends the error of a control endpoint, whatever stage it was in */
static VOID TestControlErrors(VOID)
{
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;
    ULONG i, Stage;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, TRUE, 64, 0, 0);
    for (i = 0; i < RTL_NUMBER_OF(Errors); i++)
    {
        for (Stage = 0; Stage < 4; Stage++)
        {
            PrepareTransfer(&Test, TRUE, 0, 0, 128);
            Test.Parameters.SetupPacket.bmRequestType.B = 0x80;
            Test.Parameters.SetupPacket.wLength = 128;
            Pipe.Hw->Supply = 128;
            Pipe.Hw->Answer = Errors[i].Answer;
            Pipe.Hw->AnswerAfter = Pipe.Hw->Packets + Stage;
            Pipe.Hw->AnswerCount = Errors[i].Answer == HW_ANSWER_ERROR ? 3 : 1;
            HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
            RunUntilDone(&Pipe, &Test);
            HOST_CHECK_MSG(Test.Completions == 1 && Test.Status == Errors[i].Status && Test.Length == (Stage ? (Stage - 1) * 64 : 0),
                           "answer %u in stage %u: %u times, %#x with %u bytes", Errors[i].Answer, Stage, Test.Completions, Test.Status, Test.Length);
            FreeTransfer(&Test);
            HOST_CHECK(Packet->GetEndpointStatus(Extension, Pipe.Endpoint) == USBPORT_ENDPOINT_RUN);
            Control(&Pipe, TRUE, 0, 200, 200);
            Control(&Pipe, FALSE, 0, 200, 200);
        }
    }
}

/* What the device has sent before the abort counts, and the next transfer goes on with the right toggle */
static VOID TestAbort(VOID)
{
    static const ULONG Parts[] = { 0, 512, 1024, 0x4E00, 0x5000, 0x5200, 0x6E00, 0xA000 - 512 };
    ULONG Type, i, Offset, Length;
    TEST_TRANSFER Test;
    TEST_PIPE Pipe;

    StartController();
    for (Type = USBPORT_TRANSFER_TYPE_BULK; Type <= USBPORT_TRANSFER_TYPE_INTERRUPT; Type++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Parts) * 4; i++)
        {
            Offset = i & 1 ? 0x234 : 0;
            if (i % (RTL_NUMBER_OF(Parts) * 2) == 0)
                Open(&Pipe, Type, UsbHighSpeed, TRUE, 512, Type == USBPORT_TRANSFER_TYPE_INTERRUPT ? 1 : 0, 0);
            PrepareTransfer(&Test, TRUE, 0, Offset, Type == USBPORT_TRANSFER_TYPE_INTERRUPT ? 0x1000 : 0xA000);
            Length = min(Parts[i / 4], Test.Parameters.TransferBufferLength - 512);
            Pipe.Hw->Sent = 0;
            Pipe.Hw->Supply = Length;
            HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
            HwRun(100);
            if (i & 2)
                Packet->PollEndpoint(Extension, Pipe.Endpoint);
            HOST_CHECK(!Pipe.Hw->Supply && !Test.Completions);
            SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
            Test.Length = Abort(&Pipe, &Test);
            HOST_CHECK_MSG(Test.Length == Length, "aborted after %u bytes: %u are reported", Length, Test.Length);
            HOST_CHECK(DataIs(&Test, &Pipe, 0, Length));
            FreeTransfer(&Test);
            SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);
            Pipe.Hw->Sent = 0;
            Transfer(&Pipe, Offset, 1536, 1500, "after an abort");
            if (HostCheckFailures > 20)
                return;
        }
    }

    /* It has failed, and nobody has looked before it is aborted: the next one waits for the reset as well */
    PrepareTransfer(&Test, TRUE, 0, 0, 0x1000);
    Pipe.Hw->Supply = 0x1000;
    Pipe.Hw->Answer = HW_ANSWER_STALL;
    Pipe.Hw->AnswerAfter = Pipe.Hw->Packets + 2;
    Pipe.Hw->AnswerCount = 1;
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    HwRun(100);
    HOST_CHECK(!Pipe.Hw->AnswerCount);
    SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
    Length = Abort(&Pipe, &Test);
    HOST_CHECK_MSG(Length == 1024, "a failed transfer is aborted with %u bytes", Length);
    FreeTransfer(&Test);
    SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);
    PrepareTransfer(&Test, TRUE, 0, 0, 1024);
    i = Pipe.Hw->Packets;
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    HwRun(100);
    Packet->PollEndpoint(Extension, Pipe.Endpoint);
    HOST_CHECK_MSG(!Test.Completions && Pipe.Hw->Packets == i, "%u packets before the pipe is reset", Pipe.Hw->Packets - i);
    Pipe.Hw->Toggle = Pipe.Hw->Sent = 0;
    Pipe.Hw->Supply = 1024;
    Packet->SetEndpointDataToggle(Extension, Pipe.Endpoint, 0);
    Packet->SetEndpointStatus(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_RUN);
    RunUntilDone(&Pipe, &Test);
    HOST_CHECK(Test.Completions == 1 && Test.Status == USBD_STATUS_SUCCESS && Test.Length == 1024 && DataIs(&Test, &Pipe, 0, 1024));
    FreeTransfer(&Test);

    /* The controller has not come to these, but it has been at the memory of their descriptors before */
    PrepareTransfer(&Test, TRUE, 0, 0, 0x1000);
    HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
    HwRun(100);
    for (i = 0; i < 40; i++)
    {
        Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_PAUSED);
        Length = Abort(&Pipe, &Test);
        HOST_CHECK_MSG(!Length, "abort %u: %u bytes of a transfer that has not begun", i, Length);
        FreeTransfer(&Test);
        Packet->SetEndpointState(Extension, Pipe.Endpoint, USBPORT_ENDPOINT_ACTIVE);
        PrepareTransfer(&Test, TRUE, 0, 0, 0x1000);
        HOST_CHECK(Submit(&Pipe, &Test) == MP_STATUS_SUCCESS);
    }
}

/* Any of the transfers in a queue can be taken out */
static VOID TestAbortQueue(VOID)
{
    TEST_TRANSFER Tests[4];
    ULONG i, Mask, Round, Received, Sent;
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_BULK, UsbHighSpeed, TRUE, 512, 0, 0);
    for (Round = 0; Round < 48; Round++)
    {
        Mask = Round % 16;
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        {
            PrepareTransfer(&Tests[i], TRUE, i * 0x10000, 0x100 * i, 0x5800);
            HOST_CHECK(SubmitLater(&Pipe, &Tests[i]) == MP_STATUS_SUCCESS);
        }
        Pipe.Hw->Sent = 0;
        Pipe.Hw->Supply = Round / 16 * 0x2A00;
        HwRun(40);
        SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        {
            /* In both orders */
            ULONG n = Round & 1 ? RTL_NUMBER_OF(Tests) - 1 - i : i;

            if (Mask & (1 << n))
            {
                Received = Abort(&Pipe, &Tests[n]);
                HOST_CHECK_MSG(Received == (n ? 0 : Round / 16 * 0x2A00), "round %u: transfer %u has %u bytes", Round, n, Received);
            }
        }
        SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        {
            if (Mask & (1 << i))
                continue;
            Sent = i ? 0 : Round / 16 * 0x2A00;
            Pipe.Hw->Sent = Sent;
            Pipe.Hw->Supply = 0x5800 - Sent - (Round & 2 ? 100 : 0);
            RunUntilDone(&Pipe, &Tests[i]);
            HOST_CHECK_MSG(Tests[i].Completions == 1 && Tests[i].Status == USBD_STATUS_SUCCESS && Tests[i].Length == 0x5800 - (Round & 2 ? 100 : 0),
                           "round %u: transfer %u ends %u times with %#x and %u bytes", Round, i, Tests[i].Completions, Tests[i].Status, Tests[i].Length);
            HOST_CHECK(DataIs(&Tests[i], &Pipe, 0, Tests[i].Length));
        }
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        {
            HOST_CHECK(Tests[i].Completions == !(Mask & (1 << i)));
            FreeTransfer(&Tests[i]);
        }
        PipeIsClean(&Pipe, "queue with aborts");
        if (HostCheckFailures)
            return;
    }
}

/* A request that is aborted in one of its stages leaves nothing for the next one, also when it has just failed */
static VOID TestAbortControl(VOID)
{
    TEST_TRANSFER Test;
    ULONG Stage, Length;
    TEST_PIPE Pipe;

    StartController();
    Open(&Pipe, USBPORT_TRANSFER_TYPE_CONTROL, UsbHighSpeed, TRUE, 64, 0, 0);
    for (Stage = 0; Stage < 12; Stage++)
    {
        PrepareTransfer(&Test, TRUE, 0, 0, 128);
        Test.Parameters.SetupPacket.bmRequestType.B = 0x80;
        Test.Parameters.SetupPacket.wLength = 128;
        Pipe.Hw->Supply = 128;
        Pipe.Hw->Answer = Stage < 8 ? HW_ANSWER_NAK : HW_ANSWER_STALL;
        Pipe.Hw->AnswerAfter = Pipe.Hw->Packets + Stage % 4;
        Pipe.Hw->AnswerCount = Stage < 8 ? MAXULONG : 1;
        HOST_CHECK(SubmitLater(&Pipe, &Test) == MP_STATUS_SUCCESS);
        HwRun(20);
        if (Stage & 4)
            Packet->PollEndpoint(Extension, Pipe.Endpoint);
        SetState(&Pipe, USBPORT_ENDPOINT_PAUSED);
        Length = Abort(&Pipe, &Test);
        HOST_CHECK_MSG(Length == (Stage % 4 ? (Stage % 4 - 1) * 64 : 0), "aborted in stage %u: %u bytes", Stage, Length);
        FreeTransfer(&Test);
        Pipe.Hw->AnswerCount = 0;
        SetState(&Pipe, USBPORT_ENDPOINT_ACTIVE);
        Control(&Pipe, TRUE, 0, 100, 100);
        Control(&Pipe, FALSE, 0, 100, 100);
    }
}

static VOID (*const Cases[])(VOID) =
{
    TestBulk, TestLargest, TestShort, TestEmpty, TestInterrupt, TestControl, TestPieces, TestQueue, TestRoom, TestErrors, TestRetries, TestControlErrors,
    TestAbort, TestAbortQueue, TestAbortControl, TestControlQueue, TestRefusedRetry, TestDroppedDump
};
static const PCSTR Names[] =
{
    "bulk", "largest", "short", "empty", "interrupt", "control", "pieces", "queue", "room", "errors", "retries", "control errors", "abort", "abort in a queue",
    "abort of a request", "queue of requests", "refused retry", "dropped dump"
};

int main(int argc, char **argv)
{
    return RunCases(Cases, Names, RTL_NUMBER_OF(Cases), argc, argv);
}
