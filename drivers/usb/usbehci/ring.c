/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The asynchronous ring, and when the two schedules are on
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* In milliseconds */
#define ANSWER_TIME 150
#define IDLE_TIME 10

/* In microframes, for a pipe that is closed while it is in use */
#define FORCED_ANSWER_TIME 8
#define FORCED_STOP_TIME 16

#define SCHEDULES (USBCMD_PSE | USBCMD_ASE)

static PEHCI_PIPE PipeOf(PLIST_ENTRY Link)
{
    return CONTAINING_RECORD(Link, EHCI_PIPE, Link);
}

/* EHCI 4.8: one queue head is marked as the first, and this one never has work */
VOID EhciMakeRing(PEHCI_HOST Host, PVOID Memory, ULONG Address)
{
    PEHCI_PIPE Ring = &Host->Ring;

    RtlZeroMemory(Memory, sizeof(EHCI_QH));
    Ring->Head = Memory;
    Ring->Address = Address;
    Ring->Head->Endpoint = QH_H | QH_HIGH_SPEED;
    Ring->Head->Schedule = QH_MULT(1);
    Ring->Head->Work.Next = LINK_END;
    Ring->Head->Work.Alternate = LINK_END;
    Ring->Head->Work.Token = QTD_HALTED;
    Ring->Head->Link = Address | LINK_QH;
    InitializeListHead(&Ring->Link);
    InitializeListHead(&Host->Waiting);
    InitializeListHead(&Host->Ringing);
}

static VOID TakeOut(PLIST_ENTRY Pipes)
{
    while (!IsListEmpty(Pipes))
        PipeOf(RemoveHeadList(Pipes))->Place = EhciOutside;
}

static VOID LetGo(PEHCI_HOST Host)
{
    TakeOut(&Host->Ringing);
    TakeOut(&Host->Waiting);
    Host->IsRingGivenUp = FALSE;
}

/* The controller stands for good, and its memory can be gone */
VOID EhciEmptyRing(PEHCI_HOST Host)
{
    LetGo(Host);
    TakeOut(&Host->Ring.Link);
}

static BOOLEAN IsAnyLeaving(PEHCI_HOST Host)
{
    return !IsListEmpty(&Host->Waiting) || !IsListEmpty(&Host->Ringing);
}

BOOLEAN EhciIsServiceDue(PEHCI_HOST Host)
{
    return IsAnyLeaving(Host) || (Host->Command & SCHEDULES) != Host->Needed;
}

VOID EhciEnterRing(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    PEHCI_PIPE Ring = &Host->Ring;

    if (Pipe->Place == EhciScheduled)
        return;
    if (Pipe->Place == EhciLeaving)
        RemoveEntryList(&Pipe->Link);

    Pipe->Head->Link = Ring->Address | LINK_QH;
    EhciSetLink(&PipeOf(Ring->Link.Blink)->Head->Link, Pipe->Address | LINK_QH);
    InsertTailList(&Ring->Link, &Pipe->Link);
    Pipe->Place = EhciScheduled;
}

VOID EhciLeaveRing(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (Pipe->Place != EhciScheduled)
        return;

    EhciSetLink(&PipeOf(Pipe->Link.Blink)->Head->Link, Pipe->Head->Link);
    RemoveEntryList(&Pipe->Link);
    InsertTailList(&Host->Waiting, &Pipe->Link);
    Pipe->LeavesSince = KeQueryInterruptTime();
    Pipe->Place = EhciLeaving;
    EhciServeSchedules(Host);
}

static VOID GiveRingUp(PEHCI_HOST Host)
{
    Host->IsRingGivenUp = TRUE;
    Host->Command &= ~USBCMD_ASE;
    EhciWrite(Host, USBCMD, Host->Command);
}

/* The time counts from the last moment at which the driver could ask */
static BOOLEAN IsAnswerLate(PEHCI_HOST Host)
{
    const PLIST_ENTRY Pipes = IsListEmpty(&Host->Ringing) ? &Host->Waiting : &Host->Ringing;

    return KeQueryInterruptTime() - PipeOf(Pipes->Flink)->LeavesSince > EHCI_MS(ANSWER_TIME);
}

static VOID RingForWaiting(PEHCI_HOST Host)
{
    const ULONGLONG Now = KeQueryInterruptTime();

    while (!IsListEmpty(&Host->Waiting))
    {
        PEHCI_PIPE Pipe = PipeOf(RemoveHeadList(&Host->Waiting));

        Pipe->LeavesSince = Now;
        InsertTailList(&Host->Ringing, &Pipe->Link);
    }
    EhciWrite(Host, USBCMD, Host->Command | USBCMD_IAAD);
}

/* EHCI 4.8.2: the controller takes the doorbell back when it holds none of the queue heads that had left before */
static VOID AskToLetGo(PEHCI_HOST Host, ULONG Status)
{
    const BOOLEAN IsAnswered = !(EhciRead(Host, USBCMD) & USBCMD_IAAD), CanAsk = (Host->Command & USBCMD_ASE) && (Status & USBSTS_ASS);

    if (IsAnswered)
        TakeOut(&Host->Ringing);
    if (!IsAnyLeaving(Host))
        return;
    if (IsAnswered && CanAsk)
        RingForWaiting(Host);
    else if (IsAnswerLate(Host))
        GiveRingUp(Host);
}

/* EHCI 4.8: a schedule is not switched again before its status has followed the last time */
static VOID Switch(PEHCI_HOST Host, ULONG Status, ULONG Schedule, ULONG Runs, ULONG Needed)
{
    const ULONG IsOn = Host->Command & Schedule;

    if (IsOn == (Needed & Schedule) || !IsOn != !(Status & Runs))
        return;

    /* The controller leaves its last position there, which need not be in the ring any more */
    if (Schedule == USBCMD_ASE && !IsOn)
        EhciWrite(Host, ASYNCLISTADDR, Host->Ring.Address);
    Host->Command ^= Schedule;
    EhciWrite(Host, USBCMD, Host->Command | (IsListEmpty(&Host->Ringing) || Host->IsRingGivenUp ? 0 : USBCMD_IAAD));
}

VOID EhciServeSchedules(PEHCI_HOST Host)
{
    ULONG Status, Needed = Host->Needed;

    if (!Host->IsRunning)
        return;
    if (Host->IsAsleep)
    {
        LetGo(Host);
        return;
    }
    Status = EhciRead(Host, USBSTS);
    if (Status == MAXULONG || (Status & USBSTS_HCHALTED))
    {
        LetGo(Host);
        return;
    }

    if (!(Host->Command & USBCMD_ASE) && !(Status & USBSTS_ASS))
        LetGo(Host);
    else if (!Host->IsRingGivenUp && IsAnyLeaving(Host))
        AskToLetGo(Host, Status);

    /* A ring that somebody waits for stays as it is */
    if (Host->IsRingGivenUp)
        Needed &= ~USBCMD_ASE;
    else if (IsAnyLeaving(Host))
        Needed = (Needed & ~USBCMD_ASE) | (Host->Command & USBCMD_ASE);
    Switch(Host, Status, USBCMD_PSE, USBSTS_PSS, Needed);
    Switch(Host, Status, USBCMD_ASE, USBSTS_ASS, Needed);

    if (EhciIsServiceDue(Host))
        EhciComeBack(Host);
}

VOID EhciForceOut(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    ULONG i;

    EhciLeaveRing(Host, Pipe);
    for (i = 0; i < FORCED_ANSWER_TIME + FORCED_STOP_TIME && Pipe->Place == EhciLeaving; i++)
    {
        if (i == FORCED_ANSWER_TIME && !Host->IsRingGivenUp)
            GiveRingUp(Host);
        KeStallExecutionProcessor(EHCI_MICROFRAME);
        EhciServeSchedules(Host);
    }

    /* The next check finds it standing, and starts it again */
    if (Pipe->Place == EhciLeaving)
    {
        EhciHalt(Host);
        LetGo(Host);
    }
}

VOID EhciUseSchedule(PEHCI_HOST Host, ULONG Schedule)
{
    Host->LastUse = KeQueryInterruptTime();
    Host->Needed |= Schedule;
    if ((Host->Command & Schedule) != Schedule)
        EhciServeSchedules(Host);
}

static BOOLEAN HasRingWork(PEHCI_HOST Host)
{
    PLIST_ENTRY Link;

    for (Link = Host->Ring.Link.Flink; Link != &Host->Ring.Link; Link = Link->Flink)
    {
        if (!IsListEmpty(&PipeOf(Link)->Jobs))
            return TRUE;
    }
    return FALSE;
}

/* A schedule without work keeps the memory bus busy for nothing */
VOID EhciRestSchedules(PEHCI_HOST Host)
{
    if (KeQueryInterruptTime() - Host->LastUse < EHCI_MS(IDLE_TIME))
        return;
    if (!HasRingWork(Host))
        Host->Needed &= ~USBCMD_ASE;
    if (!Host->FramePipes)
        Host->Needed &= ~USBCMD_PSE;
    Host->Needed |= Host->NeverOff;
}
