/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the firmware interpreter host of the bus driver with two threads and a clock the test owns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ntos/bus/bus.h"
#include <hostrt.h>
#include <pthread.h>

static pthread_mutex_t Monitor = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static ULONG Blocked, Slept;
static VOID (*DuringSleep)(VOID);

/* A timed wait is a firmware Sleep: it runs what the test put there and lets the time pass at once */
NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;
    PKMUTANT Mutant = Header->Type == MutantObject ? Object : NULL;
    VOID (*Hook)(VOID) = DuringSleep;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Timeout && !Mutant)
    {
        HOST_CHECK(Timeout->QuadPart < 0);
        Slept += (ULONG)(-Timeout->QuadPart / 10000);
        DuringSleep = NULL;
        if (Hook)
            Hook();
    }
    pthread_mutex_lock(&Monitor);
    while (Mutant ? Header->SignalState <= 0 && Mutant->OwnerThread != KeGetCurrentThread() : !Header->SignalState)
    {
        if (Timeout)
        {
            Status = STATUS_TIMEOUT;
            break;
        }
        ++Blocked;
        pthread_cond_broadcast(&Changed);
        pthread_cond_wait(&Changed, &Monitor);
        --Blocked;
    }
    if (Mutant)
    {
        --Header->SignalState;
        Mutant->OwnerThread = KeGetCurrentThread();
    }
    else if (Status == STATUS_SUCCESS && Header->Type == EventSynchronizationObject)
        Header->SignalState = 0;
    pthread_mutex_unlock(&Monitor);
    return Status;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    LONG Previous;

    pthread_mutex_lock(&Monitor);
    HOST_CHECK(Mutex->OwnerThread == KeGetCurrentThread() && Mutex->Header.SignalState <= 0);
    Previous = Mutex->Header.SignalState++;
    if (Mutex->Header.SignalState == 1)
        Mutex->OwnerThread = NULL;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Monitor);
    return Previous;
}

LONG NTAPI KeReadStateMutant(PKMUTANT Mutant) { return Mutant->Header.SignalState; }

LONG NTAPI
KeSetEvent(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    LONG Previous;

    pthread_mutex_lock(&Monitor);
    Previous = Event->Header.SignalState;
    Event->Header.SignalState = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Monitor);
    return Previous;
}

typedef struct _PEER
{
    NTSTATUS (*Routine)(PVOID);
    PVOID Parameter;
    NTSTATUS Status;
    BOOLEAN Done;
    pthread_t Thread;
} PEER;

static void *
PeerMain(void *Parameter)
{
    PEER *Peer = Parameter;
    NTSTATUS Status = Peer->Routine(Peer->Parameter);

    pthread_mutex_lock(&Monitor);
    Peer->Status = Status;
    Peer->Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Monitor);
    return NULL;
}

/* Returns once the other thread has finished or waits for something */
static VOID
StartPeer(PEER *Peer, NTSTATUS (*Routine)(PVOID), PVOID Parameter)
{
    ULONG Waiting = Blocked;

    *Peer = (PEER){.Routine = Routine, .Parameter = Parameter, .Status = STATUS_PENDING};
    HOST_CHECK(!pthread_create(&Peer->Thread, NULL, PeerMain, Peer));
    pthread_mutex_lock(&Monitor);
    while (!Peer->Done && Blocked == Waiting)
        pthread_cond_wait(&Changed, &Monitor);
    pthread_mutex_unlock(&Monitor);
}

static NTSTATUS
JoinPeer(PEER *Peer)
{
    HOST_CHECK(Peer->Routine != NULL);
    if (!Peer->Routine)
        return STATUS_UNSUCCESSFUL;
    HOST_CHECK(!pthread_join(Peer->Thread, NULL));
    HOST_CHECK(Peer->Done);
    Peer->Routine = NULL;
    return Peer->Status;
}

static KMUTEX LbpAmlMutex;
static KEVENT LbpPowerChanged;
static BUS_HEAP LbpNamespaceHeap;
static AML_NODE *LbpNamespace;
static AML_TABLES LbpTables;
static VOID LbpUpdateSerial(PBUS_DEVICE Device, BOOLEAN Available) { HOST_CHECK(0); }
static int LbpGpioAccess(AML_NODE *Node, const uint8_t *Data, unsigned Size, unsigned Index, unsigned Count, int Write, uint64_t *Bits) { return 0; }
static int LbpSerialAccess(AML_CONTEXT *Context, AML_NODE *Node, const uint8_t *Data, unsigned Size, const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In) { return 0; }
static int LbpFatal(uint8_t Type, uint32_t Code, uint64_t Argument) { return 0; }
static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code);
#ifndef AML_HOST_REGIONS
int LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value) { return 0; }
int LbpSpaceAvailable(const AML_NODE *Region, unsigned Space) { return 0; }
#endif
#ifndef AML_HOST_CONTROLLER_LOCKS
unsigned LbpRegionLock(const AML_NODE *Region) { return 0; }
AML_WAIT_RESULT LbpFirmwareLock(AML_CONTEXT *Context, int Acquire, unsigned Timeout) { return AmlWaitFailed; }
#endif
#ifndef AML_HOST_NOTIFICATIONS
BOOLEAN LbpNotificationsPending(VOID) { return FALSE; }
#endif
#undef IoGetRemainingStackSize
#define IoGetRemainingStackSize() (4 * PAGE_SIZE)

#include "aml_module.h"

static BUS_DEVICE Bus;

static VOID
LoadFirmware(PCSTR Path)
{
    static UCHAR Table[32768];
    AML_CONTEXT Context;
    FILE *File = fopen(Path, "rb");
    SIZE_T Size = 0;

    HOST_CHECK(File != NULL);
    if (File)
    {
        Size = fread(Table, 1, sizeof(Table), File);
        fclose(File);
    }
    KeInitializeMutex(&LbpAmlMutex, 0);
    KeInitializeEvent(&LbpPowerChanged, NotificationEvent, FALSE);
    Bus.Fdo = TRUE;
    LbpAcquireAml();
    LbpOpenContext(&Context, &LbpNamespaceHeap);
    HOST_CHECK(Size > 36 && AmlLoad(&Context, Table + 36, Size - 36));
    LbpNamespace = Context.Root;
    LbpReleaseAml();
}

static AML_NODE *
Firmware(PCSTR Path)
{
    AML_NODE *Node = AmlPath(LbpNamespace, Path, strlen(Path));

    if (!Node)
        HostFail("no firmware object %s", Path);
    return Node;
}

static ULONG
Read(PCSTR Path)
{
    HOST_CHECK(Firmware(Path)->Value.Kind == AmlInteger);
    return (ULONG)Firmware(Path)->Value.Number;
}
