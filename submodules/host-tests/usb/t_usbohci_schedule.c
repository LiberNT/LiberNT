/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve the shared OHCI schedule across insert, remove and close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbohci/usbohci.c"
#include <hostrt.h>

static VOID CheckSchedule(ULONG Type, ULONG Successor)
{
    OHCI_STATIC_ED Head = {0};
    OHCI_HCD_ED Ed[3] = {0};
    OHCI_ENDPOINT Endpoint[3] = {0};
    ULONG Link = Successor;
    ULONG Index;

    InitializeListHead(&Head.Link);
    Head.Type = Type;
    Head.pNextED = &Link;
    for (Index = 0; Index < 3; Index++)
    {
        Endpoint[Index].HcdED = &Ed[Index];
        Endpoint[Index].HeadED = &Head;
        Ed[Index].PhysicalAddress = 0x1000 + 0x40 * Index;
        OHCI_InsertEndpointInSchedule(&Endpoint[Index]);
        HOST_CHECK(Link == 0x1000);
        HOST_CHECK(Ed[Index].HwED.NextED == Successor);
        if (Index)
            HOST_CHECK(Ed[Index - 1].HwED.NextED == Ed[Index].PhysicalAddress);
    }
    OHCI_SetEndpointState(NULL, &Endpoint[1], USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK(Ed[0].HwED.NextED == 0x1080 && Ed[1].HwED.NextED == 0x1080);
    HOST_CHECK(Ed[1].HwED.EndpointControl.sKip && !Endpoint[1].HeadED);
    HOST_CHECK(OHCI_GetEndpointState(NULL, &Endpoint[1]) == USBPORT_ENDPOINT_REMOVE);
    OHCI_CloseEndpoint(NULL, &Endpoint[1], FALSE);
    HOST_CHECK(Ed[0].HwED.NextED == 0x1080);
    OHCI_SetEndpointState(NULL, &Endpoint[2], USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK(Ed[0].HwED.NextED == Successor);
    OHCI_CloseEndpoint(NULL, &Endpoint[2], FALSE);
    OHCI_SetEndpointState(NULL, &Endpoint[0], USBPORT_ENDPOINT_REMOVE);
    OHCI_CloseEndpoint(NULL, &Endpoint[0], TRUE);
    HOST_CHECK(IsListEmpty(&Head.Link) && Link == Successor);
    Endpoint[1].HeadED = &Head;
    Ed[1].Flags = 0;
    OHCI_InsertEndpointInSchedule(&Endpoint[1]);
    HOST_CHECK(Link == 0x1040 && Ed[1].HwED.NextED == Successor);
    OHCI_SetEndpointState(NULL, &Endpoint[1], USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK(Link == Successor && IsListEmpty(&Head.Link));
}

int main(void)
{
    CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0x8000);
    CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0);
    CheckSchedule(OHCI_STATIC_ED_TYPE_CONTROL, 0);
    CheckSchedule(OHCI_STATIC_ED_TYPE_BULK, 0);
    return HOST_CHECK_DONE();
}
