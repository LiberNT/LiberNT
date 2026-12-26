/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Multipath connection snapshots and shared path limits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#ifndef _WDMDDK_
#include <stdlib.h>
#endif

#define IOCTL_LIBERNT_MPTCP_QUERY _TCP_CTL_CODE(0x814, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_LIBERNT_MPTCP_LIMITS _TCP_CTL_CODE(0x815, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_LIBERNT_MPTCP_MANAGE _TCP_CTL_CODE(0x816, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define LIBERNT_MPTCP_PATHS 4

typedef struct _MP_LIMITS
{
    uint8_t Subflows;
    uint8_t Accepted;
} MP_LIMITS;

#define MP_MAX_ENDPOINTS 8
#define MP_ENDPOINT_SIGNAL 0x01
#define MP_ENDPOINT_SUBFLOW 0x02
#define MP_ENDPOINT_BACKUP 0x04
#define MP_ENDPOINT_FULLMESH 0x08

typedef struct _MP_ENDPOINT
{
    uint8_t Address[16];
    uint32_t Interface;
    uint32_t NtIndex;
    uint32_t Flags;
    uint16_t Port;
    uint8_t Id;
    uint8_t Ipv6;
} MP_ENDPOINT;

typedef struct _MP_ENDPOINTS
{
    MP_ENDPOINT Items[MP_MAX_ENDPOINTS];
    uint8_t Count;
} MP_ENDPOINTS;

enum
{
    MpEventCreated = 1,
    MpEventEstablished = 2,
    MpEventClosed = 3,
    MpEventAnnounced = 6,
    MpEventRemoved = 7,
    MpEventSubEstablished = 10,
    MpEventSubClosed = 11,
    MpEventSubPriority = 13,
    MpEventListenerCreated = 15,
    MpEventListenerClosed = 16
};

typedef struct _MP_EVENT
{
    uint32_t Token;
    uint32_t Interface;
    uint8_t Local[16];
    uint8_t Remote[16];
    uint16_t LocalPort;
    uint16_t RemotePort;
    uint8_t Kind;
    uint8_t Ipv6;
    uint8_t LocalId;
    uint8_t RemoteId;
    uint8_t Backup;
    uint8_t Server;
} MP_EVENT;

typedef struct _MP_OBSERVER
{
    struct _MP_OBSERVER *Next;
    void (*Notify)(struct _MP_OBSERVER *, const MP_EVENT *);
} MP_OBSERVER;

typedef struct _MP_MANAGER
{
    struct _MP_POLICY *Policy;
    uint8_t Userspace;
} MP_MANAGER;

typedef struct _MP_POLICY
{
    MP_MANAGER Managers[2];
#ifdef _WDMDDK_
    volatile LONG References;
    volatile ULONG Value;
    KSPIN_LOCK Lock;
    MP_OBSERVER *Observers;
#else
    _Atomic int References;
    _Atomic unsigned Value;
#endif
    MP_ENDPOINTS Endpoints;
} MP_POLICY;

static inline void
MpReadEndpoints(MP_POLICY *Policy, MP_ENDPOINTS *Result)
{
    Result->Count = 0;
    if (!Policy)
        return;
#ifdef _WDMDDK_
    KIRQL Irql;

    KeAcquireSpinLock(&Policy->Lock, &Irql);
    ASSERT(Policy->Endpoints.Count <= MP_MAX_ENDPOINTS);
    *Result = Policy->Endpoints;
    KeReleaseSpinLock(&Policy->Lock, Irql);
#else
    *Result = Policy->Endpoints;
#endif
}

static inline void
MpPublish(MP_POLICY *Policy, const MP_EVENT *Event)
{
#ifdef _WDMDDK_
    KIRQL Irql;
    MP_OBSERVER *Observer;

    if (!Policy)
        return;
    KeAcquireSpinLock(&Policy->Lock, &Irql);
    for (Observer = Policy->Observers; Observer; Observer = Observer->Next)
        Observer->Notify(Observer, Event);
    KeReleaseSpinLock(&Policy->Lock, Irql);
#else
    (void)Policy;
    (void)Event;
#endif
}

typedef struct _MP_POLICY_BINDING
{
    MP_POLICY *Policy;
    uint8_t JoinOnly;
    uint8_t Userspace;
} MP_POLICY_BINDING;

enum
{
    MpPmAnnounce = 8,
    MpPmRemove,
    MpPmCreate,
    MpPmDestroy
};

typedef struct _MP_COMMAND
{
    MP_POLICY *Policy;
    uint32_t Token;
    uint8_t Command;
    MP_ENDPOINT Local;
    MP_ENDPOINT Remote;
} MP_COMMAND;

static inline void
MpInitializeManagers(MP_POLICY *Policy)
{
    Policy->Managers[0].Policy = Policy;
    Policy->Managers[0].Userspace = 0;
    Policy->Managers[1].Policy = Policy;
    Policy->Managers[1].Userspace = 1;
}

static inline MP_LIMITS
MpPolicyRead(const MP_POLICY *Policy)
{
    MP_LIMITS Limits = {LIBERNT_MPTCP_PATHS - 1, LIBERNT_MPTCP_PATHS - 1};

    if (Policy)
    {
#ifdef _WDMDDK_
        ULONG Value = ReadULongAcquire(&Policy->Value);
#else
        unsigned Value = Policy->Value;
#endif
        Limits.Subflows = (uint8_t)Value;
        Limits.Accepted = (uint8_t)(Value >> 8);
    }
    return Limits;
}

static inline void
MpPolicyReference(MP_POLICY *Policy)
{
#ifdef _WDMDDK_
    LONG Count = InterlockedIncrement(&Policy->References);

    ASSERT(Count > 1);
    UNREFERENCED_PARAMETER(Count);
#else
    ++Policy->References;
#endif
}

static inline void
MpPolicyRelease(MP_POLICY *Policy)
{
    if (!Policy)
        return;
#ifdef _WDMDDK_
    LONG Count = InterlockedDecrement(&Policy->References);

    ASSERT(Count >= 0);
    if (!Count)
        ExFreePoolWithTag(Policy, 'lPtM');
#else
    if (--Policy->References == 0)
        free(Policy);
#endif
}

typedef struct _MP_TRAFFIC
{
    uint64_t Sent;
    uint64_t Received;
    uint64_t Acked;
    uint64_t Retransmitted;
    uint32_t Retransmits;
    uint32_t LastSent;
    uint32_t LastReceived;
    uint32_t LastAck;
    uint32_t SegmentsIn;
    uint32_t SegmentsOut;
    uint32_t DataIn;
    uint32_t DataOut;
} MP_TRAFFIC;

typedef struct _MP_PATH_INFO
{
    uint8_t Local[16];
    uint8_t Remote[16];
    uint16_t LocalPort;
    uint16_t RemotePort;
    uint8_t Id;
    uint8_t Ipv6;
    uint8_t Retries;
    uint16_t Mss;
    uint32_t Rto;
    uint32_t Rtt;
    uint32_t RttVariance;
    uint32_t Cwnd;
    uint32_t Ssthresh;
    uint32_t Unacked;
    uint32_t SendWindow;
    uint32_t ReceiveWindow;
    uint32_t Pending;
    MP_TRAFFIC Traffic;
} MP_PATH_INFO;

typedef struct _MP_SOCKET_INFO
{
    uint64_t SendNext;
    uint64_t SendUna;
    uint64_t ReceiveNext;
    uint64_t Sent;
    uint64_t Received;
    uint64_t Acked;
    uint32_t Token;
    uint32_t Retransmits;
    uint64_t Retransmitted;
    uint32_t LastSent;
    uint32_t LastReceived;
    uint32_t LastAck;
    uint8_t Established;
    uint8_t Checksum;
    uint8_t Count;
    uint8_t Announced;
    uint8_t Accepted;
    uint8_t LocalUsed;
    MP_PATH_INFO Paths[LIBERNT_MPTCP_PATHS];
} MP_SOCKET_INFO;
