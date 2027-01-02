/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The periodic schedule
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

#define MICROFRAMES 8

static VOID LinkFrames(PEHCI_HOST Host)
{
    ULONG First[2 * EHCI_ROUND], Period, Offset, i;
    PLIST_ENTRY Node, Link;

    /* Pipes that are due more often stand behind the others, where all their frames come together. The ends come first, so that
       every link that is written leads somewhere */
    First[0] = LINK_END;
    for (Period = 1; Period <= EHCI_ROUND; Period *= 2)
    {
        for (Offset = 0; Offset < Period; Offset++)
        {
            ULONG Next = First[Period / 2 + (Offset & (Period / 2 - 1))];

            Node = &Host->Nodes[Period + Offset];
            for (Link = Node->Blink; Link != Node; Link = Link->Blink)
            {
                PEHCI_PIPE Pipe = CONTAINING_RECORD(Link, EHCI_PIPE, Link);

                EhciSetLink(&Pipe->Head->Link, Next);
                Next = Pipe->Address | LINK_QH;
            }
            First[Period + Offset] = Next;
        }
    }
    for (i = 0; i < FRAME_LIST_LENGTH; i++)
        EhciSetLink(&Host->FrameList[i], First[EHCI_ROUND + i % EHCI_ROUND]);
}

VOID EhciMakeFrames(PEHCI_HOST Host)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Host->Nodes); i++)
        InitializeListHead(&Host->Nodes[i]);
    LinkFrames(Host);
}

VOID EhciEmptyFrames(PEHCI_HOST Host)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Host->Nodes); i++)
    {
        while (!IsListEmpty(&Host->Nodes[i]))
            CONTAINING_RECORD(RemoveHeadList(&Host->Nodes[i]), EHCI_PIPE, Link)->Place = EhciOutside;
    }
    Host->FramePipes = 0;
}

/* Which microframes a high speed endpoint has: every Step-th one, and neighbours are as far from each other as they can be */
static ULONG ChooseMicroframes(ULONG Step, ULONG Turn)
{
    ULONG First = 0, Mask = 0, Half;

    for (Half = Step / 2; Half; Half /= 2, Turn /= 2)
        First += (Turn & 1) * Half;
    for (; First < MICROFRAMES; First += Step)
        Mask |= 1u << First;
    return Mask;
}

/* FALSE when the port driver gives no place that a schedule can have */
BOOLEAN EhciPlaceInFrames(PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties, PULONG Schedule)
{
    const ULONG Period = Properties->Period, Offset = Properties->ScheduleOffset;
    ULONG Frames;

    if (!Period || (Period & (Period - 1)) || Offset >= Period)
        return FALSE;

    if (Properties->DeviceSpeed == UsbHighSpeed)
    {
        Frames = max(Period / MICROFRAMES, 1);
        *Schedule |= ChooseMicroframes(min(Period, MICROFRAMES), Offset / Frames);
    }
    else
    {
        if (!Properties->InterruptScheduleMask || !Properties->SplitCompletionMask)
            return FALSE;
        Frames = Period;
        *Schedule |= Properties->InterruptScheduleMask | QH_COMPLETION_MASK((ULONG)Properties->SplitCompletionMask);
    }

    /* More seldom than the frame list goes round is not possible */
    Frames = min(Frames, EHCI_ROUND);
    Pipe->Node = Frames + Offset % Frames;
    return TRUE;
}

/* EHCI 3.6.3: a split transaction that was half done does not go on in other frames */
static VOID ForgetSplit(PEHCI_PIPE Pipe)
{
    volatile EHCI_WORK *Work = &Pipe->Head->Work;

    Work->Token = (Work->Token & ~(QTD_SPLIT | QTD_MISSED)) | QTD_CERR;
    Work->Page[1] &= ~QTD_SPLIT_PROGRESS;
    Work->Page[2] &= ~QTD_SPLIT_FRAME;
}

VOID EhciEnterFrames(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (Pipe->Place == EhciScheduled)
        return;
    ForgetSplit(Pipe);
    InsertTailList(&Host->Nodes[Pipe->Node], &Pipe->Link);
    Pipe->Place = EhciScheduled;
    Host->FramePipes++;
    LinkFrames(Host);
    EhciUseSchedule(Host, USBCMD_PSE);
}

/* The port driver waits for the next frame itself before it touches the queue */
VOID EhciLeaveFrames(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (Pipe->Place != EhciScheduled)
        return;
    RemoveEntryList(&Pipe->Link);
    Pipe->Place = EhciOutside;
    Host->FramePipes--;
    LinkFrames(Host);
}

VOID EhciAwaitNextFrame(PEHCI_HOST Host)
{
    const ULONG Now = EhciRead(Host, FRINDEX);

    if (!(EhciRead(Host, USBSTS) & USBSTS_HCHALTED))
        EhciAwait(Host, FRINDEX, FRINDEX_FRAME, ~Now & FRINDEX_FRAME, MICROFRAMES + 1);
}
