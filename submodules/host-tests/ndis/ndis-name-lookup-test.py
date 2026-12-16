# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that NDIS finds adapters and bindings without comparing names under a spin lock, that every
#              writer of the global adapter list holds AdapterListResource, and that a lookup hands back a
#              referenced adapter
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#define IN
#define _In_
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define STATUS_SUCCESS 0
#define NDIS_DbgPrint(l, x) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NdisPnPDeviceStarted 1
typedef int BOOLEAN, LONG, NTSTATUS;
typedef unsigned char KIRQL;
typedef unsigned short USHORT, WCHAR;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING, NDIS_STRING, *PNDIS_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef pthread_mutex_t KSPIN_LOCK;
typedef pthread_rwlock_t ERESOURCE;
typedef struct { int Count, RunDown; } EX_RUNDOWN_REF;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef void *PIRP;
typedef struct { KSPIN_LOCK Lock; } NDIS_M_DRIVER_BLOCK;
typedef struct { PDEVICE_OBJECT FunctionalDeviceObject; BOOLEAN IsWdfManaged; EX_RUNDOWN_REF LifecycleRundown; } NDIS6_ADAPTER_EXT, *PNDIS6_ADAPTER_EXT;
typedef struct { LIST_ENTRY ListEntry; LIST_ENTRY MiniportListEntry; BOOLEAN IsNdis6; void *Ndis6Context; LONG Ndis6LegacyBindingsClosing;
                 EX_RUNDOWN_REF Ndis6LegacyLifecycleRundown;
                 struct { UNICODE_STRING MiniportName; NDIS_M_DRIVER_BLOCK *DriverHandle; int PnPDeviceState; } NdisMiniportBlock; } LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
typedef struct { LIST_ENTRY ProtocolListEntry; PLOGICAL_ADAPTER Adapter; } ADAPTER_BINDING, *PADAPTER_BINDING;
typedef struct { KSPIN_LOCK Lock; LIST_ENTRY AdapterListHead; } PROTOCOL_BINDING, *PPROTOCOL_BINDING;
#define NDIS6_EXT(a) ((PNDIS6_ADAPTER_EXT)((a)->Ndis6Context))

static LIST_ENTRY AdapterListHead;
static KSPIN_LOCK AdapterListLock = PTHREAD_MUTEX_INITIALIZER;
static ERESOURCE AdapterListResource = PTHREAD_RWLOCK_INITIALIZER;
static __thread int SpinHeld, IsLookup, HoldsListLock, HoldsExclusive, HoldsShared;
static int ComparedUnderSpin, Walking, UnlinkedWhileWalking, RaceArmed, WritesWithoutResource, ListWrites;
static int ReferencedOutsideResource;
static pthread_mutex_t RaceLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t RaceStart = PTHREAD_COND_INITIALIZER, RaceDone = PTHREAD_COND_INITIALIZER;
static int Started, Done;

static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static void Unlink(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
static void RecordListWrite(void)
{
    ListWrites++;
    if (!HoldsExclusive)
        WritesWithoutResource++;
}
static void RemoveEntryList(PLIST_ENTRY Entry)
{
    if (HoldsListLock)
        RecordListWrite();
    Unlink(Entry);
}
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Old)
{
    pthread_mutex_lock(Lock);
    SpinHeld++;
    if (Lock == &AdapterListLock)
    {
        HoldsListLock = 1;
        if (IsLookup)
            Walking++;
    }
}
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old)
{
    if (Lock == &AdapterListLock)
    {
        HoldsListLock = 0;
        if (IsLookup)
            Walking--;
    }
    SpinHeld--;
    pthread_mutex_unlock(Lock);
}
static void ExInterlockedInsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry, KSPIN_LOCK *Lock)
{
    pthread_mutex_lock(Lock);
    if (Head == &AdapterListHead)
        RecordListWrite();
    InsertTailList(Head, Entry);
    pthread_mutex_unlock(Lock);
}
static PLIST_ENTRY ExInterlockedRemoveEntryList(PLIST_ENTRY Entry, KSPIN_LOCK *Lock)
{
    pthread_mutex_lock(Lock);
    if (Lock == &AdapterListLock)
    {
        RecordListWrite();
        if (Walking)
            UnlinkedWhileWalking++;
    }
    Unlink(Entry);
    pthread_mutex_unlock(Lock);
    return Entry;
}
static LONG InterlockedExchange(LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static void KeEnterCriticalRegion(void) { }
static void KeLeaveCriticalRegion(void) { }
static BOOLEAN ExAcquireResourceSharedLite(ERESOURCE *Resource, BOOLEAN Wait)
{
    pthread_rwlock_rdlock(Resource);
    HoldsShared++;
    if (IsLookup)
        Walking++;
    return TRUE;
}
static BOOLEAN ExAcquireResourceExclusiveLite(ERESOURCE *Resource, BOOLEAN Wait)
{
    pthread_rwlock_wrlock(Resource);
    HoldsExclusive = 1;
    return TRUE;
}
static void ExReleaseResourceLite(ERESOURCE *Resource)
{
    if (HoldsExclusive)
        HoldsExclusive = 0;
    else
    {
        HoldsShared--;
        if (IsLookup)
            Walking--;
    }
    pthread_rwlock_unlock(Resource);
}
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *Ref)
{
    if (__atomic_load_n(&Ref->RunDown, __ATOMIC_SEQ_CST))
        return FALSE;
    if (!HoldsShared && !HoldsExclusive)
        ReferencedOutsideResource++;
    __atomic_add_fetch(&Ref->Count, 1, __ATOMIC_SEQ_CST);
    return TRUE;
}
static void ExReleaseRundownProtection(EX_RUNDOWN_REF *Ref) { __atomic_sub_fetch(&Ref->Count, 1, __ATOMIC_SEQ_CST); }
static void ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *Ref) { __atomic_store_n(&Ref->RunDown, 1, __ATOMIC_SEQ_CST); }
static BOOLEAN Ndis6ReferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter)
{
    return NDIS6_EXT(Adapter) && ExAcquireRundownProtection(&NDIS6_EXT(Adapter)->LifecycleRundown);
}
static void Ndis6DereferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter) { ExReleaseRundownProtection(&NDIS6_EXT(Adapter)->LifecycleRundown); }

/* The first name compared during an armed lookup lets a PnP stop of that adapter run, and gives it time to finish */
static void LetRemovalRun(void)
{
    struct timespec Until;

    pthread_mutex_lock(&RaceLock);
    Started = 1;
    pthread_cond_signal(&RaceStart);
    clock_gettime(CLOCK_REALTIME, &Until);
    Until.tv_nsec += 300000000;
    if (Until.tv_nsec >= 1000000000)
        Until.tv_sec++, Until.tv_nsec -= 1000000000;
    while (!Done && pthread_cond_timedwait(&RaceDone, &RaceLock, &Until) != ETIMEDOUT)
        ;
    pthread_mutex_unlock(&RaceLock);
}
static LONG RtlCompareUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN CaseInSensitive)
{
    USHORT i;

    if (SpinHeld)
        ComparedUnderSpin++;
    if (RaceArmed && IsLookup)
    {
        RaceArmed = 0;
        LetRemovalRun();
    }
    for (i = 0; i < A->Length / 2 && i < B->Length / 2; i++)
    {
        WCHAR x = A->Buffer[i], y = B->Buffer[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y)
            return x - y;
    }
    return A->Length - B->Length;
}
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

static void Name(PUNICODE_STRING String, WCHAR *Text)
{
    USHORT n = 0;
    while (Text[n])
        n++;
    String->Buffer = Text;
    String->Length = String->MaximumLength = n * sizeof(WCHAR);
}

static DEVICE_OBJECT StoppedDevice;

static void *StopAdapter(void *Unused)
{
    pthread_mutex_lock(&RaceLock);
    while (!Started)
        pthread_cond_wait(&RaceStart, &RaceLock);
    pthread_mutex_unlock(&RaceLock);
    NdisIPnPStopDevice(&StoppedDevice, NULL);
    pthread_mutex_lock(&RaceLock);
    Done = 1;
    pthread_cond_signal(&RaceDone);
    pthread_mutex_unlock(&RaceLock);
    return NULL;
}

static PLOGICAL_ADAPTER Locate(WCHAR *Text)
{
    UNICODE_STRING Lookup;
    PLOGICAL_ADAPTER Found;

    Name(&Lookup, Text);
    IsLookup = 1;
    Found = MiniLocateDevice(&Lookup);
    IsLookup = 0;
    return Found;
}

int main(void)
{
    static WCHAR First[] = L"\\DEVICE\\{11111111-0000-0000-0000-000000000001}";
    static WCHAR Second[] = L"\\DEVICE\\{22222222-0000-0000-0000-000000000002}";
    static WCHAR Asked[] = L"\\Device\\{22222222-0000-0000-0000-000000000002}";
    static WCHAR Third[] = L"\\DEVICE\\{33333333-0000-0000-0000-000000000003}";
    static NDIS_M_DRIVER_BLOCK Driver = { PTHREAD_MUTEX_INITIALIZER };
    static NDIS6_ADAPTER_EXT Ext;
    LOGICAL_ADAPTER A = { 0 }, B = { 0 }, C = { 0 };
    ADAPTER_BINDING Binding = { { 0 }, &B };
    PROTOCOL_BINDING Protocol;
    PLOGICAL_ADAPTER Found;
    LIST_ENTRY DriverAdapters;
    DEVICE_OBJECT Device;
    pthread_t Remover;

    InitializeListHead(&AdapterListHead);
    Name(&A.NdisMiniportBlock.MiniportName, First);
    Name(&B.NdisMiniportBlock.MiniportName, Second);
    Name(&C.NdisMiniportBlock.MiniportName, Third);
    InsertTailList(&AdapterListHead, &A.ListEntry);
    InsertTailList(&AdapterListHead, &B.ListEntry);
    InitializeListHead(&Protocol.AdapterListHead);
    InsertTailList(&Protocol.AdapterListHead, &Binding.ProtocolListEntry);

    ComparedUnderSpin = 0;
    Found = Locate(Asked);
    Check(Found == &B, "the adapter was not found by its name in another case");
    Check(ComparedUnderSpin == 0, "adapter names were compared while the adapter list spin lock was held");
    Check(Found == &B && B.Ndis6LegacyLifecycleRundown.Count == 1 && ReferencedOutsideResource == 0,
          "the adapter a lookup hands back was not referenced before the lookup let go of the list");
    B.Ndis6LegacyLifecycleRundown.Count = 0;
    Check(Locate(Third) == NULL, "an unknown name found an adapter");

    ComparedUnderSpin = 0;
    Check(FIND_BINDING(&Protocol, &B) == &Binding, "the protocol's binding to the adapter was not found");
    Check(ComparedUnderSpin == 0, "adapter names were compared while the protocol's binding spin lock was held");
    Check(FIND_BINDING(&Protocol, &A) == NULL, "a binding was found for an adapter the protocol is not bound to");

    InitializeListHead(&DriverAdapters);
    InsertTailList(&DriverAdapters, &A.MiniportListEntry);
    A.NdisMiniportBlock.DriverHandle = &Driver;
    StoppedDevice.DeviceExtension = &A;
    pthread_create(&Remover, NULL, StopAdapter, NULL);
    RaceArmed = 1;
    Found = Locate(Asked);
    pthread_join(Remover, NULL);
    Check(Found == &B && AdapterListHead.Flink == &B.ListEntry && B.ListEntry.Flink == &AdapterListHead,
          "a lookup racing a PnP stop did not find the remaining adapter");
    Check(UnlinkedWhileWalking == 0, "a PnP stop unlinked an adapter while a lookup was walking the adapter list");
    B.Ndis6LegacyLifecycleRundown.Count = 0;

    B.Ndis6LegacyLifecycleRundown.RunDown = 1;
    Check(Locate(Asked) == NULL, "a lookup handed back an adapter that is being torn down");
    B.Ndis6LegacyLifecycleRundown.RunDown = 0;

    INSERT_ADAPTER(&C);
    C.NdisMiniportBlock.PnPDeviceState = NdisPnPDeviceStarted;
    Device.DeviceExtension = &C;
    NdisIPnPRemoveDevice(&Device, NULL);
    INSERT_ADAPTER(&A);
    A.IsNdis6 = TRUE;
    A.Ndis6Context = &Ext;
    Ndis6DestroyLogicalAdapter(&A);
    Check(ListWrites == 5 && WritesWithoutResource == 0,
          "a stop, remove, insert or destroy changed the global adapter list without holding AdapterListResource exclusively");
    Check(SOURCE_UNLOCKED_WRITES == 0, "a writer of the global adapter list in the driver source does not hold AdapterListResource: " SOURCE_FIRST);
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    if not match:
        return ''
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def stop_slice(source):
    text = function(source, 'NdisIPnPStopDevice')
    start = text.index('Remove adapter from global adapter list')
    end = text.index(';\n', start) + 2
    return text[:end] + '  return STATUS_SUCCESS;\n}\n'


def remove_slice(source):
    text = function(source, 'NdisIPnPRemoveDevice')
    start = text.index('Ndis6LegacyBindingsClosing, 1);', text.index('NdisPnPDeviceStarted'))
    end = text.index(';\n', text.index('\n', start) + 1) + 2
    return text[:end] + '    }\n    return STATUS_SUCCESS;\n}\n'


def destroy_slice(source):
    text = function(source, 'Ndis6DestroyLogicalAdapter')
    end = text.index('\n', text.index('KeReleaseSpinLock(&AdapterListLock, OldIrql);', text.index('RemoveEntryList(&Adapter->ListEntry)'))) + 1
    for line in ('    ExReleaseResourceLite(&AdapterListResource);\n', '    KeLeaveCriticalRegion();\n'):
        if text.startswith(line, end):
            end += len(line)
    return text[:end] + '}\n'


def unlocked_writes(folder):
    """Every write of the global adapter list must come after an exclusive acquire of AdapterListResource in its function."""
    interlocked = re.compile(r'ExInterlocked(?:InsertTailList|InsertHeadList|RemoveEntryList|RemoveHeadList|RemoveTailList)\([^;]*&AdapterListLock\s*\)')
    on_head = re.compile(r'\b(?:InsertTailList|InsertHeadList|RemoveHeadList|RemoveTailList)\(\s*&AdapterListHead\b')
    plain = re.compile(r'\bRemoveEntryList\(\s*&\w+->ListEntry\s*\)')
    found = []
    for path in sorted(folder.glob('*.c')):
        source = path.read_text(errors='replace').replace('\r\n', '\n')
        for body in re.finditer(r'(?ms)^\{\n.*?^\}\n', source):
            text = body.group(0)
            writes = [m.start() for m in interlocked.finditer(text)] + [m.start() for m in on_head.finditer(text)]
            if 'KeAcquireSpinLock(&AdapterListLock' in text:
                writes += [m.start() for m in plain.finditer(text)]
            for at in writes:
                if 'ExAcquireResourceExclusiveLite(&AdapterListResource' not in text[:at]:
                    found.append('%s:%d' % (path.name, source.count('\n', 0, body.start() + at) + 1))
    return found


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
ndis = options.root / 'drivers/network/ndis/ndis'
read = lambda name: (ndis / name).read_text(errors='replace').replace('\r\n', '\n')
protocol = read('protocol.c')
binding = function(protocol, 'LocateAdapterBinding')
if binding:
    find = '#define FIND_BINDING(p, a) LocateAdapterBinding((p), (a))\n'
else:
    binding = function(protocol, 'LocateAdapterBindingByName')
    find = '#define FIND_BINDING(p, a) LocateAdapterBindingByName((p), &(a)->NdisMiniportBlock.MiniportName)\n'
miniport = read('miniport.c')
insert = function(miniport, 'MiniInsertAdapter')
unlocked = unlocked_writes(ndis)
defines = (find + ('#define INSERT_ADAPTER(a) MiniInsertAdapter(a)\n' if insert else
                   '#define INSERT_ADAPTER(a) ExInterlockedInsertTailList(&AdapterListHead, &(a)->ListEntry, &AdapterListLock)\n') +
           '#define SOURCE_UNLOCKED_WRITES %d\n#define SOURCE_FIRST "%s"\n' % (len(unlocked), ', '.join(unlocked[:4])))
code = (PREFIX + function(protocol, 'MiniReferenceAdapter') + function(protocol, 'MiniDereferenceAdapter') + insert +
        function(miniport, 'MiniRemoveAdapter') + function(miniport, 'MiniLocateDevice') + stop_slice(miniport) +
        remove_slice(miniport) + destroy_slice(read('60adapter.c')) + binding + defines + MAIN)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path), '-lpthread'], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
