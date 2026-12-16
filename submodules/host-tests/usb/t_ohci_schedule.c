/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that OHCI publishes a complete endpoint chain and restores it on removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbohci/usbohci.h"
#include <hostrt.h>

static const ULONG *IncomingLink, *NewNextED;
static ULONG ExpectedSuccessor;
static BOOLEAN SawPublicationBarrier;

static void CheckBarrier(void)
{
    KeMemoryBarrier();
    if (*IncomingLink == ExpectedSuccessor && *NewNextED == ExpectedSuccessor)
        SawPublicationBarrier = TRUE;
}

#undef KeMemoryBarrier
#define KeMemoryBarrier() CheckBarrier()
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_ULONG(p) (*(p))
#define WRITE_REGISTER_ULONG(p, v) (*(p) = (v))
#include "drivers/usb/usbohci/usbohci.c"

static void CheckSchedule(ULONG Type, ULONG Successor)
{
    ULONG First = Successor;
    OHCI_STATIC_ED Head = {0};
    OHCI_HCD_ED Ed[3] = {0};
    OHCI_ENDPOINT Endpoint[3] = {0};

    InitializeListHead(&Head.Link);
    Head.Type = Type;
    Head.pNextED = &First;
    for (unsigned i = 0; i < 3; ++i)
    {
        Ed[i].PhysicalAddress = 0x1000 + 0x40 * i;
        Ed[i].HwED.NextED = MAXULONG;
        Endpoint[i].HeadED = &Head;
        Endpoint[i].HcdED = &Ed[i];
        IncomingLink = i ? &Ed[i - 1].HwED.NextED : &First;
        NewNextED = &Ed[i].HwED.NextED;
        ExpectedSuccessor = Successor;
        SawPublicationBarrier = FALSE;
        OHCI_InsertEndpointInSchedule(&Endpoint[i]);
        if (i || Type == OHCI_STATIC_ED_TYPE_INTERRUPT)
            HOST_CHECK_MSG(SawPublicationBarrier, "type %u endpoint %u successor %#x", Type, i + 1, Successor);
        HOST_CHECK(First == Ed[0].PhysicalAddress);
        HOST_CHECK(Head.Link.Blink == &Ed[i].HcdEDLink);
        if (i)
            HOST_CHECK(Ed[i - 1].HwED.NextED == Ed[i].PhysicalAddress);
        HOST_CHECK(Ed[i].HwED.NextED == Successor);
    }

    OHCI_RemoveEndpointFromSchedule(&Endpoint[1]);
    HOST_CHECK(Ed[0].HwED.NextED == Ed[2].PhysicalAddress);
    HOST_CHECK(Ed[2].HcdEDLink.Blink == &Ed[0].HcdEDLink);
    OHCI_RemoveEndpointFromSchedule(&Endpoint[2]);
    HOST_CHECK(Ed[0].HwED.NextED == Successor);
    HOST_CHECK(Head.Link.Blink == &Ed[0].HcdEDLink);
    OHCI_RemoveEndpointFromSchedule(&Endpoint[0]);
    HOST_CHECK(First == Successor);
    HOST_CHECK(IsListEmpty(&Head.Link) && Head.Link.Blink == &Head.Link);
    IncomingLink = NewNextED = NULL;
}

int main(void)
{
    CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0x2000);
    CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0);
    CheckSchedule(OHCI_STATIC_ED_TYPE_CONTROL, 0);
    CheckSchedule(OHCI_STATIC_ED_TYPE_BULK, 0);
    return HOST_CHECK_DONE();
}
