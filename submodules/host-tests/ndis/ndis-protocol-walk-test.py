# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that binding every protocol survives protocols being deregistered during the walk
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Three protocols are registered. While the walk binds the first one, another thread deregisters the first
# two, with a real lock and a real rundown wait. A deregistered protocol is freed as soon as
# NdisDeregisterProtocol frees it: its page becomes inaccessible. The bind stands in for
# ndisBindMiniportsToProtocol, which reads the protocol it binds. Each walk runs in its own process.
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define IN
#define OUT
#define NTAPI
#define EXPORT
#define VOID void
#define TRUE 1
#define FALSE 0
#define NDIS_DbgPrint(l, x) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define NDIS_STATUS_SUCCESS 0
#define NonPagedPool 0
#define NDIS_TAG 0
typedef int BOOLEAN, LONG, NTSTATUS, NDIS_STATUS, *PNDIS_STATUS;
typedef unsigned int ULONG, *PULONG;
typedef unsigned char KIRQL;
typedef unsigned short USHORT, WCHAR;
typedef void *PVOID, *NDIS_HANDLE;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, NDIS_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef pthread_mutex_t KSPIN_LOCK;
typedef struct { volatile int Count, RunDown; } EX_RUNDOWN_REF;
typedef struct { NDIS_STRING Name; } NDIS_PROTOCOL_CHARACTERISTICS;
typedef struct _PROTOCOL_BINDING {
    LIST_ENTRY ListEntry;
    KSPIN_LOCK Lock;
    EX_RUNDOWN_REF Rundown;
    NDIS_PROTOCOL_CHARACTERISTICS Chars;
    LIST_ENTRY AdapterListHead;
} PROTOCOL_BINDING, *PPROTOCOL_BINDING;
#define GET_PROTOCOL_BINDING(Handle) ((PPROTOCOL_BINDING)Handle)

static LIST_ENTRY ProtocolListHead;
static KSPIN_LOCK ProtocolListLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t RemovalLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t RemovalStart = PTHREAD_COND_INITIALIZER, RemovalDone = PTHREAD_COND_INITIALIZER;
static int RemovalStarted, RemovalFinished;

static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Old) { pthread_mutex_lock(Lock); }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { pthread_mutex_unlock(Lock); }
static PLIST_ENTRY ExInterlockedRemoveEntryList(PLIST_ENTRY Entry, KSPIN_LOCK *Lock)
{
    pthread_mutex_lock(Lock);
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
    pthread_mutex_unlock(Lock);
    return Entry;
}

/* Gives a started deregistration up to 100 ms to run as far as it can */
static void LetRemovalRun(void)
{
    struct timespec Until;

    pthread_mutex_lock(&RemovalLock);
    if (RemovalStarted && !RemovalFinished)
    {
        clock_gettime(CLOCK_REALTIME, &Until);
        Until.tv_nsec += 100000000;
        if (Until.tv_nsec >= 1000000000)
            Until.tv_sec++, Until.tv_nsec -= 1000000000;
        while (!RemovalFinished && pthread_cond_timedwait(&RemovalDone, &RemovalLock, &Until) != ETIMEDOUT)
            ;
    }
    pthread_mutex_unlock(&RemovalLock);
}
static void ExInitializeRundownProtection(EX_RUNDOWN_REF *Ref) { Ref->Count = Ref->RunDown = 0; }
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *Ref)
{
    if (Ref->RunDown)
        return FALSE;
    __atomic_add_fetch(&Ref->Count, 1, __ATOMIC_SEQ_CST);
    if (Ref->RunDown)
    {
        __atomic_sub_fetch(&Ref->Count, 1, __ATOMIC_SEQ_CST);
        return FALSE;
    }
    return TRUE;
}
static void ExReleaseRundownProtection(EX_RUNDOWN_REF *Ref)
{
    __atomic_sub_fetch(&Ref->Count, 1, __ATOMIC_SEQ_CST);
    LetRemovalRun();
}
static void ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *Ref)
{
    __atomic_store_n(&Ref->RunDown, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&Ref->Count, __ATOMIC_SEQ_CST))
        usleep(200);
}

/* Each protocol has a page of its own; freeing it makes the page inaccessible */
#define PROTOCOLS 3
static PPROTOCOL_BINDING Protocols[PROTOCOLS];
static int Freed[PROTOCOLS];
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag) { return malloc(Size); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { free(P); }
static void ExFreePool(PVOID P)
{
    int i;
    for (i = 0; i < PROTOCOLS; i++)
    {
        if (P == Protocols[i])
        {
            Freed[i] = 1;
            mprotect(P, (size_t)getpagesize(), PROT_NONE);
            return;
        }
    }
    free(P);
}

static int Bound[PROTOCOLS];
/* ndisBindMiniportsToProtocol reads the protocol it binds; while the first one binds, its deregistration starts */
static VOID ndisBindMiniportsToProtocol(PNDIS_STATUS Status, PPROTOCOL_BINDING Protocol)
{
    volatile USHORT Length = Protocol->Chars.Name.Length;
    int i;

    (void)Length;
    for (i = 0; i < PROTOCOLS; i++)
        if (Protocol == Protocols[i])
            Bound[i]++;
    if (Protocol == Protocols[0])
    {
        pthread_mutex_lock(&RemovalLock);
        RemovalStarted = 1;
        pthread_cond_signal(&RemovalStart);
        pthread_mutex_unlock(&RemovalLock);
        LetRemovalRun();
    }
    *Status = NDIS_STATUS_SUCCESS;
}
'''

MAIN = r'''
static void *Deregister(void *Context)
{
    NDIS_STATUS Status;

    pthread_mutex_lock(&RemovalLock);
    while (!RemovalStarted)
        pthread_cond_wait(&RemovalStart, &RemovalLock);
    pthread_mutex_unlock(&RemovalLock);
    NdisDeregisterProtocol(&Status, Protocols[0]);
    NdisDeregisterProtocol(&Status, Protocols[1]);
    pthread_mutex_lock(&RemovalLock);
    RemovalFinished = 1;
    pthread_cond_broadcast(&RemovalDone);
    pthread_mutex_unlock(&RemovalLock);
    return NULL;
}

int main(int argc, char **argv)
{
    pthread_t Thread;
    int i;

    InitializeListHead(&ProtocolListHead);
    for (i = 0; i < PROTOCOLS; i++)
    {
        Protocols[i] = mmap(NULL, (size_t)getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        memset(Protocols[i], 0, sizeof(PROTOCOL_BINDING));
        ExInitializeRundownProtection(&Protocols[i]->Rundown);
        InitializeListHead(&Protocols[i]->AdapterListHead);
        Protocols[i]->Chars.Name.Length = 8;
        InsertTailList(&ProtocolListHead, &Protocols[i]->ListEntry);
    }
    pthread_create(&Thread, NULL, Deregister, NULL);
    if (!strcmp(argv[1], "rebind"))
        ndisRebindAllProtocols();
    else
        ndisProtocolBindingWorker(malloc(16));
    pthread_join(Thread, NULL);
    /* The walk read no freed protocol (it would have crashed); the protocol that stayed was bound,
     * and both deregistrations completed */
    return Bound[2] == 1 && Freed[0] && Freed[1] && !Freed[2] ? 0 : 3;
}
'''


def function(text, name):
    lines = text.split('\n')
    start = next((i for i, l in enumerate(lines) if l.startswith(name + '(')), None)
    if start is None:
        return ''
    while start > 0 and re.fullmatch(r'(VOID|NTSTATUS|NTAPI|EXPORT|static VOID|static NTSTATUS)', lines[start - 1].strip()):
        start -= 1
    end = next(i for i in range(start, len(lines)) if lines[i] == '}')
    return '\n'.join(lines[start:end + 1])


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

protocol = (options.root / 'drivers/network/ndis/ndis/protocol.c').read_text(encoding='latin-1')
routines = [function(protocol, name) for name in ('ndisReferenceAllProtocols', 'ndisDereferenceProtocols',
                                                  'ndisProtocolBindingWorker', 'NdisDeregisterProtocol',
                                                  'ndisRebindAllProtocols')]
source = '\n'.join([PREFIX] + routines + [MAIN])

checks = failures = 0
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'walk.c').write_text(source)
    subprocess.run([options.cc, '-O1', '-pthread', '-w', str(work / 'walk.c'), '-o', str(work / 'walk')], check=True)
    for walk, text in (('rebind', 'ndisRebindAllProtocols'), ('worker', 'ndisProtocolBindingWorker')):
        result = subprocess.run([str(work / 'walk'), walk])
        checks += 1
        if result.returncode == 0:
            print('ok   %s binds the protocol that stays and reads no deregistered protocol' % text)
        else:
            failures += 1
            what = 'read a freed protocol' if result.returncode < 0 else 'left a protocol unbound or a deregistration unfinished'
            print('fail %s binds the protocol that stays and reads no deregistered protocol: it %s' % (text, what))

lines = protocol.split('\n')
walkers = []
for path in sorted((options.root / 'drivers/network/ndis/ndis').glob('*.c')):
    text = path.read_text(encoding='latin-1')
    for m in re.finditer(r'(?<![>.\w])ProtocolListHead\.Flink', text):
        line = text.count('\n', 0, m.start()) + 1
        owner = None
        for l in range(line - 1, -1, -1):
            match = re.match(r'^(\w+)\(', text.split('\n')[l])
            if match:
                owner = match.group(1)
                break
        if owner != 'ndisReferenceAllProtocols':
            walkers.append('%s:%d (%s)' % (path.name, line, owner))
checks += 1
if walkers:
    failures += 1
    print('fail only ndisReferenceAllProtocols walks the global protocol list: also %s' % ', '.join(walkers))
else:
    print('ok   only ndisReferenceAllProtocols walks the global protocol list')

print('checks: %d failures: %d' % (checks, failures))
raise SystemExit(1 if failures else 0)
