# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise the first engine completion after restart near the fence wrap
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
directx = args.root / 'drivers/directx'
scheduler = (directx / 'dxgkrnl/vidsch.c').read_text()
policy = (directx / 'dxgkrnl/vidsch_policy_core.h').read_text()
provider = (directx / 'dxgmms2/scheduler_core.c').read_text()
timeline = (directx / 'dxgmms2/timeline_core.c').read_text()


def function(source, name):
    start = source.index(name + '(')
    return source[start:source.index('\n}', start) + 2] + '\n'


fixture = r"""
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <assert.h>
#define _In_
#define _Inout_
#define _Out_writes_to_(a,b)
#define ASSERT assert
#define NT_SUCCESS(s) ((s)>=0)
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int BOOLEAN;
typedef struct list { struct list *Flink,*Blink; } LIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink=(h)->Blink=(h))
#define IsListEmpty(h) ((h)->Flink==(h))
#define RemoveEntryList(e) ((e)->Flink->Blink=(e)->Blink,(e)->Blink->Flink=(e)->Flink)
#define CONTAINING_RECORD(p,t,f) ((t *)((char *)(p)-offsetof(t,f)))
typedef struct {
    LIST_ENTRY Entry;
    ULONG SubmissionFenceId;
    int DeferredStatus, Dispatched, Claimed;
} DXGMMS2_SCHED_PACKET,*PDXGMMS2_SCHED_PACKET;
enum { Dxgmms2EngineIdle, Dxgmms2EngineRunning };
typedef struct {
    LIST_ENTRY RunQueue;
    ULONG LastCompletedFenceId, PendingPacketCount, State;
} DXGMMS2_SCHED_ENGINE,*PDXGMMS2_SCHED_ENGINE;
typedef struct {
    ULONG Started, EngineCount, TotalPackets;
    DXGMMS2_SCHED_ENGINE Engines[2];
} DXGMMS2_SCHED_CORE,*PDXGMMS2_SCHED_CORE;
static LONG InterlockedCompareExchange(volatile LONG *p, LONG value, LONG expected)
{
    LONG old = *p;
    if (old == expected) *p = value;
    return old;
}
"""
fixture += 'BOOLEAN ' + function(scheduler, 'VidSchpFenceReached')
fixture += 'void ' + function(scheduler, 'VidSchpUpdateFence')
fixture += 'BOOLEAN ' + function(timeline, 'Dxgmms2TimelineFenceReached')
fixture += 'BOOLEAN ' + function(policy, 'VidSchPolicyFenceAbortedByReset')
fixture += 'BOOLEAN ' + function(policy, 'VidSchPolicyResetAbortedFence')
fixture += 'PDXGMMS2_SCHED_ENGINE ' + function(provider, 'Dxgmms2SchedCoreEngine')
fixture += 'ULONG ' + function(provider, 'Dxgmms2SchedCoreNotifyCompletion')
start = scheduler.rindex("        if (", 0, scheduler.index("ResetArgs.LastAbortedFenceId"))
fixture += r"""
#define STATUS_DEVICE_PROTOCOL_ERROR -1
static int check_reset(ULONG last, ULONG submitted, ULONG aborted)
{
    struct { ULONG LastCompletedFenceId, LastSubmittedFenceId; } EngineStatus={last, submitted};
    struct { ULONG LastAbortedFenceId; } ResetArgs={aborted};
    int Status=0;
"""
fixture += scheduler[start:scheduler.index('\n    }', start)]
fixture += r"""
    return Status;
}
#define CHECK(e) do { if (!(e)) { printf("FAIL %s\n", #e); ++failures; } } while(0)
int main(void)
{
    int failures=0;
    ULONG high=UINT32_MAX-1;
    LONG engine=0;
    VidSchpUpdateFence(&engine,high);
    CHECK((ULONG)engine==high);
    CHECK(!VidSchpFenceReached(0,high));
    CHECK(!Dxgmms2TimelineFenceReached(0,high));
    VidSchpUpdateFence(&engine,1);
    VidSchpUpdateFence(&engine,high);
    CHECK(engine==1);
    CHECK(VidSchPolicyResetAbortedFence(high,0,high));
    CHECK(!VidSchPolicyResetAbortedFence(high,high-1,0));
    CHECK(!VidSchPolicyResetAbortedFence(0,high,1));
    CHECK(VidSchPolicyResetAbortedFence(1,high,2));
    CHECK(!check_reset(0,high,high));
    CHECK(!check_reset(0,high,0));
    CHECK(!check_reset(high,2,1));
    CHECK(check_reset(high,2,0));
    CHECK(check_reset(0,0,high));
    CHECK(check_reset(4,6,7));
    CHECK(check_reset(4,6,3));
    DXGMMS2_SCHED_CORE core={.Started=1,.EngineCount=2,.TotalPackets=1};
    PDXGMMS2_SCHED_ENGINE e=&core.Engines[1];
    DXGMMS2_SCHED_PACKET packet={.SubmissionFenceId=high,.Dispatched=1,.Claimed=1};
    PDXGMMS2_SCHED_PACKET retired=NULL;
    e->PendingPacketCount=1;
    e->State=Dxgmms2EngineRunning;
    e->RunQueue.Flink=e->RunQueue.Blink=&packet.Entry;
    packet.Entry.Flink=packet.Entry.Blink=&e->RunQueue;
    CHECK(!Dxgmms2SchedCoreNotifyCompletion(&core,1,high,&retired,1));
    CHECK(e->LastCompletedFenceId==high && !retired && e->PendingPacketCount==1);
    packet.Claimed=0;
    CHECK(Dxgmms2SchedCoreNotifyCompletion(&core,1,0,&retired,1)==1);
    CHECK(retired==&packet && IsListEmpty(&e->RunQueue) && IsListEmpty(&packet.Entry));
    CHECK(!core.TotalPackets && !e->PendingPacketCount && e->State==Dxgmms2EngineIdle);
    CHECK(!Dxgmms2SchedCoreNotifyCompletion(&core,1,0,&retired,1));
    CHECK(core.Engines[0].LastCompletedFenceId==0);
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'scheduler'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
