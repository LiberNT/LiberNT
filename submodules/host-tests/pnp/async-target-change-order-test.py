# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Asynchronous target device change reports are delivered one at a time, in the order they were made
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/io/pnpmgr/pnpnotif.c').read_text()


def function(name):
    match = re.search(r'\n((?:static\s+)?[A-Z_]+\s*\n(?:NTAPI\s*\n)?' + name + r'\()', source)
    if not match:
        raise SystemExit('missing ' + name)
    start = match.start(1)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def block(begin, end_marker):
    start = source.index(begin)
    return source[start:source.index(end_marker, start) + len(end_marker)]


types = block('typedef struct _IOP_ASYNC_TARGET_CHANGE', '} IOP_ASYNC_TARGET_CHANGE, *PIOP_ASYNC_TARGET_CHANGE;')
globals_ = ''
if 'IopAsyncTargetChangeList' in source:
    globals_ = block('static LIST_ENTRY IopAsyncTargetChangeList', 'static WORK_QUEUE_ITEM IopAsyncTargetChangeItem;')
worker = function('IopReportTargetDeviceChangeAsyncWorker')
report = function('IoReportTargetDeviceChangeAsynchronous')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
typedef long NTSTATUS; typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PKIRQL; typedef unsigned short USHORT, WCHAR;
typedef unsigned int ULONG; typedef void VOID, *PVOID; typedef unsigned long long KSPIN_LOCK, *PKSPIN_LOCK;
typedef struct _GUID { unsigned int a; unsigned short b, c; unsigned char d[8]; } GUID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _DEVICE_OBJECT { int Dummy; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef VOID (*PDEVICE_CHANGE_COMPLETE_CALLBACK)(PVOID);
typedef VOID (*PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct _WORK_QUEUE_ITEM { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM;
typedef struct _TARGET_DEVICE_CUSTOM_NOTIFICATION { USHORT Version, Size; GUID Event; PVOID FileObject; long NameBufferOffset; UCHAR CustomDataBuffer[1]; } TARGET_DEVICE_CUSTOM_NOTIFICATION, *PTARGET_DEVICE_CUSTOM_NOTIFICATION;
#define NTAPI
#define _In_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define DISPATCH_LEVEL 2
#define PASSIVE_LEVEL 0
#define NonPagedPool 0
#define DelayedWorkQueue 1
#define TAG_PNP_NOTIFY 0
#define PAGED_CODE()
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define FIELD_OFFSET(t, f) ((long)offsetof(t, f))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
static int Failures;
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); Failures++; } } while (0)
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Blink = h->Blink; e->Flink = h; h->Blink->Flink = e; h->Blink = e; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; h->Flink = e->Flink; e->Flink->Blink = h; return e; }
static KIRQL CurrentIrql;
static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
static void KeAcquireSpinLock(PKSPIN_LOCK l, PKIRQL o) { ASSERT(*l == 0); *l = 1; *o = CurrentIrql; }
static void KeReleaseSpinLock(PKSPIN_LOCK l, KIRQL o) { ASSERT(*l == 1); *l = 0; (void)o; }
static PVOID ExAllocatePoolZero(int t, size_t n, int g) { (void)t; (void)g; return calloc(1, n); }
static void ExFreePoolWithTag(PVOID p, int g) { (void)g; free(p); }
static void ObReferenceObject(PVOID o) { (void)o; }
static void ObDereferenceObject(PVOID o) { (void)o; }
static void RtlCopyMemory(PVOID d, const void *s, size_t n) { memcpy(d, s, n); }
static WORK_QUEUE_ITEM *Queued[8];
static int QueuedCount;
static void ExInitializeWorkItem(WORK_QUEUE_ITEM *i, PWORKER_THREAD_ROUTINE r, PVOID p) { i->WorkerRoutine = r; i->Parameter = p; }
static void ExQueueWorkItem(WORK_QUEUE_ITEM *i, int q) { (void)q; Queued[QueuedCount++] = i; }
static unsigned int Delivered[8];
static int DeliveredCount;
'''

stubs = r'''
/* Delivery records the order of the reports instead of notifying */
static
VOID
IopDeliverAsyncTargetChange(
    _In_ PIOP_ASYNC_TARGET_CHANGE Async)
{
    Delivered[DeliveredCount++] = Async->Notification.Event.a;
    ExFreePoolWithTag(Async, TAG_PNP_NOTIFY);
}
'''

main = r'''
int main(void)
{
    DEVICE_OBJECT Pdo;
    TARGET_DEVICE_CUSTOM_NOTIFICATION Notification = { 1, sizeof(TARGET_DEVICE_CUSTOM_NOTIFICATION) };
    unsigned int Event;
    int Run;

    for (Event = 1; Event <= 3; Event++)
    {
        Notification.Event.a = Event;
        ASSERT(IoReportTargetDeviceChangeAsynchronous(&Pdo, &Notification, NULL, NULL) == STATUS_SUCCESS);
    }
    if (QueuedCount != 1)
    {
        printf("%d work items queued for three reports, expected one\n", QueuedCount);
        Failures++;
    }
    for (Run = 0; Run < QueuedCount; Run++)
        Queued[Run]->WorkerRoutine(Queued[Run]->Parameter);
    if (DeliveredCount != 3)
    {
        printf("%d reports delivered, expected 3\n", DeliveredCount);
        Failures++;
    }
    for (Run = 0; Run < DeliveredCount; Run++)
    {
        if (Delivered[Run] != (unsigned int)Run + 1)
        {
            printf("report %u delivered at position %d\n", Delivered[Run], Run);
            Failures++;
        }
    }

    /* A report made once the worker has drained the list starts it again */
    QueuedCount = 0;
    Notification.Event.a = 4;
    ASSERT(IoReportTargetDeviceChangeAsynchronous(&Pdo, &Notification, NULL, NULL) == STATUS_SUCCESS);
    if (QueuedCount != 1)
    {
        printf("%d work items queued for a later report, expected one\n", QueuedCount);
        Failures++;
    }
    for (Run = 0; Run < QueuedCount; Run++)
        Queued[Run]->WorkerRoutine(Queued[Run]->Parameter);
    if (DeliveredCount != 4 || Delivered[3] != 4)
    {
        printf("the later report was not delivered\n");
        Failures++;
    }
    printf("%s (%d failures)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

program = fixture + types + '\n' + globals_ + '\n'
if 'IopDeliverAsyncTargetChange' in source:
    program += stubs + worker + '\n'
else:
    # A source whose worker delivers one report per work item: the worker records it the same way
    program += '''
VOID NTAPI IopReportTargetDeviceChangeAsyncWorker(PVOID Context)
{
    PIOP_ASYNC_TARGET_CHANGE Async = Context;
    Delivered[DeliveredCount++] = Async->Notification.Event.a;
    ExFreePoolWithTag(Async, TAG_PNP_NOTIFY);
}
'''
program += report + main
with tempfile.TemporaryDirectory() as work:
    src = pathlib.Path(work) / 'test.c'
    exe = pathlib.Path(work) / 'test'
    src.write_text(program)
    subprocess.run([args.cc, '-std=c11', '-Wno-unused-function', '-o', str(exe), str(src)], check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
