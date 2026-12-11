/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Wire-level network test driver ABI
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#ifndef NETWIRE_H
#define NETWIRE_H

#define IOCTL_NETWIRE_QUERY_ADAPTERS 1
#define IOCTL_NETWIRE_CLEAR_EVENTS   2
#define IOCTL_NETWIRE_READ_EVENTS    3
#define IOCTL_NETWIRE_INJECT_FRAME   4

#define NETWIRE_MAX_ADAPTERS       8
#define NETWIRE_EVENT_RING_ENTRIES 64
#define NETWIRE_MAX_QUERY_EVENTS   16
#define NETWIRE_CAPTURE_BYTES      256
#define NETWIRE_MAX_FRAME_LENGTH   1600
#define NETWIRE_ALL_ADAPTERS       0xffffffffUL

#define NETWIRE_DIRECTION_TX       1
#define NETWIRE_DIRECTION_RX       2
#define NETWIRE_DIRECTION_INJECT   3

/* This locally administered peer is isolated from the host network after capture. */
#define NETWIRE_PEER_MAC_0 0x02
#define NETWIRE_PEER_MAC_1 0x4e
#define NETWIRE_PEER_MAC_2 0x57
#define NETWIRE_PEER_MAC_3 0x49
#define NETWIRE_PEER_MAC_4 0x52
#define NETWIRE_PEER_MAC_5 0x45

typedef struct _NETWIRE_EVENT
{
    ULONGLONG Sequence;
    ULONGLONG Timestamp100ns;
    ULONG AdapterIndex;
    ULONG Direction;
    ULONG FrameLength;
    ULONG CapturedLength;
    UCHAR Data[NETWIRE_CAPTURE_BYTES];
} NETWIRE_EVENT, *PNETWIRE_EVENT;

typedef struct _NETWIRE_ADAPTER_INFO
{
    ULONG AdapterIndex;
    ULONG IfIndex;
    ULONG MediaType;
    ULONG Running;
    UCHAR MacAddress[8];
} NETWIRE_ADAPTER_INFO, *PNETWIRE_ADAPTER_INFO;

typedef struct _NETWIRE_ADAPTER_QUERY
{
    ULONG Count;
    LONG RegistrationStatus;
    ULONG Reserved;
    NETWIRE_ADAPTER_INFO Adapters[NETWIRE_MAX_ADAPTERS];
} NETWIRE_ADAPTER_QUERY, *PNETWIRE_ADAPTER_QUERY;

typedef struct _NETWIRE_CLEAR_EVENTS
{
    ULONG AdapterIndex;
} NETWIRE_CLEAR_EVENTS, *PNETWIRE_CLEAR_EVENTS;

typedef struct _NETWIRE_EVENT_QUERY
{
    ULONG AdapterIndex;
    ULONG MaxEvents;
    ULONGLONG LastSequence;
    ULONG EventsReturned;
    ULONG Dropped;
    ULONG More;
    ULONG Reserved;
    NETWIRE_EVENT Events[NETWIRE_MAX_QUERY_EVENTS];
} NETWIRE_EVENT_QUERY, *PNETWIRE_EVENT_QUERY;

typedef struct _NETWIRE_INJECT_FRAME
{
    ULONG AdapterIndex;
    ULONG FrameLength;
    UCHAR Frame[NETWIRE_MAX_FRAME_LENGTH];
} NETWIRE_INJECT_FRAME, *PNETWIRE_INJECT_FRAME;

#endif /* NETWIRE_H */
