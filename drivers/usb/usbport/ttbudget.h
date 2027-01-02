/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus time of the periodic endpoints on a USB 2.0 controller, and on the buses behind its translators
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The periodic schedule starts again after this many frames */
#define USB2_FRAMES 32
#define USB2_MICROFRAMES 8
#define USB2_SCHEDULE_LENGTH (USB2_FRAMES * USB2_MICROFRAMES)

#define USB2_TT_EXTENSION_FLAG_DELETED 1

typedef struct _USB2_PLACE
{
    ULONG Turn;       /* of two endpoints with the same period the one with the lower turn goes first */
    UCHAR Period;     /* in frames, at high speed in microframes */
    UCHAR Frame;      /* the first one */
    UCHAR Microframe; /* of the transaction, or of its start split */
} USB2_PLACE;

typedef struct _USB2_TT_ENDPOINT
{
    PUSBPORT_ENDPOINT Endpoint;
    PUSB2_TT Tt;       /* NULL without booked time */
    LIST_ENTRY TtLink; /* not at high speed */
    USHORT BusTime;    /* in bytes of the bus that the device is on */
    USB2_PLACE Place;
    USB2_PLACE OldPlace; /* to go back to when there is no room for a new endpoint */
} USB2_TT_ENDPOINT;

/* What a translator does in the 32 frames. DeviceSemaphore guards all of this. */
typedef struct _USB2_TT
{
    PUSB2_HC_EXTENSION HcExtension;
    LIST_ENTRY EndpointList;
    ULONG NextTurn;
    USHORT SplitTime[USB2_SCHEDULE_LENGTH]; /* this translator's part of the controller's BusTime */
    USHORT ReplyTime[USB2_SCHEDULE_LENGTH]; /* the data that complete splits can bring */
    UCHAR StartSplits[USB2_SCHEDULE_LENGTH];
} USB2_TT;

typedef struct _USB2_TT_EXTENSION
{
    PDEVICE_OBJECT RootHubPdo;
    ULONG Flags;
    USHORT DeviceAddress;
    USHORT TtNumber;
    LIST_ENTRY EndpointList; /* TtLink of the endpoints, guarded by TtSpinLock */
    LIST_ENTRY Link;
    USB2_TT Tt;
} USB2_TT_EXTENSION;

typedef struct _USB2_HC_EXTENSION
{
    USHORT BusTime[USB2_SCHEDULE_LENGTH]; /* in bytes at high speed */
    ULONG UsedBandwidth[USB2_FRAMES];     /* what the frames have less in the device extension's Bandwidth */
    USB2_TT HcTt;                         /* for full and low speed devices at ports without a translator */
} USB2_HC_EXTENSION;
