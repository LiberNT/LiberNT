/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell change delivery preserves the event time and both item lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <shtypes.h>
#include "ticket_types.h"

static DWORD Requested;
static const WORD Item[] = {4, 1, 0};
static const WORD Other[] = {4, 2, 0};

static HANDLE AllocateTicket(DWORD Size)
{
    Requested = Size;
    return calloc(1, sizeof(DELITICKET) + DWORD_ALIGNMENT(sizeof(Item)) + sizeof(Other));
}

#define SHAllocShared(Data, Size, Owner) AllocateTicket(Size)
#define SHLockSharedEx(Ticket, Owner, Write) (Ticket)
#define SHUnlockShared(Ticket) ((void)0)
#define SHFreeShared(Ticket, Owner) free(Ticket)
#define ILGetSize(Pidl) sizeof(Item)
#define ERR(...) HOST_CHECK(FALSE)
#include "ticket_create.h"

static void CheckTicket(DWORD Tick, LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    LPDELITICKET Ticket = CreateNotificationParam(0, 0, First, Second, 1, Tick);
    HOST_CHECK(Ticket != NULL);
    if (!Ticket)
        return;
    HOST_CHECK(Ticket->dwTick == Tick);
    HOST_CHECK(Requested >= sizeof(*Ticket));
    if (First)
    {
        HOST_CHECK(Ticket->ibOffset1 >= sizeof(*Ticket));
        HOST_CHECK(Ticket->ibOffset1 + sizeof(Item) <= Requested);
        HOST_CHECK(!memcmp((BYTE *)Ticket + Ticket->ibOffset1, First, sizeof(Item)));
    }
    if (Second)
    {
        HOST_CHECK(Ticket->ibOffset2 >= sizeof(*Ticket));
        HOST_CHECK(Ticket->ibOffset2 + sizeof(Other) <= Requested);
        HOST_CHECK(!memcmp((BYTE *)Ticket + Ticket->ibOffset2, Second, sizeof(Other)));
    }
    free(Ticket);
}

int main(void)
{
    CheckTicket(0, NULL, NULL);
    CheckTicket(100, (LPCITEMIDLIST)Item, NULL);
    CheckTicket(1101, (LPCITEMIDLIST)Item, NULL);
    CheckTicket(0, NULL, (LPCITEMIDLIST)Other);
    CheckTicket(MAXDWORD, (LPCITEMIDLIST)Item, (LPCITEMIDLIST)Other);
    return HOST_CHECK_DONE();
}
