/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the driver knows about the stream that fills a receive window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* What the transport was asked for: data for the window, only a look at what comes next, or one urgent byte */
#define AFD_ASKED_DATA   0
#define AFD_ASKED_LOOK   1
#define AFD_ASKED_URGENT 2

typedef struct _AFD_RECEIVE_STATE
{
    ULONG Asked;
    ULONG Offset;       /* Where in the window the data goes that the transport was asked for */
    BOOLEAN MoreBehind; /* A look has found data for which the window has no room */
    BOOLEAN UrgentNext; /* A look has found an urgent byte */
    BOOLEAN Starved;    /* Memory was short, the next receive asks again */
    char Byte;
} AFD_RECEIVE_STATE, *PAFD_RECEIVE_STATE;

/* All zero in a new window */
PAFD_RECEIVE_STATE AfdWindowReceiveState(PCHAR Window);

/* Not limited to the size that a program may set */
PCHAR AfdNewWindow(ULONG Size);
PCHAR AfdAllocateWindow(ULONG Size);
BOOLEAN AfdWindowResident(PCHAR Window);
VOID AfdFreeWindow(PCHAR Window);

/* A window of another size takes the place of the one of a socket when the transport does not read from that any more */
NTSTATUS AfdSetSendWindowSize(PAFD_FCB FCB, ULONG Size);
VOID AfdApplySendWindow(PAFD_FCB FCB);
