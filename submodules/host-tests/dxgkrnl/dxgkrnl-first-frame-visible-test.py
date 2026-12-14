#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A source left invisible until its first frame becomes visible with whichever frame is counted first
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/present.c').read_text()
commit = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/display.c').read_text()


def extract(name):
    match = re.search(r'^(?:static )?[A-Z]+\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source, re.M | re.S)
    if not match:
        raise RuntimeError(name + ' not found in drivers/directx/dxgkrnl/present.c')
    return match.group(0) + '\n'


def counted(name):
    """The statements of a queue function from where it counts a frame"""
    match = re.search(r'^' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source, re.M | re.S)
    if not match:
        raise RuntimeError(name + ' not found in drivers/directx/dxgkrnl/present.c')
    lines = match.group(0).splitlines()
    at = [i for i, line in enumerate(lines)
          if 'InterlockedIncrement(&Queue->PresentedFrameCount)' in line]
    if len(at) != 1:
        raise RuntimeError(name + ' counts %d frames' % len(at))
    result = [lines[at[0]]]
    if 'DxgkPresentSetVisibilityIfDeferred(' in lines[at[0] + 1]:
        result.append(lines[at[0] + 1])
    return '\n'.join(result) + '\n'


def deferral():
    """The statements with which a commit leaves a source invisible until its first frame"""
    match = re.search(r'^            if \(VisArgs\.Visible && UseSetTimings.*?^            \}\n', commit, re.M | re.S)
    if not match or 'continue;' not in match.group(0):
        raise RuntimeError('DxgkpCommitVidPnToMiniport does not defer a source')
    return match.group(0)


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOLEAN, NTSTATUS;
typedef int LONG;
typedef unsigned int ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define STATUS_SUCCESS 0
#define PAGED_CODE()
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); abort(); } } while (0)
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define DXGKRNL_TRACE(...) do { } while (0)
#define DXGKRNL_WARN(...) do { } while (0)
#define InterlockedIncrement(Target) (++*(Target))
#define DXGK_CB(Adapter, Name) ((Adapter)->Name)
typedef struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; BOOLEAN Visible; } DXGKARG_SETVIDPNSOURCEVISIBILITY;
typedef struct { D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; volatile LONG PresentedFrameCount; } DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;
typedef struct
{
    void* PresentQueues;
    ULONG PresentQueueCount;
    volatile LONG DeferredVisibleSourceMask;
    void* MiniportDeviceContext;
    NTSTATUS (*DxgkDdiSetVidPnSourceVisibility)(void*, const DXGKARG_SETVIDPNSOURCEVISIBILITY*);
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;

static int Transactions, KmdCalls, QueueHolds, ExecutionHeld;
static BOOLEAN Committing, FrameWaits, Stopping;
static VOID CommitStep(void);

static LONG InterlockedAnd(volatile LONG* Target, LONG Value)
{
    LONG Previous;

    CommitStep();
    Previous = *Target;
    *Target &= Value;
    return Previous;
}

static LONG InterlockedOr(volatile LONG* Target, LONG Value)
{
    LONG Previous;

    CommitStep();
    Previous = *Target;
    *Target |= Value;
    return Previous;
}

static LONG InterlockedCompareExchange(volatile LONG* Target, LONG Exchange, LONG Comparand)
{
    LONG Previous;

    CommitStep();
    Previous = *Target;
    if (Previous == Comparand)
        *Target = Exchange;
    return Previous;
}

static BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
    if (Stopping)
        return FALSE;
    if (Committing)
    {
        FrameWaits = TRUE;
        return FALSE;
    }
    Transactions++;
    return TRUE;
}

static VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; Transactions--; }
static BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; KmdCalls++; return TRUE; }
static VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; KmdCalls--; }
static BOOLEAN DxgkpAcquirePresentQueues(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; QueueHolds++; return TRUE; }
static VOID DxgkpReleasePresentQueues(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; QueueHolds--; }
VOID DxgkPresentSetVisibilityIfDeferred(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);
'''

harness = r'''
static int Failures;
static int Calls;
static DXGKARG_SETVIDPNSOURCEVISIBILITY Last;

static NTSTATUS SetVisibility(void* Context, const DXGKARG_SETVIDPNSOURCEVISIBILITY* Args)
{
    ASSERT(Context == &Calls);
    ASSERT(KmdCalls == 1);
    ASSERT(Transactions == 1);
    ASSERT(QueueHolds == ExecutionHeld);
    Last = *Args;
    Calls++;
    return STATUS_SUCCESS;
}

static VOID OutsideQueue(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_QUEUE Queue)
{
    DxgkPresentAccountFrame(Adapter, Queue->VidPnSourceId);
}

static void Run(const char* Case, VOID (*Frame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE))
{
    DXGKRNL_PRESENT_QUEUE Queues[3] = { { 0, 0 }, { 1, 0 }, { 2, 0 } };
    DXGKRNL_ADAPTER Adapter = { Queues, 3, 0x6, &Calls, SetVisibility };

    Calls = 0;
    memset(&Last, 0, sizeof(Last));
    Frame(&Adapter, &Queues[1]);
    if (Calls != 1 || Last.VidPnSourceId != 1 || !Last.Visible || Adapter.DeferredVisibleSourceMask != 0x4)
    {
        printf("FAIL %s: the first frame made %d visibility calls, deferred sources 0x%x\n", Case, Calls,
               (unsigned)Adapter.DeferredVisibleSourceMask);
        Failures++;
    }
    Frame(&Adapter, &Queues[1]);
    Frame(&Adapter, &Queues[0]);
    if (Calls > 1 || Queues[1].PresentedFrameCount != 2 || Queues[0].PresentedFrameCount != 1 || Queues[2].PresentedFrameCount != 0)
    {
        printf("FAIL %s: later frames made %d visibility calls, counts %d %d %d\n", Case, Calls, (int)Queues[0].PresentedFrameCount,
               (int)Queues[1].PresentedFrameCount, (int)Queues[2].PresentedFrameCount);
        Failures++;
    }
    if (Transactions != 0 || KmdCalls != 0 || QueueHolds != 0)
    {
        printf("FAIL %s: %d transactions, %d calls and %d queue references left\n", Case, Transactions, KmdCalls, QueueHolds);
        Failures++;
    }
}

static PDXGKRNL_ADAPTER StepAdapter;
static PDXGKRNL_PRESENT_QUEUE StepQueue;
static VOID (*StepFrame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE);
static int Step, FrameStep;

/* The frame of another thread comes in before one of the commit's accesses to the shared state */
static VOID CommitStep(void)
{
    VOID (*Frame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE) = StepFrame;
    int Holds = QueueHolds;

    if (!Committing || Frame == NULL || Step++ != FrameStep)
        return;
    StepFrame = NULL;
    QueueHolds = 0;
    Frame(StepAdapter, StepQueue);
    QueueHolds = Holds;
}

/* Both hold the KMD transaction: a frame that finds its source deferred waits for the commit to end */
static void RunCommit(const char* Case, VOID (*Frame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE))
{
    for (FrameStep = 0; FrameStep < 6; FrameStep++)
    {
        DXGKRNL_PRESENT_QUEUE Queues[2] = { { 0, 0 }, { 1, 0 } };
        DXGKRNL_ADAPTER Adapter = { Queues, 2, 0, &Calls, SetVisibility };
        BOOLEAN Deferred;

        Calls = Step = 0;
        memset(&Last, 0, sizeof(Last));
        StepAdapter = &Adapter;
        StepQueue = &Queues[1];
        StepFrame = Frame;
        FrameWaits = FALSE;
        Committing = TRUE;
        Deferred = CommitDefers(&Adapter, 1);
        Committing = FALSE;
        if (StepFrame != NULL)
        {
            StepFrame = NULL;
            Frame(&Adapter, &Queues[1]);
        }
        else if (FrameWaits)
        {
            DxgkPresentSetVisibilityIfDeferred(&Adapter, 1);
        }
        if (Deferred != (Calls == 1) || Calls > 1 || Adapter.DeferredVisibleSourceMask != 0)
        {
            printf("FAIL %s during step %d of a commit: the commit %s the source, the frame made %d visibility calls, "
                   "deferred sources 0x%x\n", Case, FrameStep, Deferred ? "deferred" : "showed", Calls,
                   (unsigned)Adapter.DeferredVisibleSourceMask);
            Failures++;
        }
    }
}

static void RunStopped(const char* Case, VOID (*Frame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE))
{
    DXGKRNL_PRESENT_QUEUE Queues[2] = { { 0, 0 }, { 1, 0 } };
    DXGKRNL_ADAPTER Adapter = { Queues, 2, 0x2, &Calls, SetVisibility };

    Calls = 0;
    Stopping = TRUE;
    Frame(&Adapter, &Queues[1]);
    Stopping = FALSE;
    if (Calls != 0 || Adapter.DeferredVisibleSourceMask != 0x2 || Transactions != 0 || KmdCalls != 0 || QueueHolds != 0)
    {
        printf("FAIL %s while the adapter stops: %d visibility calls, deferred sources 0x%x\n", Case, Calls,
               (unsigned)Adapter.DeferredVisibleSourceMask);
        Failures++;
    }
}

int main(void)
{
    static const struct { const char* Name; VOID (*Frame)(PDXGKRNL_ADAPTER, PDXGKRNL_PRESENT_QUEUE); } Frames[] =
    {
        { "a flip that reached the screen", LatchedFlip },
        { "a frame of the present queue", QueuedFrame },
        { "a frame from outside the present queue", OutsideQueue },
    };
    unsigned i;

    for (i = 0; i < sizeof(Frames) / sizeof(Frames[0]); i++)
    {
        Run(Frames[i].Name, Frames[i].Frame);
        RunCommit(Frames[i].Name, Frames[i].Frame);
        RunStopped(Frames[i].Name, Frames[i].Frame);
    }
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''


def wrap(name, body):
    return ('/* The caller holds a reference to the present queues and the ExecutionMutex of the queue */\n'
            'static VOID ' + name + '(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PRESENT_QUEUE Queue)\n{\n    (void)Adapter;\n'
            '    QueueHolds++;\n    ExecutionHeld++;\n' + body + '    ExecutionHeld--;\n    QueueHolds--;\n}\n\n')


def commits():
    return ('static BOOLEAN CommitDefers(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)\n{\n'
            '    DXGKARG_SETVIDPNSOURCEVISIBILITY VisArgs = { VidPnSourceId, TRUE };\n    BOOLEAN UseSetTimings = TRUE;\n\n'
            '    do\n    {\n' + deferral() + '            return FALSE;\n    } while (0);\n    return TRUE;\n}\n\n')


if len(re.findall(r'InterlockedIncrement\([^;]*PresentedFrameCount\)', source)) != 3:
    raise RuntimeError('the test does not know every place that counts a frame')

code = (fixture + extract('DxgkPresentAccountFrame') + extract('DxgkPresentGetFrameCount') +
        extract('DxgkPresentSetVisibilityIfDeferred') +
        (extract('DxgkPresentDeferVisibility') if 'DxgkPresentDeferVisibility(' in source else '') + commits() + wrap('LatchedFlip', counted('DxgkpExecuteMmioFlip')) +
        wrap('QueuedFrame', counted('DxgkpProcessPresentQueueLocked')) + harness)

with tempfile.TemporaryDirectory() as work:
    program = pathlib.Path(work) / 'first-frame-visible'
    unit = pathlib.Path(work) / 'first-frame-visible.c'
    unit.write_text(code)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-g', '-O1',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', str(unit), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
