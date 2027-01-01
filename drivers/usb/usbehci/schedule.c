/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The periodic and the asynchronous schedule
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

#define NDEBUG
#include <debug.h>

/* 100 ms of interrupt time */
#define EHCI_RECLAIM_TIMEOUT 1000000

/* The level of the tree that is at the frame list has 2^5 heads */
#define EHCI_PERIODIC_LEVEL 5

static
ULONG
EHCI_LinkTo(
    _In_opt_ PEHCI_QH QH)
{
    return QH ? (QH->PhysicalAddress | EHCI_LINK_QUEUE) : EHCI_LINK_TERMINATE;
}

/* The controller never finds work in a head */
static
VOID
EHCI_InitializeHead(
    _Out_ PEHCI_QH Head,
    _In_ ULONG PhysicalAddress)
{
    Head->PhysicalAddress = PhysicalAddress;
    Head->Hw.Endpoint = EHCI_QH_HIGH_SPEED;
    Head->Hw.Capabilities = EHCI_QH_ONE_TRANSACTION;
    Head->Hw.Overlay.NextTD = EHCI_LINK_TERMINATE;
    Head->Hw.Overlay.AlternateNextTD = EHCI_LINK_TERMINATE;
    Head->Hw.Overlay.Token = EHCI_TOKEN_HALTED;
}

VOID
EHCI_InitializeSchedule(
    _Inout_ PEHCI_EXTENSION Extension)
{
    PEHCI_HC_RESOURCES Resources = Extension->Resources;
    PEHCI_QH Head = &Resources->AsyncHead;
    ULONG Leaf;
    ULONG i;

    RtlZeroMemory(Resources, sizeof(*Resources));

    EHCI_InitializeHead(Head, Extension->ResourcesPA + FIELD_OFFSET(EHCI_HC_RESOURCES, AsyncHead));
    Head->Hw.Endpoint |= EHCI_QH_LIST_HEAD;
    Head->Hw.HorizontalLink = EHCI_LinkTo(Head);

    for (i = 0; i < EHCI_PERIODIC_HEADS; i++)
    {
        Head = &Resources->PeriodicHeads[i];
        EHCI_InitializeHead(Head, Extension->ResourcesPA + (ULONG)((PUCHAR)Head - (PUCHAR)Resources));
        Head->Hw.Capabilities |= EHCI_QH_START_MASK(1);
        Head->Next = i ? &Resources->PeriodicHeads[(i - 1) / 2] : NULL;
        Head->Hw.HorizontalLink = EHCI_LinkTo(Head->Next);
    }

    /* With the bits of the frame number in reverse, the heads of every level come at even distances */
    for (i = 0; i < EHCI_FRAME_LIST_LENGTH; i++)
    {
        Leaf = EHCI_ReverseBits(i, EHCI_PERIODIC_LEVEL);
        Resources->FrameList[i] = EHCI_LinkTo(&Resources->PeriodicHeads[EHCI_PERIODIC_LEAVES - 1 + Leaf]);
    }
}

/* The controller must be halted */
VOID
EHCI_WriteScheduleRegisters(
    _In_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;

    /* All structures are below 4 GB */
    WRITE_REGISTER_ULONG(&Registers->SegmentSelector, 0);
    WRITE_REGISTER_ULONG(&Registers->PeriodicListBase,
                         Extension->ResourcesPA + FIELD_OFFSET(EHCI_HC_RESOURCES, FrameList));
    WRITE_REGISTER_ULONG(&Registers->AsyncListBase, Extension->Resources->AsyncHead.PhysicalAddress);
}

/* A schedule that stands holds no queue head */
static
VOID
EHCI_EndReclaim(
    _Inout_ PEHCI_EXTENSION Extension)
{
    Extension->ReclaimDone = Extension->ReclaimRequested;
    Extension->ReclaimState = EhciReclaimIdle;
}

static
VOID
EHCI_EmptyList(
    _Inout_ PEHCI_QH Head)
{
    /* The heads have no endpoint */
    while (Head->Next && Head->Next->Endpoint)
    {
        Head->Next->Endpoint->IsInSchedule = FALSE;
        Head->Next = Head->Next->Next;
    }
}

/* The memory and the registers go back to the port driver, which can still visit the endpoints */
VOID
EHCI_EmptySchedule(
    _Inout_ PEHCI_EXTENSION Extension)
{
    ULONG i;

    if (!Extension->Resources)
        return;

    EHCI_EmptyList(&Extension->Resources->AsyncHead);
    for (i = 0; i < EHCI_PERIODIC_HEADS; i++)
        EHCI_EmptyList(&Extension->Resources->PeriodicHeads[i]);

    Extension->Resources = NULL;
    Extension->IsScheduleLate = FALSE;
    EHCI_EndReclaim(Extension);
}

/* EHCI 4.8: an enable bit changes only while the status bit agrees with it. What has to wait is tried again later */
VOID
EHCI_UpdateSchedules(
    _Inout_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Changeable = 0;
    ULONG Different;
    ULONG Command;
    ULONG Status;

    Extension->IsScheduleLate = FALSE;

    Command = READ_REGISTER_ULONG(&Registers->Command);
    if (!(Command & EHCI_CMD_RUN))
        return;

    Different = (Command ^ Extension->WantedSchedules) & (EHCI_CMD_ASYNC_ENABLE | EHCI_CMD_PERIODIC_ENABLE);

    /* EHCI_ContinueReclaim has stopped the schedule and starts it again, or it needs the schedule for its doorbell */
    if (Extension->ReclaimState != EhciReclaimIdle)
        Different &= ~EHCI_CMD_ASYNC_ENABLE;
    if (!Different)
        return;

    Status = READ_REGISTER_ULONG(&Registers->Status);
    if (!(Command & EHCI_CMD_ASYNC_ENABLE) == !(Status & EHCI_STS_ASYNC))
        Changeable |= EHCI_CMD_ASYNC_ENABLE;
    if (!(Command & EHCI_CMD_PERIODIC_ENABLE) == !(Status & EHCI_STS_PERIODIC))
        Changeable |= EHCI_CMD_PERIODIC_ENABLE;

    if (Different & Changeable)
        WRITE_REGISTER_ULONG(&Registers->Command, Command ^ (Different & Changeable));
    if (Different & ~Changeable)
    {
        Extension->IsScheduleLate = TRUE;
        EHCI_RequestSoftInterrupt(Extension);
    }
}

VOID
EHCI_InsertEndpoint(
    _Inout_ PEHCI_EXTENSION Extension,
    _Inout_ PEHCI_ENDPOINT Endpoint)
{
    BOOLEAN IsPeriodic = EHCI_IsPeriodicEndpoint(Endpoint);
    PEHCI_QH Head = IsPeriodic ? Endpoint->PeriodicHead : &Extension->Resources->AsyncHead;
    PEHCI_QH QH = Endpoint->QH;

    ASSERT(!Endpoint->IsInSchedule);

    /* The port driver can visit an endpoint after it has stopped the controller, which takes the schedule away */
    if (!Extension->IsStarted)
        return;

    QH->Next = Head->Next;
    QH->Previous = Head;
    QH->Hw.HorizontalLink = Head->Hw.HorizontalLink;

    /* The next one can be the head of another level, which many lead to: the Previous of a head is not used */
    if (QH->Next)
        QH->Next->Previous = QH;
    Head->Next = QH;

    KeMemoryBarrier();
    Head->Hw.HorizontalLink = EHCI_LinkTo(QH);

    Endpoint->IsInSchedule = TRUE;
    if (IsPeriodic)
    {
        Extension->PeriodicEndpoints++;
        Extension->WantedSchedules |= EHCI_CMD_PERIODIC_ENABLE;
    }
    else
    {
        Extension->AsyncEndpoints++;
        Extension->WantedSchedules |= EHCI_CMD_ASYNC_ENABLE;
    }

    EHCI_UpdateSchedules(Extension);
}

/* The controller can still work on the queue: until the next frame, or until EHCI_IsReclaimed */
VOID
EHCI_RemoveEndpoint(
    _Inout_ PEHCI_EXTENSION Extension,
    _Inout_ PEHCI_ENDPOINT Endpoint)
{
    PEHCI_QH QH = Endpoint->QH;

    if (!Endpoint->IsInSchedule)
        return;

    QH->Previous->Next = QH->Next;
    QH->Previous->Hw.HorizontalLink = QH->Hw.HorizontalLink;
    if (QH->Next)
        QH->Next->Previous = QH->Previous;
    KeMemoryBarrier();

    Endpoint->IsInSchedule = FALSE;
    if (EHCI_IsPeriodicEndpoint(Endpoint))
    {
        if (!--Extension->PeriodicEndpoints && Extension->StopsIdleSchedule)
            Extension->WantedSchedules &= ~EHCI_CMD_PERIODIC_ENABLE;
    }
    else
    {
        if (!--Extension->AsyncEndpoints && Extension->StopsIdleSchedule)
            Extension->WantedSchedules &= ~EHCI_CMD_ASYNC_ENABLE;

        Endpoint->ReclaimTicket = ++Extension->ReclaimRequested;
    }

    EHCI_UpdateSchedules(Extension);
}

static
VOID
EHCI_SetReclaimState(
    _Inout_ PEHCI_EXTENSION Extension,
    _In_ EHCI_RECLAIM_STATE State)
{
    Extension->ReclaimState = State;
    Extension->ReclaimDeadline = KeQueryInterruptTime() + EHCI_RECLAIM_TIMEOUT;
}

/*
 * EHCI 4.8.2: the controller answers the doorbell once it holds no queue head that was out of the ring before.
 * One that does not answer in time gets its asynchronous schedule stopped, which has the same effect.
 */
VOID
EHCI_ContinueReclaim(
    _Inout_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    BOOLEAN IsLate;
    ULONG Command;
    ULONG Status;

    if (Extension->ReclaimDone == Extension->ReclaimRequested)
        return;

    Command = READ_REGISTER_ULONG(&Registers->Command);
    Status = READ_REGISTER_ULONG(&Registers->Status);

    /* A controller that is gone reads as ones */
    if (Status & EHCI_STS_HALTED)
    {
        EHCI_EndReclaim(Extension);
        return;
    }

    if (Extension->ReclaimState == EhciReclaimIdle)
        EHCI_SetReclaimState(Extension, EhciReclaimWaiting);

    if (!(Command & EHCI_CMD_ASYNC_ENABLE) && !(Status & EHCI_STS_ASYNC))
    {
        /* The register can still name a queue head that is out of the ring */
        EHCI_EndReclaim(Extension);
        WRITE_REGISTER_ULONG(&Registers->AsyncListBase, Extension->Resources->AsyncHead.PhysicalAddress);
        EHCI_UpdateSchedules(Extension);
        return;
    }

    IsLate = KeQueryInterruptTime() >= Extension->ReclaimDeadline;

    if (Extension->ReclaimState == EhciReclaimDoorbell && !(Command & EHCI_CMD_DOORBELL))
    {
        Extension->ReclaimDone = Extension->ReclaimRung;
        if (Extension->ReclaimDone == Extension->ReclaimRequested)
        {
            Extension->ReclaimState = EhciReclaimIdle;
            EHCI_UpdateSchedules(Extension);
            return;
        }

        EHCI_SetReclaimState(Extension, EhciReclaimWaiting);
        IsLate = FALSE;
    }

    if (IsLate && Extension->ReclaimState != EhciReclaimStopping)
    {
        DPRINT1("USBEHCI %I64x: no answer to the doorbell, the asynchronous schedule is stopped\n",
                Extension->RegisterBase.QuadPart);
        EHCI_SetReclaimState(Extension, EhciReclaimStopping);
        if (Command & EHCI_CMD_ASYNC_ENABLE)
            WRITE_REGISTER_ULONG(&Registers->Command, Command & ~(EHCI_CMD_ASYNC_ENABLE | EHCI_CMD_DOORBELL));
    }
    else if ((Command & EHCI_CMD_ASYNC_ENABLE) && (Status & EHCI_STS_ASYNC) && !(Command & EHCI_CMD_DOORBELL))
    {
        Extension->ReclaimRung = Extension->ReclaimRequested;
        EHCI_SetReclaimState(Extension, EhciReclaimDoorbell);
        WRITE_REGISTER_ULONG(&Registers->Command, Command | EHCI_CMD_DOORBELL);
    }

    /* The interrupt of the doorbell can have come before, and the other steps have none */
    EHCI_RequestSoftInterrupt(Extension);
}

BOOLEAN
EHCI_IsReclaimed(
    _Inout_ PEHCI_EXTENSION Extension,
    _In_ PEHCI_ENDPOINT Endpoint)
{
    EHCI_ContinueReclaim(Extension);

    /* A controller that was started again counts from 0 */
    return Extension->ReclaimDone == Extension->ReclaimRequested ||
           (LONG)(Extension->ReclaimDone - Endpoint->ReclaimTicket) >= 0;
}
