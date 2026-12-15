# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that binding a protocol to every adapter survives adapters being removed during the walk
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The protocol has no Bind value, so ndisBindMiniportsToProtocol offers it every adapter on the global list.
# While the protocol's bind handler runs for the first adapter, a PnP remove of the first two adapters starts
# on another thread, with real locks and a real rundown wait. A removed adapter is freed as soon as its
# rundown is released: its page becomes inaccessible. Each time the walk drops a reference, and while the
# bind handler runs, the removal gets the chance to run as far as it can.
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
#define _In_
#define NTAPI
#define EXPORT
#define VOID void
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define NDIS_DbgPrint(l, x) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_RESOURCES ((NDIS_STATUS)0xC000009A)
#define NDIS_STATUS_PENDING ((NDIS_STATUS)0x00000103)
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define NdisPnPDeviceStarted 1
#define PagedPool 1
#define NDIS_TAG 0
#define KEY_READ 0x20019
#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_KERNEL_HANDLE 0x200
#define KeyValuePartialInformation 2
#define InitializeObjectAttributes(a, n, f, r, s) ((a)->ObjectName = (n))
#define ExAllocatePoolWithTag(t, n, g) malloc(n)
#define ExAllocatePool(t, n) malloc(n)
#define ExFreePoolWithTag(p, g) free(p)
#define ExFreePool(p) free(p)
#define wcslen TestWcslen
#define wcscpy TestWcscpy
#define wcscat TestWcscat
#define wcsncat TestWcsncat
typedef int BOOLEAN, LONG, NTSTATUS, NDIS_STATUS, *PNDIS_STATUS;
typedef unsigned int ULONG, *PULONG;
typedef unsigned char KIRQL, UCHAR;
typedef unsigned short USHORT, WCHAR;
typedef void *PVOID, *HANDLE, *PIRP;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING, NDIS_STRING, *PNDIS_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct { PUNICODE_STRING ObjectName; } OBJECT_ATTRIBUTES;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef pthread_mutex_t KSPIN_LOCK;
typedef pthread_rwlock_t ERESOURCE;
typedef struct { volatile int Count, RunDown; } EX_RUNDOWN_REF;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef void (*BIND_HANDLER)(PNDIS_STATUS, PVOID, PNDIS_STRING, PVOID, PVOID);
typedef struct { NDIS_STRING Name; BIND_HANDLER BindAdapterHandler; } NDIS_PROTOCOL_CHARACTERISTICS, *PNDIS_PROTOCOL_CHARACTERISTICS;
typedef struct { BOOLEAN Initialized; EX_RUNDOWN_REF LifecycleRundown; } NDIS6_ADAPTER_EXT, *PNDIS6_ADAPTER_EXT;
typedef struct { LIST_ENTRY ListEntry; BOOLEAN IsNdis6; void *Ndis6Context; LONG Ndis6LegacyBindingsClosing;
                 EX_RUNDOWN_REF Ndis6LegacyLifecycleRundown;
                 struct { UNICODE_STRING MiniportName; int PnPDeviceState; } NdisMiniportBlock; } LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
typedef struct { LIST_ENTRY ProtocolListEntry; PLOGICAL_ADAPTER Adapter; } ADAPTER_BINDING, *PADAPTER_BINDING;
typedef struct { KSPIN_LOCK Lock; LIST_ENTRY AdapterListHead; NDIS_PROTOCOL_CHARACTERISTICS Chars; } PROTOCOL_BINDING, *PPROTOCOL_BINDING;
#define NDIS6_EXT(a) ((PNDIS6_ADAPTER_EXT)((a)->Ndis6Context))
typedef struct { int State; } KEVENT;
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State) { Event->State = State; }
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout) { return STATUS_SUCCESS; }

static size_t TestWcslen(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
static WCHAR *TestWcscpy(WCHAR *d, const WCHAR *s) { size_t i = 0; do d[i] = s[i]; while (s[i++]); return d; }
static WCHAR *TestWcscat(WCHAR *d, const WCHAR *s) { TestWcscpy(d + TestWcslen(d), s); return d; }
static WCHAR *TestWcsncat(WCHAR *d, const WCHAR *s, size_t n)
{
    size_t l = TestWcslen(d), i;
    for (i = 0; i < n && s[i]; i++)
        d[l + i] = s[i];
    d[l + i] = 0;
    return d;
}
static void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *t)
{
    s->Buffer = (WCHAR *)t;
    s->Length = (USHORT)(TestWcslen(t) * sizeof(WCHAR));
    s->MaximumLength = s->Length + sizeof(WCHAR);
}
static NTSTATUS ZwOpenKey(HANDLE *Key, ULONG Access, OBJECT_ATTRIBUTES *Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, int Class, PVOID Buffer, ULONG Length, PULONG Result) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static NTSTATUS ZwClose(HANDLE Key) { return STATUS_SUCCESS; }

static LIST_ENTRY AdapterListHead;
static KSPIN_LOCK AdapterListLock = PTHREAD_MUTEX_INITIALIZER;
static ERESOURCE AdapterListResource = PTHREAD_RWLOCK_INITIALIZER;
static __thread int HoldsExclusive;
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
static void ExInterlockedInsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry, KSPIN_LOCK *Lock)
{
    pthread_mutex_lock(Lock);
    InsertTailList(Head, Entry);
    pthread_mutex_unlock(Lock);
}
static PLIST_ENTRY ExInterlockedRemoveEntryList(PLIST_ENTRY Entry, KSPIN_LOCK *Lock)
{
    pthread_mutex_lock(Lock);
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
    pthread_mutex_unlock(Lock);
    return Entry;
}
static LONG InterlockedExchange(LONG *Target, LONG Value) { return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST); }
static void KeEnterCriticalRegion(void) { }
static void KeLeaveCriticalRegion(void) { }
static BOOLEAN ExAcquireResourceSharedLite(ERESOURCE *Resource, BOOLEAN Wait) { pthread_rwlock_rdlock(Resource); return TRUE; }
static BOOLEAN ExAcquireResourceExclusiveLite(ERESOURCE *Resource, BOOLEAN Wait) { pthread_rwlock_wrlock(Resource); HoldsExclusive = 1; return TRUE; }
static void ExReleaseResourceLite(ERESOURCE *Resource) { HoldsExclusive = 0; pthread_rwlock_unlock(Resource); }

/* Gives a started removal up to 100 ms to run as far as it can */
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
static BOOLEAN Ndis6ReferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter)
{
    return NDIS6_EXT(Adapter) && ExAcquireRundownProtection(&NDIS6_EXT(Adapter)->LifecycleRundown);
}
static void Ndis6DereferenceAdapterLifecycle(PLOGICAL_ADAPTER Adapter) { ExReleaseRundownProtection(&NDIS6_EXT(Adapter)->LifecycleRundown); }
static void Ndis6UnbindAllProtocolsFromAdapter(PLOGICAL_ADAPTER Adapter) { }
static LONG RtlCompareUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN CaseInSensitive)
{
    USHORT i;
    for (i = 0; i < A->Length / 2 && i < B->Length / 2; i++)
        if (A->Buffer[i] != B->Buffer[i])
            return A->Buffer[i] - B->Buffer[i];
    return A->Length - B->Length;
}
static BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN CaseInSensitive) { return !RtlCompareUnicodeString(A, B, CaseInSensitive); }
'''

MAIN = r'''
static PLOGICAL_ADAPTER Adapters[3];
static DEVICE_OBJECT Devices[3];
static int Offered[3];

static void *Remove(void *Unused)
{
    int i;

    pthread_mutex_lock(&RemovalLock);
    while (!RemovalStarted)
        pthread_cond_wait(&RemovalStart, &RemovalLock);
    pthread_mutex_unlock(&RemovalLock);
    for (i = 0; i < 2; i++)
    {
        NdisIPnPRemoveDevice(&Devices[i], NULL);
        mprotect(Adapters[i], getpagesize(), PROT_NONE);
    }
    pthread_mutex_lock(&RemovalLock);
    RemovalFinished = 1;
    pthread_cond_broadcast(&RemovalDone);
    pthread_mutex_unlock(&RemovalLock);
    return NULL;
}

static void Bind(PNDIS_STATUS Status, PVOID Context, PNDIS_STRING DeviceName, PVOID Path, PVOID Unused)
{
    int i;

    for (i = 0; i < 3; i++)
        if (DeviceName->Buffer[DeviceName->Length / 2 - 2] == '1' + i)
            Offered[i]++;
    pthread_mutex_lock(&RemovalLock);
    if (!RemovalStarted)
    {
        RemovalStarted = 1;
        pthread_cond_signal(&RemovalStart);
    }
    pthread_mutex_unlock(&RemovalLock);
    LetRemovalRun();
    *Status = NDIS_STATUS_SUCCESS;
}

static int Child(void)
{
    static WCHAR Names[3][48] = { L"\\DEVICE\\{11111111-0000-0000-0000-000000000001}",
                                  L"\\DEVICE\\{22222222-0000-0000-0000-000000000002}",
                                  L"\\DEVICE\\{33333333-0000-0000-0000-000000000003}" };
    static WCHAR Tcpip[] = L"Tcpip";
    PROTOCOL_BINDING Protocol;
    NDIS_STATUS Status;
    pthread_t Remover;
    int i;

    InitializeListHead(&AdapterListHead);
    for (i = 0; i < 3; i++)
    {
        Adapters[i] = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
        memset(Adapters[i], 0, sizeof(LOGICAL_ADAPTER));
        RtlInitUnicodeString(&Adapters[i]->NdisMiniportBlock.MiniportName, Names[i]);
        Adapters[i]->NdisMiniportBlock.PnPDeviceState = NdisPnPDeviceStarted;
        Devices[i].DeviceExtension = Adapters[i];
        InsertTailList(&AdapterListHead, &Adapters[i]->ListEntry);
    }
    memset(&Protocol, 0, sizeof(Protocol));
    pthread_mutex_init(&Protocol.Lock, NULL);
    InitializeListHead(&Protocol.AdapterListHead);
    RtlInitUnicodeString(&Protocol.Chars.Name, Tcpip);
    Protocol.Chars.BindAdapterHandler = Bind;

    pthread_create(&Remover, NULL, Remove, NULL);
    ndisBindMiniportsToProtocol(&Status, &Protocol);
    pthread_join(Remover, NULL);

    if (!Offered[2])
        return 3;
    if (Adapters[2]->Ndis6LegacyLifecycleRundown.Count != 0)
        return 4;
    return 0;
}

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

int main(void)
{
    pid_t Pid = fork();
    int Status, Exit;

    if (!Pid)
        _exit(Child());
    waitpid(Pid, &Status, 0);
    Exit = WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
    Check(Exit != -1, "binding a protocol to every adapter read an adapter that a concurrent removal had freed");
    Check(Exit == 0 || Exit == 4, "the adapter that stayed was not offered to the protocol");
    Check(Exit == 0 || Exit == 3, "a reference taken for the bind was not released");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name, required=True):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    if not match:
        if required:
            raise SystemExit('missing ' + name)
        return ''
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def remove_slice(source):
    text = function(source, 'NdisIPnPRemoveDevice')
    end = text.index('\n', text.index('ExWaitForRundownProtectionRelease(&Adapter->Ndis6LegacyLifecycleRundown);')) + 1
    return text[:end] + '    }\n    return STATUS_SUCCESS;\n}\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
ndis = options.root / 'drivers/network/ndis/ndis'
read = lambda name: (ndis / name).read_text(errors='replace').replace('\r\n', '\n')
protocol = read('protocol.c')
miniport = read('miniport.c')
keys = ''.join(m + '\n' for m in re.findall(r'(?m)^#define (?:SERVICES_KEY|LINKAGE_KEY|PARAMETERS_KEY) .*$', protocol))
binding = function(protocol, 'LocateAdapterBinding', False) or function(protocol, 'LocateAdapterBindingByName')
context = re.search(r'(?ms)^typedef struct _NDIS_BIND_CONTEXT \{.*?\} NDIS_BIND_CONTEXT, \*PNDIS_BIND_CONTEXT;\n',
                    (ndis.parent / 'include/protocol.h').read_text(errors='replace').replace('\r\n', '\n'))
code = (PREFIX + (context.group(0) if context else '') + keys + function(protocol, 'MiniReferenceAdapter', False) + function(protocol, 'MiniDereferenceAdapter', False) +
        function(miniport, 'MiniRemoveAdapter', False) + function(miniport, 'MiniLocateDevice') + remove_slice(miniport) +
        binding + function(protocol, 'ndisReferenceAllAdapters', False) + function(protocol, 'ndisBindMiniportsToProtocol') + MAIN)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path), '-lpthread'], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
