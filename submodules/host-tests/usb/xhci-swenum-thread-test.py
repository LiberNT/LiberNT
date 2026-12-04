#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     xHCI deferred SET_ADDRESS work completes while the system delayed work queue is saturated
# COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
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
source = (pathlib.Path(args.root) / 'drivers/usb/usbxhci/usbxhci.c').read_text()


def extract(pattern, what):
    match = re.search(pattern, source)
    if not match:
        raise RuntimeError(what + ' not found in usbxhci.c')
    return match.group(0)


work = extract(r'(?ms)^typedef struct _XHCI_SWENUM_WORK \{.*?\} XHCI_SWENUM_WORK, \*PXHCI_SWENUM_WORK;\n',
               'XHCI_SWENUM_WORK')
functions = ''
for prototype in (r'static VOID NTAPI\nXHCI_SwEnumWorkThread\(',
                  r'static MPSTATUS\nXHCI_StartSwEnumWorkThread\(',
                  r'static VOID\nXHCI_StopSwEnumWorkThread\(',
                  r'static VOID\nXHCI_QueueSwEnumWork\('):
    functions += extract(r'(?ms)^' + prototype + r'.*?^\}\n', prototype.split('\\n')[-1]) + '\n'

fixture = r'''
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef unsigned int ULONG;
typedef int LONG, NTSTATUS, MPSTATUS;
typedef void VOID, *PVOID, *HANDLE;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define PASSIVE_LEVEL 0
#define MP_STATUS_SUCCESS 0
#define MP_STATUS_NO_RESOURCES 3
#define STATUS_SUCCESS 0
#define NT_SUCCESS(s) ((s) >= 0)
#define SYNCHRONIZE 0x100000
#define THREAD_ALL_ACCESS 0x1fffff
#define Executive 0
#define KernelMode 0
#define IO_NO_INCREMENT 0
#define DPRINT1(...) ((void)0)
#define ASSERT(e) do { if (!(e)) { printf("assertion failed: %s (line %d)\n", #e, __LINE__); exit(2); } } while (0)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#include <stddef.h>

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY H) { H->Flink = H->Blink = H; }
static BOOLEAN IsListEmpty(PLIST_ENTRY H) { return H->Flink == H; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Flink = H; E->Blink = H->Blink; H->Blink->Flink = E; H->Blink = E; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY H) { PLIST_ENTRY E = H->Flink; H->Flink = E->Flink; E->Flink->Blink = H; return E; }

typedef pthread_mutex_t KSPIN_LOCK;
static void KeInitializeSpinLock(KSPIN_LOCK *L) { pthread_mutex_init(L, NULL); }
static void KeAcquireSpinLock(KSPIN_LOCK *L, KIRQL *Old) { pthread_mutex_lock(L); *Old = 0; }
static void KeReleaseSpinLock(KSPIN_LOCK *L, KIRQL Old) { (void)Old; pthread_mutex_unlock(L); }
static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }

enum { ObjectEvent = 1, ObjectThread = 2 };
typedef enum { NotificationEvent, SynchronizationEvent } EVENT_TYPE;
typedef struct { int Kind; pthread_mutex_t Mutex; pthread_cond_t Cond; int Signaled; EVENT_TYPE Type; } KEVENT, *PKEVENT;
typedef struct { int Kind; pthread_t Thread; } KTHREAD, *PKTHREAD;
static void KeInitializeEvent(PKEVENT E, EVENT_TYPE Type, BOOLEAN State)
{
    E->Kind = ObjectEvent; E->Type = Type; E->Signaled = State;
    pthread_mutex_init(&E->Mutex, NULL); pthread_cond_init(&E->Cond, NULL);
}
static LONG KeSetEvent(PKEVENT E, LONG Increment, BOOLEAN Wait)
{
    (void)Increment; (void)Wait;
    pthread_mutex_lock(&E->Mutex); E->Signaled = 1; pthread_cond_broadcast(&E->Cond); pthread_mutex_unlock(&E->Mutex);
    return 0;
}
static int WaitEvent(PKEVENT E, int Milliseconds)
{
    struct timespec Deadline;
    int Result = 1;
    clock_gettime(CLOCK_REALTIME, &Deadline);
    Deadline.tv_sec += Milliseconds / 1000;
    Deadline.tv_nsec += (long)(Milliseconds % 1000) * 1000000L;
    if (Deadline.tv_nsec >= 1000000000L) { Deadline.tv_sec++; Deadline.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&E->Mutex);
    while (!E->Signaled && Result)
        Result = pthread_cond_timedwait(&E->Cond, &E->Mutex, &Deadline) == 0;
    Result = E->Signaled;
    if (Result && E->Type == SynchronizationEvent) E->Signaled = 0;
    pthread_mutex_unlock(&E->Mutex);
    return Result;
}
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    if (*(int *)Object == ObjectThread) { pthread_join(((PKTHREAD)Object)->Thread, NULL); return 0; }
    WaitEvent(Object, 1000000);
    return 0;
}

typedef void (NTAPI *PKSTART_ROUTINE)(PVOID);
typedef PKSTART_ROUTINE PWORKER_THREAD_ROUTINE;
typedef struct { PKSTART_ROUTINE Routine; PVOID Context; } START;
static void *ThreadStart(void *P) { START S = *(START *)P; free(P); S.Routine(S.Context); return NULL; }
static NTSTATUS PsCreateSystemThread(HANDLE *Handle, ULONG Access, PVOID A, PVOID B, PVOID C, PKSTART_ROUTINE Routine, PVOID Context)
{
    PKTHREAD T = calloc(1, sizeof(*T));
    START *S = malloc(sizeof(*S));
    (void)Access; (void)A; (void)B; (void)C;
    T->Kind = ObjectThread; S->Routine = Routine; S->Context = Context;
    pthread_create(&T->Thread, NULL, ThreadStart, S);
    *Handle = T;
    return STATUS_SUCCESS;
}
static void *PsThreadType_;
#define PsThreadType (&PsThreadType_)
static NTSTATUS ObReferenceObjectByHandle(HANDLE H, ULONG Access, PVOID Type, int Mode, PVOID *Object, PVOID Info)
{ (void)Access; (void)Type; (void)Mode; (void)Info; *Object = H; return STATUS_SUCCESS; }
static void ObDereferenceObject(PVOID Object) { free(Object); }
static void ZwClose(HANDLE H) { (void)H; }
static void PsTerminateSystemThread(NTSTATUS Status) { (void)Status; pthread_exit(NULL); }

typedef struct { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
#define ExInitializeWorkItem(I, R, P) ((I)->WorkerRoutine = (R), (I)->Parameter = (P), (I)->List.Flink = NULL)
typedef enum { CriticalWorkQueue, DelayedWorkQueue } WORK_QUEUE_TYPE;
static volatile LONG SystemQueueUses;
static void ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type) { (void)Item; (void)Type; InterlockedIncrement(&SystemQueueUses); }

typedef struct { int Unused; } USBPORT_ENDPOINT_PROPERTIES;
typedef struct _XHCI_TRANSFER *PXHCI_TRANSFER;
typedef struct _XHCI_ENDPOINT *PXHCI_ENDPOINT;
typedef struct _XHCI_EXTENSION {
    volatile LONG SwEnumWorkerCount;
    KSPIN_LOCK SwEnumWorkLock;
    LIST_ENTRY SwEnumWorkList;
    KEVENT SwEnumWorkEvent;
    PKTHREAD SwEnumWorkThread;
    BOOLEAN SwEnumWorkStop;
} XHCI_EXTENSION, *PXHCI_EXTENSION;
''' + work + r'''
typedef struct { XHCI_SWENUM_WORK Work; KEVENT Completed; } TEST_WORK;
static volatile LONG Ran;
static VOID NTAPI XHCI_SwEnumWorker(PVOID Context)
{
    TEST_WORK *T = Context;
    InterlockedIncrement(&Ran);
    InterlockedDecrement(&T->Work.Extension->SwEnumWorkerCount);
    KeSetEvent(&T->Completed, 0, FALSE);
}
''' + functions + r'''
static XHCI_EXTENSION Extension;
static int Failures;
static TEST_WORK Works[8];

static void Check(const char *Case, int Condition, const char *What)
{
    if (!Condition) { printf("%s: %s\n", Case, What); Failures++; }
}

static void *Hub(void *P)
{
    TEST_WORK *T = P;
    XHCI_QueueSwEnumWork(T->Work.Extension, &T->Work);
    return (void *)(long)WaitEvent(&T->Completed, 2000);
}

int main(void)
{
    pthread_t Hubs[3];
    void *Completed;
    int i;

    Check("start", XHCI_StartSwEnumWorkThread(&Extension) == MP_STATUS_SUCCESS, "thread not started");

    for (i = 0; i < 3; i++)
    {
        Works[i].Work.Extension = &Extension;
        KeInitializeEvent(&Works[i].Completed, NotificationEvent, FALSE);
        pthread_create(&Hubs[i], NULL, Hub, &Works[i]);
    }
    for (i = 0; i < 3; i++)
    {
        pthread_join(Hubs[i], &Completed);
        Check("delayed queue saturated", Completed != NULL, "a hub waited for SET_ADDRESS work that never ran");
    }
    Check("delayed queue saturated", SystemQueueUses == 0, "SET_ADDRESS work was queued to the system delayed queue");

    for (i = 3; i < 8; i++)
    {
        Works[i].Work.Extension = &Extension;
        KeInitializeEvent(&Works[i].Completed, NotificationEvent, FALSE);
        XHCI_QueueSwEnumWork(&Extension, &Works[i].Work);
    }
    XHCI_StopSwEnumWorkThread(&Extension);
    Check("stop drains", Ran == 8, "work queued before the stop did not run");
    Check("stop drains", Extension.SwEnumWorkerCount == 0, "worker count not back to zero");
    Check("stop", Extension.SwEnumWorkThread == NULL, "thread reference kept after stop");
    XHCI_StopSwEnumWorkThread(&Extension);

    Check("restart", XHCI_StartSwEnumWorkThread(&Extension) == MP_STATUS_SUCCESS, "thread not restarted");
    XHCI_StopSwEnumWorkThread(&Extension);

    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c_file = pathlib.Path(temp) / 'xhci_swenum_thread.c'
    exe = pathlib.Path(temp) / 'xhci_swenum_thread'
    c_file.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu99', '-Wall', '-Werror', '-Wno-unused-function', '-g',
                    '-fsanitize=thread', str(c_file), '-o', str(exe), '-lpthread'], check=True)
    result = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    sys.exit(result.returncode)
