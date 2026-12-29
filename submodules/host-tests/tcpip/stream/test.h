/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel bindings for stream request and injection tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define STATUS_SUCCESS 0
#define STATUS_CANCELLED (-1)
#define STATUS_PENDING 259
#define NonPagedPool 0
#define TDI_BUCKET_TAG 0
#define DelayedWorkQueue 0
#define TDI_SEND_EXPEDITED 32
#define ERR_OK 0
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define ExAllocatePoolZero(p, n, t) calloc(1, n)
#define ExFreePoolWithTag(p, t) free(p)
#define IoAllocateWorkItem(d) calloc(1, sizeof(WORK))
#define IoFreeWorkItem(p) free(p)
#define TCPDeviceObject NULL
#define LibTCPCoreHeld() 1
#define ASSERT_TCPIP_OBJECT_LOCKED(c) ASSERT((c)->Locked)
#define KeGetCurrentIrql() Level
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ReferenceObject(c) (++(c)->Refs)
#define DereferenceObject(c) do { ASSERT((c)->Refs > 0); --(c)->Refs; } while (0)
#define LockObject(c) do { ASSERT(Level <= APC_LEVEL); ASSERT(!(c)->Locked); (c)->Locked = 1; } while (0)
#define UnlockObject(c) do { ASSERT((c)->Locked); (c)->Locked = 0; } while (0)
#define IoAcquireCancelSpinLock(old) do { ASSERT(Level < DISPATCH_LEVEL); *(old) = Level; Level = DISPATCH_LEVEL; } while (0)
#define IoReleaseCancelSpinLock(old) do { ASSERT(Level == DISPATCH_LEVEL); Level = (old); } while (0)
#define IoQueueWorkItem(w, f, q, c) do { ASSERT(!Work); Work = (w); Work->Callback = (f); Work->Context = (c); } while (0)

typedef void *PVOID, *PDEVICE_OBJECT;
typedef uint64_t ULONG64;
typedef unsigned char UCHAR;
typedef struct tcp_pcb { unsigned short Space; } *PTCP_PCB;
typedef int NTSTATUS, BOOLEAN, KIRQL;
#ifndef LWIP_HDR_ERR_H
typedef int err_t;
#endif
typedef uint32_t ULONG, UINT, *PULONG;
typedef uint16_t u16_t;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _IRP *PIRP;
typedef void (*PDRIVER_CANCEL)(PDEVICE_OBJECT, PIRP);
typedef struct _IRP
{
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    struct { struct { PVOID DriverContext[4]; } Overlay; } Tail;
    ULONG Completions, Bytes;
    NTSTATUS Status;
} IRP;
typedef void (*PTCP_COMPLETION_ROUTINE)(PVOID, NTSTATUS, ULONG);
typedef int NPAGED_LOOKASIDE_LIST;
typedef void (*PWFP_SHIM_COMPLETE)(PVOID, NTSTATUS);
typedef struct
{
    LIST_ENTRY ReceiveRequest, SendRequest, ConnectRequest, ShutdownRequest, ListenRequest;
    LIST_ENTRY WfpInjectQueue;
    PTCP_PCB SocketContext;
    BOOLEAN SendShutdown, WfpSendFinHeld, ReceiveShutdown;
    BOOLEAN WfpReceiveFinHeld, WfpSendFinQueued, WfpLingering;
    NTSTATUS ReceiveShutdownStatus, ResetStatus;
    int Refs, Locked;
} CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;
typedef struct { void (*Callback)(PDEVICE_OBJECT, PVOID); PVOID Context; } WORK, *PIO_WORKITEM;

static KIRQL Level;

static void InitializeListHead(PLIST_ENTRY Head)
{
    Head->Flink = Head->Blink = Head;
}

static BOOLEAN IsListEmpty(PLIST_ENTRY Head)
{
    return Head->Flink == Head;
}

static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Link)
{
    Link->Blink = Head->Blink;
    Link->Flink = Head;
    Head->Blink->Flink = Link;
    Head->Blink = Link;
}

static void RemoveEntryList(PLIST_ENTRY Link)
{
    Link->Blink->Flink = Link->Flink;
    Link->Flink->Blink = Link->Blink;
}

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Link = Head->Flink;

    ASSERT(!IsListEmpty(Head));
    RemoveEntryList(Link);
    return Link;
}
