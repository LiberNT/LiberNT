#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A started adapter of each kind takes and shows frames until it stops
# COPYRIGHT:   Copyright 2026 LiberNT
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
dxgkrnl = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'


def extract(file, name):
    match = re.search(r'^(?:static )?[A-Z_]+\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', (dxgkrnl / file).read_text(), re.M | re.S)
    if not match:
        raise RuntimeError(name + ' not found in ' + file)
    return match.group(0) + '\n'


def extract_optional(file, name):
    try:
        return extract(file, name)
    except RuntimeError:
        return ''


def queue_gate():
    """The statements of the queue worker before it takes a frame out"""
    match = re.search(r'^static NTSTATUS NTAPI\nDxgkpProcessPresentQueueLocked\(.*?\n\{\n.*?(?=^    /\* --- Dequeue the head entry)',
                      (dxgkrnl / 'present.c').read_text(), re.M | re.S)
    if not match:
        raise RuntimeError('DxgkpProcessPresentQueueLocked not found in present.c')
    return match.group(0) + '    (void)OldIrql;\n    (void)Entry;\n    (void)Status;\n    Processed++;\n    return STATUS_SUCCESS;\n}\n\n'


def start_flags():
    """The statements with which an adapter start opens the submit and present paths"""
    match = re.search(r'^    if \(DxgkAdapterStartRoleRequiresScheduler\(Role\)\)\n    \{\n'
                      r'        InterlockedExchange\(&Adapter->SubmitDmaStopping, 0\);.*?^    \}\n'
                      r'    if \(DxgkAdapterStartRoleRequiresDisplayPipeline\(Role\)\)\n        DxgkPresentResume\(Adapter\);\n',
                      (dxgkrnl / 'adapter.c').read_text(), re.M | re.S)
    if not match:
        raise RuntimeError('DxgkAdapterStart does not open the submit and present paths')
    return match.group(0)


roles = re.search(r'typedef enum _DXGK_ADAPTER_START_ROLE.*?DXGK_ADAPTER_START_ROLE;', (dxgkrnl / 'adapter_start_core.h').read_text(), re.S)
if not roles:
    raise RuntimeError('DXGK_ADAPTER_START_ROLE not found')

fixture = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char BOOLEAN;
typedef int LONG, NTSTATUS, KEVENT, KIRQL, KMUTEX;
typedef unsigned int ULONG, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef void *PVOID;
typedef void VOID;
#define TRUE 1
#define FALSE 0
#define _In_
#define ASSERT(e) assert(e)
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_DELETE_PENDING (-1)
#define STATUS_DEVICE_REMOVED (-2)
#define STATUS_THREAD_IS_TERMINATING (-3)
#define STATUS_INVALID_PARAMETER (-4)
#define NTAPI
#define PAGED_CODE() ((void)0)
#define D3DKMT_DEVICEEXECUTION_ACTIVE 1
#define PsGetCurrentThread() 0
#define PsIsThreadTerminating(t) FALSE
#define KeMemoryBarrier() ((void)0)
#define KeClearEvent(e) ((void)(*(e) = 0))
#define DxgkGpuVaInitializePageTablePool(a) ((void)(a))

typedef enum { DxgkAdapterStateStopped, DxgkAdapterStateStarted } DXGKRNL_ADAPTER_STATE;
typedef struct { BOOLEAN IsDisplayOnlyDriver; } MINIPORT_CONTEXT;
typedef struct
{
    DXGKRNL_ADAPTER_STATE State;
    MINIPORT_CONTEXT *MiniportContext;
    volatile LONG SubmitDmaStopping, VidSchStopping, PresentQueueStopping, VBlankResetActive;
    KEVENT PresentStopEvent;
    PVOID PresentQueues;
    ULONG PresentQueueCount;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { PDXGKRNL_ADAPTER Adapter; KMUTEX ExecutionMutex; } DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;
typedef struct { volatile LONG Destroying, ExecutionState; } DXGKRNL_DEVICE;
typedef struct { volatile LONG Destroying; } DXGKRNL_CONTEXT;
typedef struct { DXGKRNL_DEVICE *Device; DXGKRNL_CONTEXT *Context; } DXGKRNL_PRESENT_ENTRY, *PDXGKRNL_PRESENT_ENTRY;
typedef NTSTATUS (NTAPI *PROCESS_ROUTINE)(PVOID);

static int Processed, QueuesHeld, StopInMutexWait;

static BOOLEAN DxgkpAcquirePresentQueues(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; QueuesHeld++; return TRUE; }
static void DxgkpReleasePresentQueues(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; QueuesHeld--; }

/* A stop can begin while the worker, which already holds its queue reference, waits for the mutex */
static NTSTATUS DxgkPresentQueueCoreProcess(KMUTEX *Mutex, PROCESS_ROUTINE Routine, PVOID Context)
{
    (void)Mutex;
    if (StopInMutexWait)
        ((PDXGKRNL_PRESENT_QUEUE)Context)->Adapter->PresentQueueStopping = 1;
    return Routine(Context);
}

static LONG InterlockedExchange(volatile LONG *Target, LONG Value)
{
    LONG Previous = *Target;

    *Target = Value;
    return Previous;
}

static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Previous = *Target;

    if (Previous == Comparand)
        *Target = Exchange;
    return Previous;
}

"""

harness = r"""
static int Failures;

static void Check(const char *Kind, const char *When, NTSTATUS Status, NTSTATUS Expected)
{
    if (Status == Expected)
        return;
    printf("FAIL %s, %s: status %d instead of %d\n", Kind, When, Status, Expected);
    Failures++;
}

/* The queue worker of the source takes a synchronized frame of another adapter out once its v-blank came */
static NTSTATUS ProcessQueue(PDXGKRNL_ADAPTER Adapter)
{
    DXGKRNL_PRESENT_QUEUE Queue = { Adapter, 0 };
    int Before = Processed;
    NTSTATUS Status;

    Adapter->PresentQueues = &Queue;
    Adapter->PresentQueueCount = 1;
    Status = DxgkpProcessPresentQueue(Adapter, 0);
    assert(QueuesHeld == 0);
    assert((Status == STATUS_SUCCESS) == (Processed == Before + 1));
    Adapter->PresentQueues = NULL;
    return Status;
}

static void Test(const char *Kind, BOOLEAN DisplayOnly, ULONG Sources)
{
    MINIPORT_CONTEXT Miniport = { DisplayOnly };
    /* An adapter is created with both paths closed */
    DXGKRNL_ADAPTER Adapter = { DxgkAdapterStateStopped, &Miniport, 1, 1, 1, 0, 1, NULL, 0 };
    DXGKRNL_DEVICE Device = { 0, D3DKMT_DEVICEEXECUTION_ACTIVE };
    DXGKRNL_CONTEXT Context = { 0 };
    DXGKRNL_PRESENT_ENTRY Entry = { &Device, &Context };

    Check(Kind, "before its start", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DELETE_PENDING);
    StartAdapter(&Adapter, Sources);
    Check(Kind, "started", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_SUCCESS);
    Check(Kind, "a queued frame", ProcessQueue(&Adapter), STATUS_SUCCESS);

    Device.Destroying = 1;
    Check(Kind, "device going away", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DEVICE_REMOVED);
    Device.Destroying = 0;
    Context.Destroying = 1;
    Check(Kind, "context going away", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DEVICE_REMOVED);
    Context.Destroying = 0;

    Adapter.PresentQueueStopping = 1;
    Check(Kind, "presents stopping", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DELETE_PENDING);
    Adapter.PresentQueueStopping = 0;
    StopInMutexWait = 1;
    Check(Kind, "a queued frame whose worker waits while presents stop", ProcessQueue(&Adapter), STATUS_DELETE_PENDING);
    StopInMutexWait = 0;
    Adapter.PresentQueueStopping = 0;
    if (!DisplayOnly)
    {
        Adapter.SubmitDmaStopping = 1;
        Check(Kind, "submission stopping", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DELETE_PENDING);
        Check(Kind, "a queued frame while submission stops", ProcessQueue(&Adapter), STATUS_DELETE_PENDING);
        Adapter.SubmitDmaStopping = 0;
    }
    Check(Kind, "running again", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_SUCCESS);
    Adapter.State = DxgkAdapterStateStopped;
    Check(Kind, "stopped", DxgkpCheckPresentAdmission(&Adapter, &Entry), STATUS_DELETE_PENDING);
}

int main(void)
{
    Test("display-only adapter", TRUE, 1);
    Test("full adapter", FALSE, 1);
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
"""

core = 'adapter_start_core.c'
code = (fixture + roles.group(0) + '\n\n' + extract(core, 'DxgkAdapterStartClassifyRole') +
        extract(core, 'DxgkAdapterStartRoleRequiresScheduler') + extract(core, 'DxgkAdapterStartRoleRequiresDisplayPipeline') +
        extract('present.c', 'DxgkPresentResume') + extract_optional('present.c', 'DxgkpPresentSubmitStopping') +
        extract('present.c', 'DxgkpCheckPresentAdmission') + queue_gate() + extract('present.c', 'DxgkpProcessPresentQueue') +
        'static void StartAdapter(PDXGKRNL_ADAPTER Adapter, ULONG Sources)\n{\n'
        '    DXGK_ADAPTER_START_ROLE Role = DxgkAdapterStartClassifyRole(Adapter->MiniportContext->IsDisplayOnlyDriver, Sources);\n\n' +
        start_flags() + '    Adapter->State = DxgkAdapterStateStarted;\n}\n' + harness)

with tempfile.TemporaryDirectory() as work:
    path = pathlib.Path(work) / 'test.c'
    path.write_text(code)
    program = pathlib.Path(work) / 'test'
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', str(path), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
