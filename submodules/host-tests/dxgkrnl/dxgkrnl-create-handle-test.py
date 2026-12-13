# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a graphics object can be destroyed as soon as it has a handle
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# Two threads take turns: the second one destroys the object as soon as there is a handle. It runs
# whenever the first one releases a lock, until it is done or needs a lock that the first one holds.
# An object that was released cannot be touched any more.
PREFIX = r'''
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define CONST const
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define PAGED_CODE() ((void)0)
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define ASSERT(x) do { if (!(x)) Fail("assertion: " #x); } while (0)
#define RtlZeroMemory(p, l) memset(p, 0, l)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_PROCESS_IS_TERMINATING ((NTSTATUS)0xC000010A)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define APC_LEVEL 1
#define KeGetCurrentIrql() APC_LEVEL
#define D3DKMT_DEVICEEXECUTION_ACTIVE 1
typedef void *PVOID, *HANDLE;
typedef uint8_t BOOLEAN;
typedef uint32_t ULONG, D3DKMT_HANDLE;
typedef int32_t NTSTATUS, LONG;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static BOOLEAN IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
#define InterlockedExchange(p, v) __sync_lock_test_and_set(p, v)
#define InterlockedIncrement(p) __sync_add_and_fetch(p, 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p, 1)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap(p, c, v)

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static pthread_mutex_t Baton = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Passed = PTHREAD_COND_INITIALIZER;
static int Turn = 1, Second;
static __thread int Me = 1;
static void Pass(void)
{
    if (!Second) return;
    pthread_mutex_lock(&Baton);
    Turn = 3 - Me;
    pthread_cond_broadcast(&Passed);
    while (Turn != Me) pthread_cond_wait(&Passed, &Baton);
    pthread_mutex_unlock(&Baton);
}
typedef struct { int Owner; } FAST_MUTEX;
static void ExAcquireFastMutex(FAST_MUTEX *m)
{
    for (int i = 0; m->Owner; i++) { if (m->Owner == Me || !Second || i == 1000) Fail("waits for a lock forever"); Pass(); }
    m->Owner = Me;
}
static void ExReleaseFastMutex(FAST_MUTEX *m) { if (m->Owner != Me) Fail("releases a lock it does not hold"); m->Owner = 0; if (Me == 1) Pass(); }
#define KeWaitForSingleObject(m, ...) (ExAcquireFastMutex(m), STATUS_SUCCESS)
#define KeReleaseMutex(m, w) ExReleaseFastMutex(m)

typedef struct { int Unused; } EPROCESS, *PEPROCESS;
static EPROCESS Process;
#define PsGetCurrentProcess() (&Process)
#define PsGetProcessExitStatus(p) STATUS_PENDING
#define ObReferenceObject(p) ((void)0)
#define ObDereferenceObject(p) ((void)0)
enum { NonPagedPool };
enum { TAG_DXGK_HANDLE, TAG_DXGK_SYNC, TAG_DXGK_CAPTURE };
static int NoMemory, Live;
static PVOID New(void) { Live++; return mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Length, int Tag) { return NoMemory ? NULL : New(); }
static void ExFreePoolWithTag(PVOID p, int Tag) { Live--; mprotect(p, getpagesize(), PROT_NONE); }

enum { DxgkAdapterStateStarted = 1 };
typedef struct { BOOLEAN IsDisplayOnlyDriver; } MINIPORT_CONTEXT;
typedef struct { FAST_MUTEX AdapterMutex; LIST_ENTRY DeviceListHead; volatile LONG RundownStarted; int State; MINIPORT_CONTEXT *MiniportContext; int References; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { FAST_MUTEX ProcessMutex; LIST_ENTRY DeviceListHead; BOOLEAN HasCreatedDevice; } DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
typedef struct { PDXGKRNL_ADAPTER Adapter; PEPROCESS OwnerProcess; PDXGKRNL_PROCESS ProcessRecord; D3DKMT_HANDLE Handle; LIST_ENTRY DeviceListEntry, ProcessDeviceLink, ContextListHead, OverlayListHead; FAST_MUTEX DeviceMutex; HANDLE hMiniportDevice; volatile LONG Destroying, TeardownClaimed, ExecutionState, MiniportDestroyPending; } DXGKRNL_DEVICE, *PDXGKRNL_DEVICE;
typedef struct { PDXGKRNL_DEVICE Device; D3DKMT_HANDLE Handle; LIST_ENTRY ContextListEntry; volatile LONG Destroying, TeardownClaimed; } DXGKRNL_CONTEXT, *PDXGKRNL_CONTEXT;
typedef struct { PDXGKRNL_DEVICE Device; PEPROCESS OwnerProcess; D3DKMT_HANDLE Handle; LIST_ENTRY DeviceOverlayListEntry; volatile LONG Destroying, TeardownClaimed, MiniportDestroyPending; } DXGKRNL_OVERLAY, *PDXGKRNL_OVERLAY;
typedef struct { D3DKMT_HANDLE hDevice, hSyncObject, Handle; PDXGKRNL_DEVICE Device; PEPROCESS OwnerProcess; LIST_ENTRY ListEntry; volatile LONG Destroying, TeardownClaimed, ReferenceCount; int FenceQueue; } DXGKRNL_PAGING_QUEUE, *PDXGKRNL_PAGING_QUEUE;
typedef struct { D3DKMT_HANDLE hDevice; } D3DKMT_CREATEDEVICE, D3DKMT_DESTROYDEVICE;
typedef struct { D3DKMT_HANDLE hContext; } D3DKMT_CREATECONTEXT, D3DKMT_CREATECONTEXTVIRTUAL, D3DKMT_DESTROYCONTEXT;
typedef struct { D3DKMT_HANDLE hDevice, hOverlay; } D3DKMT_CREATEOVERLAY, D3DKMT_DESTROYOVERLAY;
typedef struct { D3DKMT_HANDLE hDevice, hPagingQueue, hSyncObject; PVOID FenceValueCPUVirtualAddress; } D3DKMT_CREATEPAGINGQUEUE, D3DDDI_DESTROYPAGINGQUEUE;
typedef struct { D3DKMT_HANDLE hSyncObject; } D3DKMT_DESTROYSYNCHRONIZATIONOBJECT;
typedef BOOLEAN (*PDXGKRNL_HANDLE_REFERENCE_ROUTINE)(PVOID);

'''

# The rest of the driver that the routines call
MIDDLE = r'''
static MINIPORT_CONTEXT Miniport;
static DXGKRNL_ADAPTER Adapter0;
static DXGKRNL_PROCESS Process0;
static PDXGKRNL_DEVICE Device0;
static FAST_MUTEX DxgkPagingQueueListLock;
static LIST_ENTRY DxgkPagingQueueListHead;
static int Fences;
static void DxgkDereferenceAdapter(PDXGKRNL_ADAPTER a) { }
static void DxgkDereferenceProcessRecord(PDXGKRNL_PROCESS p) { }
static BOOLEAN DxgkBeginDeviceLifecycleOperation(PDXGKRNL_ADAPTER a) { a->References++; return TRUE; }
static void DxgkEndDeviceLifecycleOperation(PDXGKRNL_ADAPTER a) { a->References--; }
static void DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { a->References--; }
static void DxgkDeviceBeginDestroy(PDXGKRNL_DEVICE d) { InterlockedExchange(&d->Destroying, 1); }
static BOOLEAN DxgkProcessDeviceLinkAttach(PLIST_ENTRY h, PLIST_ENTRY e, HANDLE m) { InsertTailList(h, e); return TRUE; }
static void DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { (void)d->Adapter; }
#define DxgkpDereferenceDevice DxgkDereferenceDevice
static NTSTATUS DxgkpCreateContextStream(PDXGKRNL_CONTEXT c) { return STATUS_SUCCESS; }
static void DxgkpRetainDetachedContext(PDXGKRNL_CONTEXT c) { }
static void DxgkpRetainDetachedDevice(PDXGKRNL_DEVICE d) { }
static void DxgkpRetainFailedOverlay(PDXGKRNL_OVERLAY o) { }
static void DxgkpReleaseOverlayAllocation(PVOID a) { }
static BOOLEAN DxgkpReferenceOverlay(PVOID o) { return !((PDXGKRNL_OVERLAY)o)->Destroying; }
static void DxgkpDereferenceOverlay(PDXGKRNL_OVERLAY o) { }
static void DxgkpWaitForOverlayReferences(PDXGKRNL_OVERLAY o) { }
static NTSTATUS DxgkpInvokeDestroyOverlay(PDXGKRNL_OVERLAY o) { return o->TeardownClaimed ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER; }
static void DxgkpFreeOverlay(PDXGKRNL_OVERLAY o) { ExFreePoolWithTag(o, 0); }
static NTSTATUS DxgkReferenceOwnedDeviceByHandle(D3DKMT_HANDLE h, PEPROCESS p, PDXGKRNL_ADAPTER *a, PDXGKRNL_DEVICE *d) { *a = &Adapter0; *d = Device0; return STATUS_SUCCESS; }
#define DxgkPagingFenceQueueCoreInitialize(q, v) ((void)0)
#define DxgkPagingFenceQueueCoreShutDown(q) ((void)0)
static void DxgkDestroySynchronizationObject(D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *s) { if (s->hSyncObject != 77) Fail("wrong fence"); Fences--; }
'''

AFTER_HANDLES = r'''
static NTSTATUS DxgkpDestroyDetachedDevice(PDXGKRNL_DEVICE d)
{
    ASSERT(d->TeardownClaimed);
    d->Destroying = 1;
    DxgkRemoveDeviceHandleObject(d);
    ExAcquireFastMutex(&Process0.ProcessMutex);
    if (d->ProcessDeviceLink.Flink) RemoveEntryList(&d->ProcessDeviceLink);
    ExReleaseFastMutex(&Process0.ProcessMutex);
    ExFreePoolWithTag(d, 0);
    return STATUS_SUCCESS;
}
static NTSTATUS DxgkpDestroyContextNoLock(PDXGKRNL_CONTEXT c) { ASSERT(c->TeardownClaimed); DxgkRemoveContextHandleObject(c); ExFreePoolWithTag(c, 0); return STATUS_SUCCESS; }
'''

MAIN = r'''
static D3DKMT_HANDLE Made, Seen;
static PLIST_ENTRY List;
static int Objects;
static PDXGKRNL_DEVICE NewDevice(void)
{
    PDXGKRNL_DEVICE d = New();
    d->Adapter = &Adapter0; d->OwnerProcess = &Process; d->ProcessRecord = &Process0; d->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    InitializeListHead(&d->DeviceListEntry); InitializeListHead(&d->ContextListHead); InitializeListHead(&d->OverlayListHead);
    return d;
}
static NTSTATUS MakeDevice(void) { D3DKMT_CREATEDEVICE c = {0}; List = &Adapter0.DeviceListHead; NTSTATUS s = CreateDevice(NewDevice(), &Adapter0, &c); Made = c.hDevice; return s; }
static PDXGKRNL_CONTEXT NewContext(void) { PDXGKRNL_CONTEXT c = New(); c->Device = Device0; InitializeListHead(&c->ContextListEntry); List = &Device0->ContextListHead; return c; }
static NTSTATUS MakeContext(void) { D3DKMT_CREATECONTEXT c = {0}; NTSTATUS s = CreateContext(Device0, NewContext(), &Adapter0, &c); Made = c.hContext; return s; }
static NTSTATUS MakeVirtual(void) { D3DKMT_CREATECONTEXTVIRTUAL c = {0}; NTSTATUS s = CreateVirtual(Device0, NewContext(), &Adapter0, &c); Made = c.hContext; return s; }
static NTSTATUS MakeOverlay(void)
{
    D3DKMT_CREATEOVERLAY c = {0};
    PDXGKRNL_OVERLAY o = New();
    o->Device = Device0; o->OwnerProcess = &Process; InitializeListHead(&o->DeviceOverlayListEntry);
    List = &Device0->OverlayListHead;
    NTSTATUS s = CreateOverlay(Device0, o, &Adapter0, &c);
    Made = c.hOverlay;
    return s;
}
static NTSTATUS MakeQueue(void)
{
    D3DKMT_CREATEPAGINGQUEUE c = {0};
    List = &DxgkPagingQueueListHead;
    Fences = 1;
    NTSTATUS s = CreateQueue(Device0, New(), &Adapter0, &c);
    Made = c.hPagingQueue;
    if (s == STATUS_SUCCESS && c.hSyncObject != 77) Fail("the fence of the queue is not returned");
    return s;
}
static NTSTATUS EndDevice(D3DKMT_HANDLE h) { D3DKMT_DESTROYDEVICE d = {h}; return DxgkDestroyDevice(&d); }
static NTSTATUS EndContext(D3DKMT_HANDLE h) { D3DKMT_DESTROYCONTEXT d = {h}; return DxgkDestroyContext(&d); }
static NTSTATUS EndOverlay(D3DKMT_HANDLE h) { D3DKMT_DESTROYOVERLAY d = {.hOverlay = h}; return DxgkDestroyOverlay(&d); }
static NTSTATUS EndQueue(D3DKMT_HANDLE h) { D3DDDI_DESTROYPAGINGQUEUE d = {.hPagingQueue = h}; return DxgkDestroyPagingQueue(&d); }

static NTSTATUS (*Make)(void), (*End)(D3DKMT_HANDLE);
static D3DKMT_HANDLE First(void) { return IsListEmpty(&DxgkHandleTableHead) ? 0 : CONTAINING_RECORD(DxgkHandleTableHead.Flink, DXGKRNL_HANDLE_ENTRY, ListEntry)->Handle; }
/* Nothing is left of the object, and no lock is held */
static int Gone(void) { return Live == Objects && !First() && (List == &Adapter0.DeviceListHead || IsListEmpty(List)) && IsListEmpty(&Adapter0.DeviceListHead) && IsListEmpty(&Process0.DeviceListHead) && !Fences && !Adapter0.References && !Adapter0.AdapterMutex.Owner && !Process0.ProcessMutex.Owner && !Device0->DeviceMutex.Owner && !DxgkPagingQueueListLock.Owner; }
static int Plain(void)
{
    if (Make() != STATUS_SUCCESS || !Made || Made != First() || IsListEmpty(List) || List->Flink != List->Blink) return 0;
    return End(Made) == STATUS_SUCCESS && Gone();
}
static void *Destroyer(void *Unused)
{
    Me = 2;
    pthread_mutex_lock(&Baton);
    while (Turn != Me) pthread_cond_wait(&Passed, &Baton);
    pthread_mutex_unlock(&Baton);
    while (!(Seen = First())) Pass();
    if (End(Seen) != STATUS_SUCCESS) Fail("the object cannot be destroyed");
    pthread_mutex_lock(&Baton);
    Second = 0; Turn = 1;
    pthread_cond_broadcast(&Passed);
    pthread_mutex_unlock(&Baton);
    return NULL;
}
static int AtOnce(void)
{
    pthread_t Thread;
    Second = 1;
    pthread_create(&Thread, NULL, Destroyer, NULL);
    NTSTATUS s = Make();
    while (Second) Pass();
    if (s != STATUS_SUCCESS || !Made || Made != Seen) Fail("the handle is not returned");
    return Gone();
}
static int NoHandle(void) { NoMemory = 1; return Make() == STATUS_INSUFFICIENT_RESOURCES && !Made && Gone(); }
static int Late(void)
{
    if (Make == MakeDevice) Adapter0.State = 0; else Device0->Destroying = 1;
    return !NT_SUCCESS(Make()) && !Made && Gone();
}

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, const char *When, int (*Test)(void))
{
    int Status = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        Adapter0.State = DxgkAdapterStateStarted;
        Adapter0.MiniportContext = &Miniport;
        InitializeListHead(&Adapter0.DeviceListHead); InitializeListHead(&Process0.DeviceListHead);
        InitializeListHead(&DxgkHandleTableHead); InitializeListHead(&DxgkPagingQueueListHead);
        for (int i = 0; i < DXGKP_HANDLE_HASH_BUCKETS; i++) InitializeListHead(&DxgkHandleHashHeads[i]);
        DxgkHandleTableInitialized = TRUE;
        Device0 = NewDevice();
        Objects = Live;
        alarm(10);
        _exit(Test() ? 0 : 1);
    }
    Status = WaitForCase(Child);
    Cases++;
    if (!Status) return;
    Failures++;
    printf("FAIL %s: %s%s\n", What, When, WIFSIGNALED(Status) || WEXITSTATUS(Status) > 1 ? " (uses the object after it was released)" : "");
}
int main(void)
{
    static const struct { const char *Name; NTSTATUS (*Make)(void), (*End)(D3DKMT_HANDLE); } Kinds[] = {
        {"device", MakeDevice, EndDevice}, {"context", MakeContext, EndContext}, {"virtual context", MakeVirtual, EndContext},
        {"overlay", MakeOverlay, EndOverlay}, {"paging queue", MakeQueue, EndQueue}};
    for (int i = 0; i < 5; i++)
    {
        Make = Kinds[i].Make; End = Kinds[i].End;
        Case(Kinds[i].Name, "create and destroy", Plain);
        Case(Kinds[i].Name, "destroy as soon as there is a handle", AtOnce);
        Case(Kinds[i].Name, "no memory for the handle", NoHandle);
        Case(Kinds[i].Name, "its owner goes away", Late);
    }
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/directx/dxgkrnl'


def read(name):
    return (folder / name).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name):
    return 'static ' + re.search(r'(?m)^(?:static )?(\w[\w ]*\n(?:NTAPI\n)?' + name + r'\([^;{]*?\)\n\{.*?^\}\n)', source, re.S).group(1)


def tail(source, name, anchor, head):
    # The part of a create routine that makes the object known
    text = function(source, name)
    return head + '\n' + text[text.rindex(anchor) + len(anchor):]


handles, context, overlay, d3dkmt = read('handles.c'), read('context.c'), read('overlay.c'), read('d3dkmt.c')
types = read('handles.h')
code = [PREFIX, re.search(r'typedef enum _DXGKRNL_HANDLE_TYPE\n\{.*?\} DXGKRNL_HANDLE_TYPE[^;]*;', types, re.S).group(0)]
code += [handles[handles.index('#define DXGKP_HANDLE_TYPE_SHIFT'):handles.index('static ULONG\nDxgkpHandleTypeBits')], MIDDLE]
code += [function(handles, n) for n in (
    'DxgkpHandleTypeBits', 'DxgkpHandleType', 'DxgkpHandleHashHead', 'DxgkpFindHandleLocked', 'DxgkpUnlinkHandleLocked', 'DxgkpAllocateHandleLocked',
    'DxgkpCreateHandle', 'DxgkTryClaimTeardown', 'DxgkpValidateHandleEntry', 'DxgkpFreeHandleEntry', 'DxgkpRemoveObjectHandle', 'DxgkCreateDeviceHandle',
    'DxgkDetachDeviceHandle', 'DxgkCreateContextHandle', 'DxgkCreateOwnedHandle', 'DxgkReferenceOwnedHandle', 'DxgkDetachOwnedHandle',
    'DxgkRemoveOwnedHandleObject', 'DxgkRemoveDeviceHandleObject', 'DxgkRemoveContextHandleObject', 'DxgkDetachContextHandle')]
code += [AFTER_HANDLES]
code += [function(context, n) for n in ('DxgkpDetachOwnedContextByHandle', 'DxgkpDetachOwnedDeviceByHandle', 'DxgkpRollbackCreatedContext', 'DxgkDestroyContext', 'DxgkDestroyDevice')]
code += [function(overlay, 'DxgkDestroyOverlay'), function(d3dkmt, 'DxgkpDereferencePagingQueue'), function(d3dkmt, 'DxgkDestroyPagingQueue')]
local = '    NTSTATUS Status; BOOLEAN KmdTransactionStarted = TRUE; Adapter->References++;'
code += [
    tail(context, 'DxgkpCreateDevice', '        return STATUS_NOT_SUPPORTED;\n    }\n',
         'static NTSTATUS CreateDevice(PDXGKRNL_DEVICE Device, PDXGKRNL_ADAPTER Adapter, D3DKMT_CREATEDEVICE *pCreateDevice)\n{\n    DxgkBeginDeviceLifecycleOperation(Adapter);\n' + local),
    tail(context, 'DxgkpCreateContextCaptured', 'DxgkpCreateContextStream(Context);\n',
         'static NTSTATUS CreateContext(PDXGKRNL_DEVICE Device, PDXGKRNL_CONTEXT Context, PDXGKRNL_ADAPTER Adapter, D3DKMT_CREATECONTEXT *pCreateContext)\n{\n' + local + ' Status = STATUS_SUCCESS;'),
    tail(context, 'DxgkCreateContextVirtual', 'DxgkpCreateContextStream(Context);\n',
         'static NTSTATUS CreateVirtual(PDXGKRNL_DEVICE Device, PDXGKRNL_CONTEXT Context, PDXGKRNL_ADAPTER Adapter, D3DKMT_CREATECONTEXTVIRTUAL *pCreateContext)\n{\n' + local + ' Status = STATUS_SUCCESS;'),
    tail(overlay, 'DxgkCreateOverlayWithAccessMode', '    Overlay->hMiniportOverlay = Args.hOverlay;\n',
         'static NTSTATUS CreateOverlay(PDXGKRNL_DEVICE Device, PDXGKRNL_OVERLAY Overlay, PDXGKRNL_ADAPTER Adapter, D3DKMT_CREATEOVERLAY *Data)\n{\n    NTSTATUS Status, DestroyStatus; PVOID CapturedPrivateData = NULL, Allocation = NULL;'),
    tail(d3dkmt, 'DxgkCreatePagingQueue', '    RtlZeroMemory(Queue, sizeof(*Queue));\n',
         'static NTSTATUS CreateQueue(PDXGKRNL_DEVICE Device, PDXGKRNL_PAGING_QUEUE Queue, PDXGKRNL_ADAPTER Adapter, D3DKMT_CREATEPAGINGQUEUE *pData)\n{\n'
         '    NTSTATUS Status; struct { D3DKMT_HANDLE hSyncObject; struct { struct { PVOID FenceValueCPUVirtualAddress; } MonitoredFence; } Info; } CreateSync = {77};'),
    MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path), '-lpthread'], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
