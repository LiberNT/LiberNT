#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Paging work on an engine is not held back by another context's work that waits for a fence
# COPYRIGHT:   Copyright 2026 LiberNT
#
# D3DKMTWaitForSynchronizationObjectFromGpu (Microsoft Learn) "waits for a
# monitored fence to reach a certain value before processing subsequent
# context commands": the wait belongs to the waiting context. A paging packet
# queued after such work on the same engine must still be dispatched, or a
# wait that depends on paging (directly, through the CPU or through another
# engine) never ends and the GPU idles with paging work queued.
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
core = (root / 'drivers/directx/dxgmms2/scheduler_core.c').read_text()
core_header = (root / 'drivers/directx/dxgmms2/scheduler_core.h').read_text()
interface = (root / 'sdk/include/libernt/drivers/directx/dxgmms2.h').read_text()


def extract(text, pattern, what):
    match = re.search(pattern, text, re.M | re.S)
    if not match:
        raise RuntimeError(what + ' not found')
    return match.group(0) + '\n'


def function(name):
    return extract(core, r'^(?:static )?[A-Z][A-Z0-9_]*\n' + name + r'\(.*?^\}\n', name)


definitions = ''.join([
    extract(interface, r'^#define DXGMMS2_SCHEDULER_MAX_ENGINES .*?$', 'DXGMMS2_SCHEDULER_MAX_ENGINES'),
    extract(interface, r'^#define DXGMMS2_SCHEDULER_ADMIT_PAGING .*?^#define DXGMMS2_SCHEDULER_ADMIT_VALID_MASK .*?$', 'admission flags'),
    extract(interface, r'^typedef enum _DXGMMS2_SCHEDULER_ENGINE_STATE.*?\} DXGMMS2_SCHEDULER_ENGINE_STATE;', 'engine states'),
    extract(interface, r'^typedef struct _DXGMMS2_SCHEDULER_ADMIT_INFO_V1.*?\} DXGMMS2_SCHEDULER_ADMIT_INFO_V1, \*PDXGMMS2_SCHEDULER_ADMIT_INFO_V1;', 'admit info'),
    extract(interface, r'^typedef struct _DXGMMS2_SCHEDULER_CLAIM_V1.*?\} DXGMMS2_SCHEDULER_CLAIM_V1, \*PDXGMMS2_SCHEDULER_CLAIM_V1;', 'claim'),
    extract(interface, r'^typedef struct _DXGMMS2_SCHEDULER_ENGINE_STATUS_V1.*?\} DXGMMS2_SCHEDULER_ENGINE_STATUS_V1, \*PDXGMMS2_SCHEDULER_ENGINE_STATUS_V1;', 'engine status'),
    extract(core_header, r'^#define DXGMMS2_SCHED_MAX_PACKETS .*?\} DXGMMS2_SCHED_CORE, \*PDXGMMS2_SCHED_CORE;', 'scheduler core types'),
])

functions = ''.join(function(name) for name in [
    'Dxgmms2SchedCoreInitializeEngine',
    'Dxgmms2SchedCoreEngine',
    'Dxgmms2SchedCoreCountReservations',
    'Dxgmms2SchedCoreInitialize',
    'Dxgmms2SchedCoreStart',
    'Dxgmms2SchedCoreMoveAhead',
    'Dxgmms2SchedCoreFindWaitingWork',
    'Dxgmms2SchedCoreAdmit',
    'Dxgmms2SchedCoreNextReady',
    'Dxgmms2SchedCoreMarkReady',
    'Dxgmms2SchedCoreClaim',
    'Dxgmms2SchedCoreFindClaim',
    'Dxgmms2SchedCorePublishDispatch',
    'Dxgmms2SchedCoreCompleteDispatch',
    'Dxgmms2SchedCoreNotifyCompletion',
])

fixture = r'''
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef unsigned char BOOLEAN;
typedef void VOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _Inout_
#define _Outptr_result_maybenull_
#define _Out_writes_to_(Capacity, Count)
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define CONTAINING_RECORD(Address, Type, Field) ((Type *)((char *)(Address) - offsetof(Type, Field)))
#define InitializeListHead(Head) ((Head)->Flink = (Head)->Blink = (Head))
#define IsListEmpty(Head) ((Head)->Flink == (Head))
static void RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static LONG InterlockedIncrement(volatile LONG *Target)
{
    return ++*Target;
}
'''

vidsch = (root / 'drivers/directx/dxgkrnl/vidsch.c').read_text()
kick = extract(vidsch, r'^static BOOLEAN\nVidSchpKickEngine\(.*?^\}\n', 'engine kick')
handoff = kick[kick.index('        ClaimToken = Claim.ClaimToken;'):kick.index('#if (REACTOS_WDDM_TARGET_LEVEL >= 2000)')]
functions += function('Dxgmms2SchedCorePeekNext') + function('Dxgmms2SchedCoreQueryEngine')

driver = r'''
static int Failures;

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL: %s\n", What);
        Failures++;
    }
}

static DXGMMS2_SCHED_CORE Core;

static NTSTATUS Admit(PDXGMMS2_SCHED_PACKET Packet, ULONGLONG Cookie, ULONGLONG Owner, ULONG Flags, ULONG Fence, PULONG Admitted)
{
    DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info;

    memset(&Info, 0, sizeof(Info));
    Info.Flags = Flags | DXGMMS2_SCHEDULER_ADMIT_PREFENCED;
    Info.PacketCookie = Cookie;
    Info.OwnerCookie = Owner;
    Info.SubmissionFenceId = Fence;
    return Dxgmms2SchedCoreAdmit(&Core, &Info, Packet, Admitted);
}

static BOOLEAN Dispatch(ULONGLONG ExpectedCookie, ULONG ExpectedFence, const char *What)
{
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim;
    PDXGMMS2_SCHED_PACKET Failed = NULL;

    memset(&Claim, 0, sizeof(Claim));
    if (!Dxgmms2SchedCoreClaim(&Core, 0, &Claim))
    {
        printf("FAIL: %s: nothing can be claimed\n", What);
        Failures++;
        return FALSE;
    }
    Check(Claim.PacketCookie == ExpectedCookie, What);
    Check(Claim.SubmissionFenceId == ExpectedFence, What);
    Check(NT_SUCCESS(Dxgmms2SchedCorePublishDispatch(&Core, 0, Claim.ClaimToken)), "the claim publishes");
    Check(NT_SUCCESS(Dxgmms2SchedCoreCompleteDispatch(&Core, 0, Claim.ClaimToken, STATUS_SUCCESS, &Failed)), "the claim commits");
    Check(Failed == NULL, "a successful dispatch is not retired as failed");
    return TRUE;
}

static void Retire(ULONG Fence, ULONG ExpectedCount)
{
    PDXGMMS2_SCHED_PACKET Retired[8];

    Check(Dxgmms2SchedCoreNotifyCompletion(&Core, 0, Fence, Retired, 8) == ExpectedCount, "completion retires the dispatched packets");
}

static void Start(void)
{
    Dxgmms2SchedCoreInitialize(&Core);
    Check(NT_SUCCESS(Dxgmms2SchedCoreStart(&Core, 1)), "the core starts");
}

typedef struct {
    ULONG SubmissionFenceId;
    ULONGLONG SchedulerClaimToken;
    LONG ReferenceCount, FencePending, ContextOrderState, ContextOrderResubmissionPending;
    ULONG SubmitFlags, NodeOrdinal;
    BOOLEAN VirtualAddressing;
    struct { ULONGLONG GpuVirtualAddress; } *DmaBuffer;
    NTSTATUS AdmissionStatus;
    BOOLEAN Kicked, UnboundFence;
    void *ContextOrderOperation;
} PACKET, *PVIDSCH_DMA_PACKET;

static unsigned Kicks, Returns, FailuresDrained;
static BOOLEAN Publishing;
static ULONG Irql;
#define VIDSCH_SUBMITFLAG_RESUBMISSION 1
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() Irql
#define KeAcquireSpinLock(l,o) ((void)0)
#define KeReleaseSpinLock(l,o) ((void)0)
#define DXGKRNL_VERBOSE(...) ((void)0)
#define DxgkCapsCoreInterfaceVersionAtLeast(a,b) 0
#define VIDSCH_CONTEXT_ORDER_DISPATCHING 1
#define VIDSCH_CONTEXT_ORDER_SUBMITTED 2
#define InterlockedExchange(p,v) (*(p) = (v))
#define InterlockedCompareExchange(p,v,c) (*(p))
#define ReadAcquire(p) (*(p))
#define VidSchpDereferencePacket(p) Check(--(p)->ReferenceCount >= 1, "claim reference released once")
#define VidSchReferenceContextOrderPacket(p) abort()
#define VidSchDereferenceContextOrderPacket(p) abort()
#define DxgkContextOrderScheduleReferenced(p) abort()
#define DxgkQueueEngineKick(a) RecordKick()
#define VidSchpDrainRetirements(a) (++FailuresDrained)
#define KeSetEvent(a,b,c) ((void)0)
#define VidSchpReturnClaim(e,p,t) ReturnClaim(p,t)
#define CompleteDispatch(h,n,t,s) Complete(h,n,t,s)
typedef struct {
    void *SchedulerHandle;
    NTSTATUS (*Complete)(void *, ULONG, ULONGLONG, NTSTATUS);
} PROVIDER;
typedef struct { ULONG SchedulerOrdinal; } ENGINE;

static NTSTATUS Finish(void *handle, ULONG ordinal, ULONGLONG token, NTSTATUS status)
{
    PDXGMMS2_SCHED_PACKET failed;
    NTSTATUS result = Dxgmms2SchedCoreCompleteDispatch(&Core, ordinal, token, status, &failed);
    Check(NT_SUCCESS(result) && (!!failed == !NT_SUCCESS(status)), "the provider returns the correct packet");
    return result;
}

static void ReturnClaim(PVIDSCH_DMA_PACKET packet, ULONGLONG token)
{
    DXGMMS2_SCHEDULER_CLAIM_V1 concurrent;
    ++Returns;
    if (Publishing)
        packet->FencePending = 0;
    Check(!Dxgmms2SchedCoreClaim(&Core, 0, &concurrent), "producer cannot kick while worker holds claim");
    Finish(NULL, 0, token, STATUS_SUCCESS);
}

static void RecordKick(void)
{
    ULONGLONG next;
    Check(Dxgmms2SchedCorePeekNext(&Core, 0, &next) && next == 3, "paging is claimable before waking the worker");
    ++Kicks;
}

static BOOLEAN Kick(PVIDSCH_DMA_PACKET Packet, PVIDSCH_DMA_PACKET AuthorizedPacket)
{
    PROVIDER provider = {NULL, Finish}, *Sched = &provider;
#define VidSchpEngineHeldForReset(e) ((void)(e), FALSE)
    ENGINE engine = {0}, *Engine = &engine;
    BOOLEAN DispatchedAny = FALSE;
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim;
    ULONGLONG ClaimToken;
    for (;;)
    {
        if (!Dxgmms2SchedCoreClaim(&Core, 0, &Claim))
            return DispatchedAny;
        ASSERT(Claim.PacketCookie == 3);
''' + handoff + r'''
        Check(!AuthorizedPacket, "an authorized context cannot submit paging work");
        Check(!Packet->FencePending, "unpublished fence is never dispatched");
        Check(NT_SUCCESS(Packet->AdmissionStatus), "only successful work is submitted");
        Check(NT_SUCCESS(Dxgmms2SchedCorePublishDispatch(&Core, 0, Claim.ClaimToken)), "worker publishes");
        Finish(NULL, 0, Claim.ClaimToken, STATUS_SUCCESS);
        return TRUE;
    }
}

static void TestHandoff(BOOLEAN pending, BOOLEAN publish)
{
    DXGMMS2_SCHED_PACKET wait, ready, paging;
    PACKET packet = {.ReferenceCount = 1, .SubmissionFenceId = 10, .FencePending = pending};
    PACKET authorized = {0};
    ULONG fence;
    ULONGLONG next;
    const ULONG unbound = DXGMMS2_SCHEDULER_ADMIT_VIRTUAL | DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE;

    Start();
    Returns = Kicks = FailuresDrained = 0;
    Publishing = publish;
    Check(NT_SUCCESS(Admit(&wait, 1, 1, unbound, 10, &fence)), "waiting packet admitted");
    Check(NT_SUCCESS(Admit(&ready, 2, 2, unbound, 11, &fence)), "ready packet admitted");
    Check(NT_SUCCESS(Dxgmms2SchedCoreMarkReady(&Core, 0, 2)), "context ready");
    Check(Dxgmms2SchedCorePeekNext(&Core, 0, &next) && next == 2, "worker authorizes context before paging");
    Check(NT_SUCCESS(Admit(&paging, 3, 0, DXGMMS2_SCHEDULER_ADMIT_PAGING, 12, &fence)) && fence == 10, "paging takes first slot");
    Check(!Kick(&packet, &authorized), "worker must not report the unrelated context as dispatched");
    Check(packet.ReferenceCount == 1, "handoff balances packet references");
    Check(!FailuresDrained, "context worker leaves paging retirement to general worker");
    if (pending && !publish)
    {
        Check(!Kicks, "no spin while patch is still pending");
        packet.FencePending = 0;
    }
    else
        Check(Kicks == 1, "lost producer kick must be replaced after claim return");
    Check(Returns >= 1, "worker returned the displaced claim");
    if (Kick(&packet, NULL))
        Retire(10, 1);
    else
        Check(FALSE, "general worker handles paging");
    if (Dispatch(2, 11, "ready context resumes"))
        Retire(11, 1);
    Check(Core.TotalPackets == 1 && !wait.Ready && wait.SubmissionFenceId == 12, "original wait survives");
}

static void Snapshot(ULONG count, BOOLEAN runnable)
{
    DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 Status = { .Size = sizeof(Status), .Version = 1 };
    ULONGLONG Cookie = 0;

    Check(NT_SUCCESS(Dxgmms2SchedCoreQueryEngine(&Core, 0, &Status)), "the engine reports its state");
    Check(Status.PendingPacketCount == count, "the engine counts its waiting packets");
    Check(Dxgmms2SchedCorePeekNext(&Core, 0, &Cookie) == runnable, "the engine tells blocked work from runnable work");
}

int main(void)
{
    DXGMMS2_SCHED_PACKET Waiting, Paging, SecondPaging, Mine;
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim;
    ULONG Fence;

    Start();
    Check(NT_SUCCESS(Admit(&Waiting, 1, 0x1000, DXGMMS2_SCHEDULER_ADMIT_VIRTUAL | DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE, 10, &Fence)), "the waiting context packet is admitted");
    Check(Fence == 10, "the waiting packet holds slot 10");
    Snapshot(1, FALSE);
    Check(NT_SUCCESS(Admit(&Paging, 2, 0, DXGMMS2_SCHEDULER_ADMIT_PAGING, 11, &Fence)), "the paging packet is admitted");
    Check(Fence == 10, "the paging packet takes the slot of the waiting work");
    Snapshot(2, TRUE);
    if (Dispatch(2, 10, "the paging packet is dispatched while the context waits"))
        Retire(10, 1);
    memset(&Claim, 0, sizeof(Claim));
    Check(!Dxgmms2SchedCoreClaim(&Core, 0, &Claim), "the waiting packet is not dispatched before it is ready");
    Check(NT_SUCCESS(Dxgmms2SchedCoreMarkReady(&Core, 0, 1)), "the wait ends");
    if (Dispatch(1, 11, "the context packet runs after its wait, with the later slot"))
        Retire(11, 1);

    Snapshot(0, FALSE);

    Start();
    Check(NT_SUCCESS(Admit(&Waiting, 1, 0x1000, DXGMMS2_SCHEDULER_ADMIT_VIRTUAL | DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE, 20, &Fence)), "the waiting context packet is admitted");
    Check(NT_SUCCESS(Admit(&Paging, 2, 0, DXGMMS2_SCHEDULER_ADMIT_PAGING, 21, &Fence)), "the first paging packet is admitted");
    Check(Fence == 20, "the first paging packet takes slot 20");
    Check(NT_SUCCESS(Admit(&SecondPaging, 3, 0, DXGMMS2_SCHEDULER_ADMIT_PAGING, 22, &Fence)), "the second paging packet is admitted");
    Check(Fence == 21, "the second paging packet takes slot 21, after the first");
    if (Dispatch(2, 20, "the first paging packet runs first"))
    {
        if (Dispatch(3, 21, "the second paging packet runs second"))
            Retire(21, 2);
    }
    Check(NT_SUCCESS(Dxgmms2SchedCoreMarkReady(&Core, 0, 1)), "the wait ends");
    if (Dispatch(1, 22, "the context packet keeps the last slot"))
        Retire(22, 1);

    Start();
    Check(NT_SUCCESS(Admit(&Mine, 1, 0x2000, DXGMMS2_SCHEDULER_ADMIT_VIRTUAL | DXGMMS2_SCHEDULER_ADMIT_UNBOUND_FENCE, 30, &Fence)), "a packet of the paging owner is admitted");
    Check(NT_SUCCESS(Admit(&Paging, 2, 0x2000, DXGMMS2_SCHEDULER_ADMIT_PAGING, 31, &Fence)), "paging of the same owner is admitted");
    Check(Fence == 31, "paging keeps its slot behind its own owner's work");

    TestHandoff(FALSE, FALSE);
    TestHandoff(TRUE, FALSE);
    TestHandoff(TRUE, TRUE);

    if (Failures != 0)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture + definitions + functions + driver)
    built = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if built.returncode != 0:
        sys.stdout.write(built.stdout + built.stderr)
        sys.exit(1)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    sys.stdout.write(result.stdout + result.stderr)
    sys.exit(result.returncode)
