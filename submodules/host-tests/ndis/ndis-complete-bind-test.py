# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a protocol can pend a bind and complete it through NdisCompleteBindAdapter
# COPYRIGHT:   Copyright 2026 LiberNT
#
# ndisBindMiniportsToProtocol and NdisCompleteBindAdapter come from protocol.c. The protocol is registered,
# so it is on the global protocol list, and one adapter is started. Its bind handler either binds at once,
# or returns NDIS_STATUS_PENDING and completes the bind from another thread with the context NDIS passed
# to it, as Microsoft Learn describes for ProtocolBindAdapter and NdisCompleteBindAdapter. The completing
# thread waits until the bind walk has returned, or for 300 ms if the walk waits for it.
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
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define IO_NO_INCREMENT 0
#define InterlockedCompareExchange(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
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
typedef struct { KSPIN_LOCK Lock; LIST_ENTRY AdapterListHead; NDIS_PROTOCOL_CHARACTERISTICS Chars; LIST_ENTRY ListEntry; } PROTOCOL_BINDING, *PPROTOCOL_BINDING;
typedef void *NDIS_HANDLE;
typedef struct { pthread_mutex_t Lock; pthread_cond_t Signal; int Signaled; } KEVENT;
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State)
{
    pthread_mutex_init(&Event->Lock, NULL);
    pthread_cond_init(&Event->Signal, NULL);
    Event->Signaled = State;
}
static LONG KeSetEvent(KEVENT *Event, int Increment, BOOLEAN Wait)
{
    pthread_mutex_lock(&Event->Lock);
    Event->Signaled = 1;
    pthread_cond_broadcast(&Event->Signal);
    pthread_mutex_unlock(&Event->Lock);
    return 0;
}
/* A wait that does not end in 5 seconds ends the case */
static NTSTATUS KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    KEVENT *Event = Object;
    struct timespec Until;

    clock_gettime(CLOCK_REALTIME, &Until);
    Until.tv_sec += 5;
    pthread_mutex_lock(&Event->Lock);
    while (!Event->Signaled)
        if (pthread_cond_timedwait(&Event->Signal, &Event->Lock, &Until) == ETIMEDOUT)
            _exit(9);
    pthread_mutex_unlock(&Event->Lock);
    return STATUS_SUCCESS;
}
static LIST_ENTRY ProtocolListHead;
static KSPIN_LOCK ProtocolListLock = PTHREAD_MUTEX_INITIALIZER;
#define NDIS6_EXT(a) ((PNDIS6_ADAPTER_EXT)((a)->Ndis6Context))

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
static PROTOCOL_BINDING Protocol;
static volatile int WalkReturned, CompletedBeforeReturn, Completing;
static NDIS_STATUS CompleteWith;
static PVOID BindContext;
static pthread_t Completer;
static int Mode;

static void *Complete(void *Unused)
{
    int i;

    for (i = 0; i < 30 && !WalkReturned; i++)
        usleep(10000);
    Completing = 1;
    NdisCompleteBindAdapter(BindContext, CompleteWith, CompleteWith);
    return NULL;
}

static void Bind(PNDIS_STATUS Status, PVOID Context, PNDIS_STRING DeviceName, PVOID Path, PVOID Unused)
{
    if (Mode == 0)
    {
        *Status = NDIS_STATUS_SUCCESS;
        return;
    }
    BindContext = Context;
    *Status = NDIS_STATUS_PENDING;
    pthread_create(&Completer, NULL, Complete, NULL);
}

static int Child(void)
{
    static WCHAR Name[] = L"\\DEVICE\\{11111111-0000-0000-0000-000000000001}";
    static WCHAR Tcpip[] = L"Tcpip";
    PLOGICAL_ADAPTER Adapter;
    PLIST_ENTRY Entry;
    NDIS_STATUS Status;
    int Count = 0, Result = 0;

    InitializeListHead(&AdapterListHead);
    InitializeListHead(&ProtocolListHead);
    Adapter = calloc(1, sizeof(LOGICAL_ADAPTER));
    RtlInitUnicodeString(&Adapter->NdisMiniportBlock.MiniportName, Name);
    Adapter->NdisMiniportBlock.PnPDeviceState = NdisPnPDeviceStarted;
    InsertTailList(&AdapterListHead, &Adapter->ListEntry);
    pthread_mutex_init(&Protocol.Lock, NULL);
    InitializeListHead(&Protocol.AdapterListHead);
    RtlInitUnicodeString(&Protocol.Chars.Name, Tcpip);
    Protocol.Chars.BindAdapterHandler = Bind;
    InsertTailList(&ProtocolListHead, &Protocol.ListEntry);

    ndisBindMiniportsToProtocol(&Status, &Protocol);
    CompletedBeforeReturn = Completing;
    WalkReturned = 1;
    if (Mode != 0)
        pthread_join(Completer, NULL);

    if (Mode != 0 && !CompletedBeforeReturn)
        Result |= 1;
    for (Entry = ProtocolListHead.Flink; Entry != &ProtocolListHead && Count < 10; Entry = Entry->Flink)
    {
        if (Entry->Flink->Blink != Entry)
            Result |= 2;
        Count++;
    }
    if (Count != 1 || ProtocolListHead.Blink != &Protocol.ListEntry)
        Result |= 2;
    if (Status != CompleteWith)
        Result |= 4;
    return Result;
}

static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    printf("%s %s\n", Ok ? "ok  " : "FAIL", What);
    if (!Ok)
        Failures++;
}

static int Run(int CaseMode, NDIS_STATUS With)
{
    pid_t Pid;
    int Status;

    fflush(stdout);
    Pid = fork();
    if (!Pid)
    {
        Mode = CaseMode;
        CompleteWith = With;
        _exit(Child());
    }
    waitpid(Pid, &Status, 0);
    return WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
}

int main(void)
{
    int Exit;

    Exit = Run(1, NDIS_STATUS_SUCCESS);
    Check(Exit != -1, "a protocol that completes a pended bind with success does not crash NdisCompleteBindAdapter");
    Check(Exit != -1 && Exit != 9 && !(Exit & 1), "the bind walk returns after the pended bind completed");
    Check(Exit != -1 && Exit != 9 && !(Exit & 2), "the protocol is still on the protocol list once");
    Exit = Run(2, NDIS_STATUS_FAILURE);
    Check(Exit == 0, "a pended bind that fails is waited for and its failure is the bind status");
    Exit = Run(0, NDIS_STATUS_SUCCESS);
    Check(Exit == 0, "a bind that ends at once returns its status");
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



parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
ndis = options.root / 'drivers/network/ndis/ndis'
read = lambda name: (ndis / name).read_text(errors='replace').replace('\r\n', '\n')
protocol = read('protocol.c')
miniport = read('miniport.c')
keys = ''.join(m + '\n' for m in re.findall(r'(?m)^#define (?:SERVICES_KEY|LINKAGE_KEY|PARAMETERS_KEY|NDIS_BIND_OPERATION_SIGNATURE) .*$', protocol))
operation = re.search(r'(?ms)^typedef struct _NDIS_BIND_OPERATION\n\{.*?^\} .*?;\n', protocol)
binding = function(protocol, 'LocateAdapterBinding', False) or function(protocol, 'LocateAdapterBindingByName')
code = (PREFIX + keys + (operation.group(0) if operation else '') +
        function(protocol, 'MiniReferenceAdapter', False) + function(protocol, 'MiniDereferenceAdapter', False) +
        function(miniport, 'MiniRemoveAdapter', False) + function(miniport, 'MiniLocateDevice') + binding +
        function(protocol, 'ndisReferenceAllAdapters', False) + function(protocol, 'NdisCompleteBindAdapter') +
        function(protocol, 'ndisBindMiniportsToProtocol') + MAIN)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path), '-lpthread'], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
