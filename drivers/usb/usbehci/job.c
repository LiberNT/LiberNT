/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfers
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* Where the bytes of a transfer are. It is read from its begin to its end */
typedef struct _PIECES
{
    PUSBPORT_SCATTER_GATHER_LIST List;
    ULONG Element;
    ULONG Start;
} PIECES, *PPIECES;

static PEHCI_JOB JobOf(PLIST_ENTRY Link)
{
    return CONTAINING_RECORD(Link, EHCI_JOB, Link);
}

static BOOLEAN HasStages(PEHCI_PIPE Pipe)
{
    return Pipe->Type == USBPORT_TRANSFER_TYPE_CONTROL;
}

static ULONG SlotAddress(PEHCI_PIPE Pipe, ULONG Slot)
{
    return Pipe->Address - (Pipe->SlotCount - Slot) * sizeof(EHCI_QTD);
}

static ULONG SlotOfJob(PEHCI_PIPE Pipe, PEHCI_JOB Job, ULONG Place)
{
    return (Job->First + Place) % Pipe->SlotCount;
}

/* A controller can look at every page of a slot, whatever its length is */
static VOID ClearSlot(PEHCI_PIPE Pipe, ULONG Slot)
{
    PEHCI_QTD Descriptor = &Pipe->Slots[Slot];
    ULONG i;

    Descriptor->Work.Token = 0;
    for (i = 0; i < QTD_PAGES; i++)
    {
        Descriptor->Work.Page[i] = Pipe->Address;
        Descriptor->Work.PageHigh[i] = 0;
    }
    Descriptor->End = 0;
}

/* The queue goes on at a slot, with the toggle that it has */
static VOID GoTo(PEHCI_PIPE Pipe, ULONG Slot, BOOLEAN IsHalted)
{
    volatile EHCI_WORK *Work = &Pipe->Head->Work;
    const ULONG Toggle = Work->Token & QTD_TOGGLE;

    Work->Next = SlotAddress(Pipe, Slot);
    Work->Alternate = LINK_END;
    KeMemoryBarrier();
    Work->Token = Toggle | (IsHalted ? QTD_HALTED : 0);
}

VOID EhciMakeSlots(PEHCI_PIPE Pipe)
{
    ULONG i;

    for (i = 0; i < Pipe->SlotCount; i++)
        ClearSlot(Pipe, i);
    GoTo(Pipe, Pipe->Fill, FALSE);
}

/* Where it goes on behind one place of a job. EHCI 4.10.2: the alternate link is for a packet that is shorter than it could be. A request
   then goes on with its status stage */
static VOID WriteLinks(PEHCI_PIPE Pipe, PEHCI_JOB Job, ULONG Place, volatile EHCI_WORK *Work)
{
    const ULONG Last = Job->Count - 1;

    Work->Alternate = SlotAddress(Pipe, HasStages(Pipe) && Place != Last ? SlotOfJob(Pipe, Job, Last) : Job->Exit);
    Work->Next = SlotAddress(Pipe, Place == Last ? Job->Exit : SlotOfJob(Pipe, Job, Place + 1));
}

static VOID SetExit(PEHCI_PIPE Pipe, PEHCI_JOB Job, ULONG Exit)
{
    ULONG i;

    Job->Exit = Exit;
    for (i = 0; i < Job->Count; i++)
        WriteLinks(Pipe, Job, i, &Pipe->Slots[SlotOfJob(Pipe, Job, i)].Work);
}

/* FALSE when the list does not have these bytes in one piece that the controller can reach */
static BOOLEAN FindPiece(PPIECES Pieces, ULONG Position, ULONG Length, PULONG Address)
{
    const USBPORT_SCATTER_GATHER_ELEMENT *Element;
    ULONGLONG Begin;

    for (;; Pieces->Element++, Pieces->Start += Element->SgTransferLength)
    {
        if (Pieces->Element >= Pieces->List->SgElementCount)
            return FALSE;
        Element = &Pieces->List->SgElement[Pieces->Element];
        if (Position - Pieces->Start < Element->SgTransferLength)
            break;
    }

    Position -= Pieces->Start;
    Begin = (ULONGLONG)Element->SgPhysicalAddress.QuadPart + Position;
    if (Length > Element->SgTransferLength - Position || Begin + Length - 1 > MAXULONG)
        return FALSE;
    *Address = (ULONG)Begin;
    return TRUE;
}

/* How many bytes the slot takes, 0 when it cannot. Behind an even number of packets the next slot begins with the same toggle */
static ULONG FillSlot(PEHCI_PIPE Pipe, PEHCI_QTD Descriptor, PPIECES Pieces, ULONG Position, ULONG Left)
{
    ULONG Address, Length, Page, Done, Part;

    if (!FindPiece(Pieces, Position, 1, &Address))
        return 0;
    Part = EHCI_PAGE - Address % EHCI_PAGE;
    Length = (QTD_PAGES - 1) * EHCI_PAGE + Part;
    Length = Left > Length ? Length - Length % (2 * Pipe->PacketSize) : Left;

    for (Page = Done = 0; Done < Length; Page++, Done += Part, Part = EHCI_PAGE)
    {
        Part = min(Part, Length - Done);
        if (!FindPiece(Pieces, Position + Done, Part, &Address) || (Page && Address % EHCI_PAGE))
            return 0;
        Descriptor->Work.Page[Page] = Address;
    }
    return Length;
}

/* One slot always stays behind the last transfer, the controller waits there for the next one */
static ULONG CountFreeSlots(PEHCI_PIPE Pipe)
{
    if (IsListEmpty(&Pipe->Jobs))
        return Pipe->SlotCount - 1;
    return (JobOf(Pipe->Jobs.Flink)->First + Pipe->SlotCount - Pipe->Fill) % Pipe->SlotCount - 1;
}

/* The first slot is the one where the controller waits, so it is started as the last */
static PEHCI_QTD AddSlot(PEHCI_PIPE Pipe, PEHCI_JOB Job, ULONG Token)
{
    const ULONG Slot = SlotOfJob(Pipe, Job, Job->Count);

    ClearSlot(Pipe, Slot);
    Pipe->Slots[Slot].Work.Token = Token | QTD_CERR | (Job->Count ? QTD_ACTIVE : 0);
    Job->Count++;
    return &Pipe->Slots[Slot];
}

MPSTATUS NTAPI EhciSubmitTransfer(PVOID Extension, PVOID Endpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID Transfer, PUSBPORT_SCATTER_GATHER_LIST List)
{
    PEHCI_PIPE Pipe = Endpoint;
    PEHCI_JOB Job = Transfer;
    const ULONG Total = Parameters->TransferBufferLength, Free = CountFreeSlots(Pipe);
    const MPSTATUS NoRoom = IsListEmpty(&Pipe->Jobs) ? MP_STATUS_FAILURE : MP_STATUS_BUSY;
    const BOOLEAN IsIn = HasStages(Pipe) ? (Parameters->TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0 : Pipe->IsIn;
    PIECES Pieces = { List, 0, 0 };
    ULONG Position = 0, Length, Exit;
    PEHCI_QTD Descriptor;

    *Job = (EHCI_JOB){ .Ticket = Parameters, .First = Pipe->Fill };

    if (HasStages(Pipe))
    {
        if (Free < 2)
            return NoRoom;
        Pipe->Setups[Job->First] = Parameters->SetupPacket;
        Descriptor = AddSlot(Pipe, Job, QTD_SETUP | QTD_BYTES(sizeof(Parameters->SetupPacket)));
        Descriptor->Work.Page[0] = Pipe->Address + sizeof(EHCI_QH) + Job->First * sizeof(Parameters->SetupPacket);
    }
    else if (!Total)
    {
        if (!Free)
            return NoRoom;
        AddSlot(Pipe, Job, (IsIn ? QTD_IN : QTD_OUT) | QTD_IOC);
    }

    for (; Position < Total; Position += Length)
    {
        /* The status stage needs one as well */
        if (Job->Count + (HasStages(Pipe) ? 1 : 0) >= Free)
            return NoRoom;
        Descriptor = AddSlot(Pipe, Job, (IsIn ? QTD_IN : QTD_OUT) | (HasStages(Pipe) ? QTD_TOGGLE : 0));
        Length = FillSlot(Pipe, Descriptor, &Pieces, Position, Total - Position);
        if (!Length)
            return MP_STATUS_FAILURE;
        Descriptor->End = Position + Length;
        Descriptor->Work.Token |= QTD_BYTES(Length) | (!HasStages(Pipe) && Position + Length == Total ? QTD_IOC : 0);
    }
    if (HasStages(Pipe))
        AddSlot(Pipe, Job, (IsIn && Total ? QTD_OUT : QTD_IN) | QTD_TOGGLE | QTD_IOC);

    Exit = SlotOfJob(Pipe, Job, Job->Count);
    ClearSlot(Pipe, Exit);
    SetExit(Pipe, Job, Exit);
    Pipe->Fill = Exit;
    InsertTailList(&Pipe->Jobs, &Job->Link);
    KeMemoryBarrier();
    Pipe->Slots[Job->First].Work.Token |= QTD_ACTIVE;
    KeMemoryBarrier();

    if (Pipe->Type != USBPORT_TRANSFER_TYPE_INTERRUPT && Pipe->Place == EhciScheduled)
        EhciUseSchedule(Extension, USBCMD_ASE);
    return MP_STATUS_SUCCESS;
}

/* EHCI 4.15.1.1: a halt without another reason is the answer of the device */
static USBD_STATUS StatusOfHalt(ULONG Token)
{
    if (Token & QTD_BABBLE)
        return USBD_STATUS_BABBLE_DETECTED;
    if ((Token & QTD_MISSED) || !(Token & QTD_CERR))
        return USBD_STATUS_XACT_ERROR;
    if (Token & QTD_BUFFER_ERROR)
        return USBD_STATUS_DATA_BUFFER_ERROR;
    return USBD_STATUS_STALL_PID;
}

/* Goes over the slots that the controller has finished since the last look */
static VOID Look(PEHCI_PIPE Pipe, PEHCI_JOB Job)
{
    while (!Job->IsOver)
    {
        PEHCI_QTD Descriptor = &Pipe->Slots[SlotOfJob(Pipe, Job, Job->Done)];
        const ULONG Token = Descriptor->Work.Token, Left = QTD_BYTES_LEFT(Token);

        if (Token & QTD_ACTIVE)
            return;
        KeMemoryBarrier();
        if (Descriptor->End)
            Job->Transferred = Descriptor->End - Left;

        if (Token & QTD_HALTED)
        {
            Job->Status = StatusOfHalt(Token);
            Job->IsOver = TRUE;
            GoTo(Pipe, Job->Exit, !HasStages(Pipe));
        }
        else if (Job->Done == Job->Count - 1 || (Left && !HasStages(Pipe)))
        {
            Job->IsOver = TRUE;
        }
        else
        {
            Job->Done = Left ? Job->Count - 1 : Job->Done + 1;
        }
    }
}

/* The one that the controller works on, or comes to next. Those before it are over */
PEHCI_JOB EhciFindCurrentJob(PEHCI_PIPE Pipe)
{
    PLIST_ENTRY Link;

    for (Link = Pipe->Jobs.Flink; Link != &Pipe->Jobs; Link = Link->Flink)
    {
        Look(Pipe, JobOf(Link));
        if (!JobOf(Link)->IsOver)
            return JobOf(Link);
    }
    return NULL;
}

/* The slot of the job that the controller has begun with and not finished, or NULL */
static PEHCI_QTD FindBegunSlot(PEHCI_PIPE Pipe, PEHCI_JOB Job)
{
    const ULONG Slot = SlotOfJob(Pipe, Job, Job->Done);

    if (!(Pipe->Head->Work.Token & QTD_ACTIVE) || Pipe->Head->Current != SlotAddress(Pipe, Slot))
        return NULL;
    return &Pipe->Slots[Slot];
}

/* The pipe is out of its schedule */
VOID NTAPI EhciAbortTransfer(PVOID Extension, PVOID Endpoint, PVOID Transfer, PULONG Length)
{
    PEHCI_PIPE Pipe = Endpoint;
    PEHCI_JOB Job = Transfer, Current = EhciFindCurrentJob(Pipe), Before;
    volatile EHCI_WORK *Work = &Pipe->Head->Work;
    PEHCI_QTD Begun = Current ? FindBegunSlot(Pipe, Current) : NULL;

    UNREFERENCED_PARAMETER(Extension);

    if (Job == Current)
    {
        if (Begun && Begun->End)
            Job->Transferred = Begun->End - QTD_BYTES_LEFT(Work->Token);
        GoTo(Pipe, Job->Exit, (Work->Token & QTD_HALTED) != 0);
    }
    else if (!Job->IsOver)
    {
        Before = JobOf(Job->Link.Blink);
        SetExit(Pipe, Before, Job->Exit);
        if (Begun && Before == Current)
            WriteLinks(Pipe, Before, Before->Done, Work);
    }
    RemoveEntryList(&Job->Link);
    *Length = Job->Transferred;
}

VOID NTAPI EhciPollEndpoint(PVOID Extension, PVOID Endpoint)
{
    PEHCI_HOST Host = Extension;
    PEHCI_PIPE Pipe = Endpoint;

    while (!IsListEmpty(&Pipe->Jobs))
    {
        PEHCI_JOB Job = JobOf(Pipe->Jobs.Flink);

        Look(Pipe, Job);
        if (!Job->IsOver)
            break;
        RemoveEntryList(&Job->Link);
        Host->LastUse = KeQueryInterruptTime();
        EhciPacket.UsbPortCompleteTransfer(Host, Pipe, Job->Ticket, Job->Status, Job->Transferred);
    }
    if (Host->IsRunning && EhciIsServiceDue(Host))
        EhciServeSchedules(Host);
}
