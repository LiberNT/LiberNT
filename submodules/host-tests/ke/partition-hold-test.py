# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a hold on the writes of a partition and its timeout end together
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# A request that is completed belongs to nobody here any more: its page cannot be touched
PREFIX = r'''
#include <errno.h>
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
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) Fail("assertion"); } while (0)
#define WARN(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_DEVICE_DOES_NOT_EXIST ((NTSTATUS)0xC00000C0)
#define IO_NO_INCREMENT 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define PARTMGR_HOLD_TIMEOUT_SECONDS 20
typedef void *PVOID;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS, LONG;
typedef int64_t LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static BOOLEAN IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; h->Flink = e->Flink; e->Flink->Blink = h; return e; }
typedef struct { int Set; } KEVENT, *PKEVENT;
typedef int KSPIN_LOCK;
typedef struct _KDPC { PVOID Context; int Queued; } KDPC, *PKDPC;
typedef struct { int Armed, Signaled; PKDPC Dpc; LONGLONG Due; } KTIMER, *PKTIMER;
typedef struct { void (*Routine)(PVOID); PVOID Context; int Queued; } WORK_QUEUE_ITEM;
typedef struct { struct { struct { ULONG InputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
enum { KernelMode, UserMode };
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; struct { NTSTATUS Status; uintptr_t Information; } IoStatus; int RequestorMode, Pending; struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { int References; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; int DeviceName; KSPIN_LOCK HoldLock; PIRP HoldIrp; LIST_ENTRY HeldWrites; KTIMER HoldTimer; KDPC HoldDpc; WORK_QUEUE_ITEM HoldWorkItem; } PARTITION_EXTENSION, *PPARTITION_EXTENSION;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static DEVICE_OBJECT Device;
static PARTITION_EXTENSION Extension = {&Device};
static PIRP Hold[2], Write;
static int Done[2], WriteSent, WriteFailed;
static NTSTATUS Result[2];
static KIRQL Irql;
/* Another processor gets the lock first once it was released ReleaseAt times */
static int Releases, ReleaseAt;
static void (*Other)(void);
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *o) { if (*l) Fail("spin lock"); *l = 1; *o = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL o)
{
    if (!*l) Fail("spin lock");
    *l = 0; Irql = o;
    if (Other && ++Releases == ReleaseAt) { void (*Run)(void) = Other; Other = NULL; Run(); }
}
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoMarkIrpPending(i) ((i)->Pending = 1)
static PIRP NewIrp(void)
{
    PIRP i = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return i;
}
static void IoCompleteRequest(PIRP i, int Boost)
{
    int n = i == Hold[1];
    if (Irql != PASSIVE_LEVEL) Fail("completes a request under the lock");
    if (i != Hold[n] || Done[n]++) Fail("the request is completed twice");
    Result[n] = i->IoStatus.Status;
    mprotect(i, getpagesize(), PROT_NONE);
}
static void PartMgrFailIrp(PIRP i, NTSTATUS s) { WriteFailed++; }
static void PartMgrReadWrite(PDEVICE_OBJECT d, PIRP i) { WriteSent++; }
static void KeInitializeSpinLock(KSPIN_LOCK *l) { *l = 0; }
static void KeInitializeTimer(PKTIMER t) { memset(t, 0, sizeof(*t)); }
#define KeInitializeDpc(d, r, c) ((d)->Context = (c))
#define ExInitializeWorkItem(w, r, c) ((w)->Routine = (r), (w)->Context = (c))
static BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER Due, PKDPC d) { t->Armed = 1; t->Signaled = 0; t->Dpc = d; t->Due = Due.QuadPart; d->Queued = 0; return FALSE; }
static BOOLEAN KeCancelTimer(PKTIMER t) { BOOLEAN r = t->Armed; t->Armed = 0; return r; }
static BOOLEAN KeReadStateTimer(PKTIMER t) { return t->Signaled; }
static LONG KeSetEvent(PKEVENT e, int Boost, BOOLEAN Wait) { return e->Set++; }
enum { DelayedWorkQueue };
static void ExQueueWorkItem(WORK_QUEUE_ITEM *w, int q) { if (w->Queued++) Fail("the work item is queued twice"); }
static void ObReferenceObject(PDEVICE_OBJECT d) { d->References++; }
static void ObDereferenceObject(PDEVICE_OBJECT d) { d->References--; }
'''

MAIN = r'''
static KEVENT Event;
static PKEVENT EventPointer = &Event;
static NTSTATUS Start(int n)
{
    Hold[n] = NewIrp();
    Hold[n]->AssociatedIrp.SystemBuffer = &EventPointer;
    Hold[n]->Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(PKEVENT);
    return PartitionHoldWrites(&Extension, Hold[n]);
}
static BOOLEAN Release(void) { return PartitionReleaseHold(&Extension, STATUS_SUCCESS, FALSE EXTRA); }
static void ReleaseNow(void) { if (!Release()) Fail("nothing to release"); }
static void StartSecond(void) { if (Start(1) != STATUS_PENDING) Fail("the second hold is refused"); }
/* The timer expires and its DPC queues the work item */
static void Expire(void)
{
    if (!Extension.HoldTimer.Armed) Fail("the timeout of the hold is gone");
    Extension.HoldTimer.Armed = 0; Extension.HoldTimer.Signaled = 1;
    Irql = DISPATCH_LEVEL; PartitionHoldTimeoutDpc(&Extension.HoldDpc, &Extension, NULL, NULL); Irql = PASSIVE_LEVEL;
}
static void Work(void) { if (Extension.HoldWorkItem.Queued--) Extension.HoldWorkItem.Routine(Extension.HoldWorkItem.Context); }
static int Ended(int n, NTSTATUS s) { return Done[n] == 1 && Result[n] == s; }
static int Quiet(void) { return !Extension.HoldTimer.Armed && !Device.References && !Extension.HoldIrp && !Extension.HoldLock; }
static int HoldAndWrite(void) { Write = NewIrp(); return Start(0) == STATUS_PENDING && Event.Set == 1 && PartitionQueueHeldWrite(&Extension, Write) && Extension.HoldTimer.Due == -200000000; }
static int Plain(void) { return HoldAndWrite() && Release() && Ended(0, STATUS_SUCCESS) && WriteSent == 1 && Quiet() && !Release(); }
static int NoHold(void) { Write = NewIrp(); return !PartitionQueueHeldWrite(&Extension, Write) && !Release() && Quiet(); }
static int Busy(void) { return Start(0) == STATUS_PENDING && Start(1) == STATUS_DEVICE_BUSY && !Done[0] && !Done[1] && Extension.HoldIrp == Hold[0]; }
static int Timeout(void) { if (!HoldAndWrite()) return 0; Expire(); Work(); return Ended(0, STATUS_IO_TIMEOUT) && WriteSent == 1 && Quiet(); }
static int Removed(void) { return HoldAndWrite() && PartitionReleaseHold(&Extension, STATUS_DEVICE_DOES_NOT_EXIST, TRUE EXTRA) && Ended(0, STATUS_DEVICE_DOES_NOT_EXIST) && WriteFailed == 1 && Quiet(); }
static int EndsAtOnce(void)
{
    Other = ReleaseNow; ReleaseAt = 1;
    if (Start(0) != STATUS_PENDING || !Ended(0, STATUS_SUCCESS)) return 0;
    if (Extension.HoldTimer.Armed) Fail("a timer runs without a hold");
    return Event.Set == 1 && Quiet();
}
static int NextKeepsTimeout(void)
{
    if (Start(0) != STATUS_PENDING) return 0;
    Other = StartSecond; ReleaseAt = 1;
    if (!Release() || Done[1]) return 0;
    Expire(); Work();
    return Ended(0, STATUS_SUCCESS) && Ended(1, STATUS_IO_TIMEOUT) && Quiet();
}
static int LateWork(void)
{
    if (Start(0) != STATUS_PENDING) return 0;
    Expire(); ReleaseNow(); StartSecond(); Work();
    if (Done[1]) Fail("the timeout of the first hold ends the second");
    return Ended(0, STATUS_SUCCESS) && Extension.HoldTimer.Armed && Release() && Ended(1, STATUS_SUCCESS) && Quiet();
}
static int LateWorkAlone(void) { if (Start(0) != STATUS_PENDING) return 0; Expire(); ReleaseNow(); Work(); return Ended(0, STATUS_SUCCESS) && Quiet(); }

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
static void Case(const char *What, int (*Test)(void))
{
    int Status = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { PartitionInitializeHold(&Extension); _exit(Test() ? 0 : 1); }
    Status = WaitForCase(Child);
    Cases++;
    if (!Status) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Status) || WEXITSTATUS(Status) > 1 ? " (uses the request after it was completed)" : "");
}
int main(void)
{
    Case("hold, write and release", Plain);
    Case("no hold", NoHold);
    Case("second hold while one runs", Busy);
    Case("hold that times out", Timeout);
    Case("hold of a partition that goes away", Removed);
    Case("hold that is released at once", EndsAtOnce);
    Case("next hold while the last one is released", NextKeepsTimeout);
    Case("timeout that comes too late, with a next hold", LateWork);
    Case("timeout that comes too late", LateWorkAlone);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

source = (options.root / 'drivers/storage/partmgr/partition.c').read_text(errors='replace').replace('\r\n', '\n')


def function(result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX, function('BOOLEAN', 'PartitionReleaseHold'), function('void', 'PartitionHoldTimeoutWorker'), function('void', 'PartitionHoldTimeoutDpc'),
        function('void', 'PartitionInitializeHold'), function('BOOLEAN', 'PartitionQueueHeldWrite'), function('NTSTATUS', 'PartitionHoldWrites')]
# PartitionReleaseHold is told when the timeout ends the hold
code += ['#define EXTRA ' + (', FALSE' if 'BOOLEAN OnTimeout' in code[1] else ''), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
