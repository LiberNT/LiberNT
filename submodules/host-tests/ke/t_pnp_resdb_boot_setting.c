/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The resource database reports an exclusive range conflict, ignores boot claims under a shared bus window and still checks another device's claim
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

typedef unsigned char BOOLEAN, UCHAR, *PUCHAR, *PBOOLEAN;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, UINT32, *PULONG;
typedef unsigned long long UINT64, ULONGLONG, *PULONGLONG, ULONG_PTR, KAFFINITY, *PKAFFINITY;
typedef long long LONGLONG;
typedef int LONG;
typedef int32_t NTSTATUS;
typedef void VOID, *PVOID;
typedef uintptr_t SIZE_T;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _Out_opt_
#define _In_reads_opt_(n)
#define _Out_writes_to_(a,b)
#define NTAPI
#define IN
#define OUT
#define PAGED_CODE() ((void)0)

static int Failures;
#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) { Failures++; printf("ASSERT %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define DPRINT1(...) ((void)0)
#define DPRINT(...) ((void)0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define APC_LEVEL 1
#define FIELD_OFFSET(type, field) ((ULONG)offsetof(type, field))
#define TAG_IO 'oRPI'
#define NonPagedPool 0
#define PagedPool 1
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define CM_RESOURCE_MEMORY_LARGE 0x00000100
#define CM_RESOURCE_MEMORY_WINDOW_DECODE 0x00000040
#define CM_RESOURCE_PORT_WINDOW_DECODE 0x00000040
#define CM_RESOURCE_INTERRUPT_MESSAGE 0x00000002
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define Internal 0

typedef enum {
    CmResourceTypeNull = 0,
    CmResourceTypePort,
    CmResourceTypeInterrupt,
    CmResourceTypeMemory,
    CmResourceTypeDma,
    CmResourceTypeDeviceSpecific,
    CmResourceTypeBusNumber,
    CmResourceTypeMemoryLarge,
    CmResourceTypeDevicePrivate,
    CmResourceTypeConfigData,
    CmResourceTypeConnection
} CM_RESOURCE_TYPE;

typedef enum { CmResourceShareDeviceExclusive = 0, CmResourceShareShared = 1 } CM_SHARE_DISPOSITION;

typedef struct {
    LARGE_INTEGER Start;
    ULONG Length;
    ULONG Pad;
} CM_PARTIAL_GENERIC;

typedef struct {
    LARGE_INTEGER Start;
    ULONG Length;
    ULONG Pad;
} CM_PARTIAL_PORT;

typedef struct {
    LARGE_INTEGER Start;
    ULONG Length;
    ULONG Pad;
} CM_PARTIAL_MEMORY;

typedef struct {
    UCHAR Type;
    UCHAR ShareDisposition;
    USHORT Flags;
    union {
        CM_PARTIAL_GENERIC Generic;
        CM_PARTIAL_PORT Port;
        CM_PARTIAL_MEMORY Memory;
        struct { ULONG Level; ULONG Vector; KAFFINITY Affinity; } Interrupt;
        struct { ULONG Channel; ULONG Port; } Dma;
        struct { ULONG Channel; ULONG RequestLine; UCHAR TransferWidth; } DmaV3;
        struct { ULONG Start; ULONG Length; } BusNumber;
        struct { UCHAR Data[16]; } DevicePrivate;
        struct { ULONG Class; ULONG Type; ULONG IdLowPart; ULONG IdHighPart; } Connection;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;

typedef struct {
    USHORT Version;
    USHORT Revision;
    ULONG Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1];
} CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;

typedef struct {
    ULONG InterfaceType;
    ULONG BusNumber;
    CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;

typedef struct {
    ULONG Count;
    CM_FULL_RESOURCE_DESCRIPTOR List[1];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct _DEVICE_NODE {
    PVOID PhysicalDeviceObject;
    struct _DEVICE_NODE *Parent;
} DEVICE_NODE, *PDEVICE_NODE;

typedef struct { PVOID OwnerThread; } KMUTEX, *PKMUTEX;
typedef ULONG_PTR KSPIN_LOCK, *PKSPIN_LOCK;
typedef UCHAR KIRQL, *PKIRQL;
typedef struct { LONG State; } KEVENT, *PKEVENT;
typedef PVOID PDEVICE_OBJECT;

typedef enum _PI_RES_CLASS
{
    PiResClassMemory = 0,
    PiResClassPort,
    PiResClassInterrupt,
    PiResClassDma,
    PiResClassBusNumber,
    PiResClassMax
} PI_RES_CLASS;

typedef struct _PI_RES_ENTRY
{
    LIST_ENTRY ListEntry;
    PDEVICE_NODE Owner;
    PVOID Claimant;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Desc;
    PI_RES_CLASS Class;
    BOOLEAN Producer;
} PI_RES_ENTRY, *PPI_RES_ENTRY;

typedef struct _PI_RES_BUCKET
{
    LIST_ENTRY List;
    KSPIN_LOCK Lock;
} PI_RES_BUCKET;

#define CONTAINING_RECORD(address, type, field) \
    ((type *)((PUCHAR)(address) - offsetof(type, field)))

static VOID InitializeListHead(PLIST_ENTRY ListHead)
{
    ListHead->Flink = ListHead->Blink = ListHead;
}

static VOID InsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry)
{
    PLIST_ENTRY Blink = ListHead->Blink;
    Entry->Flink = ListHead;
    Entry->Blink = Blink;
    Blink->Flink = Entry;
    ListHead->Blink = Entry;
}

static VOID RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}

static BOOLEAN IsListEmpty(PLIST_ENTRY ListHead) { return ListHead->Flink == ListHead; }

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY ListHead)
{
    PLIST_ENTRY Entry = ListHead->Flink;
    RemoveEntryList(Entry);
    return Entry;
}

static KMUTEX IopResourceAssignmentLock;
static PI_RES_BUCKET IopResBuckets[PiResClassMax];
static UCHAR IopResDbHalReport;
static UCHAR IopResDbBootClaim;
static BOOLEAN IopResDbReady = FALSE;
static KEVENT IopResDbSeededEvent;

static PVOID CurrentThread = (PVOID)(uintptr_t)0x1000;
static UCHAR KeGetCurrentIrql(VOID) { return 0; }
static PVOID KeGetCurrentThread(VOID) { return CurrentThread; }
static VOID KeInitializeMutex(PKMUTEX Mutex, ULONG Level) { (void)Level; Mutex->OwnerThread = NULL; }
static VOID KeInitializeSpinLock(PKSPIN_LOCK SpinLock) { *SpinLock = 0; }
static VOID KeInitializeEvent(PKEVENT Event, ULONG Type, BOOLEAN State) { (void)Type; Event->State = State; }
static NTSTATUS KeWaitForSingleObject(PVOID Object, ULONG WaitReason, ULONG WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)WaitReason; (void)WaitMode; (void)Alertable; (void)Timeout;
    ((PKMUTEX)Object)->OwnerThread = CurrentThread;
    return STATUS_SUCCESS;
}
static VOID KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait) { (void)Wait; Mutex->OwnerThread = NULL; }
static VOID KeAcquireSpinLock(PKSPIN_LOCK SpinLock, PKIRQL OldIrql) { (void)SpinLock; *OldIrql = 0; }
static VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql) { (void)SpinLock; (void)NewIrql; }

static PVOID ExAllocatePoolWithTag(ULONG PoolType, SIZE_T Size, ULONG Tag)
{
    (void)PoolType; (void)Tag;
    return calloc(1, Size);
}
static VOID ExFreePoolWithTag(PVOID Buffer, ULONG Tag) { (void)Tag; free(Buffer); }

static ULONGLONG MmGetPhysicalAddressLimit(void) { return 0x1000000000ULL; }

static ULONGLONG RtlCmDecodeMemIoResource(PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, PULONGLONG Start)
{
    if (Descriptor->Type != CmResourceTypeMemory)
        return 0;
    if (Start)
        *Start = (ULONGLONG)Descriptor->u.Memory.Start.QuadPart;
    return Descriptor->u.Memory.Length;
}

static BOOLEAN IopDmaDescriptorsConflict(PCM_PARTIAL_RESOURCE_DESCRIPTOR a, PCM_PARTIAL_RESOURCE_DESCRIPTOR b)
{
    (void)a; (void)b;
    return FALSE;
}

static BOOLEAN ObReferenceObjectSafe(PVOID Object) { (void)Object; return FALSE; }
static VOID ObDereferenceObjectDeferDelete(PVOID Object) { (void)Object; }
static PDEVICE_NODE IopGetDeviceNode(PVOID Object) { (void)Object; return NULL; }

static PCM_PARTIAL_RESOURCE_DESCRIPTOR CmiGetNextPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial)
{
    return Partial + 1;
}

static PCM_FULL_RESOURCE_DESCRIPTOR CmiGetNextResourceDescriptor(PCM_FULL_RESOURCE_DESCRIPTOR Full)
{
    return Full + 1;
}

static BOOLEAN PipIsProducer(ULONG Bus, PCM_PARTIAL_RESOURCE_DESCRIPTOR Item, PVOID Request, ULONG Count)
{
    (void)Bus; (void)Item; (void)Request; (void)Count;
    return FALSE;
}

static VOID IopResDbReleaseOwnerClaim(PDEVICE_NODE DeviceNode, PVOID Claimant);
static VOID IopResDbReleaseClaim(PVOID Claimant);
#include "pnp_resdb.h"

static CM_PARTIAL_RESOURCE_DESCRIPTOR MemoryDescriptor(UINT64 Start, ULONG Length, UCHAR Share, USHORT Flags)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.ShareDisposition = Share;
    Descriptor.Flags = Flags;
    Descriptor.u.Memory.Start.QuadPart = (LONGLONG)Start;
    Descriptor.u.Memory.Length = Length;
    return Descriptor;
}

static PCM_RESOURCE_LIST MakeMemoryList(UINT64 Start, ULONG Length, UCHAR Share, USHORT Flags)
{
    CM_RESOURCE_LIST *List = (CM_RESOURCE_LIST *)calloc(1, sizeof(CM_RESOURCE_LIST));
    List->Count = 1;
    List->List[0].PartialResourceList.Count = 1;
    List->List[0].PartialResourceList.PartialDescriptors[0] = MemoryDescriptor(Start, Length, Share, Flags);
    return List;
}

int main(void)
{
    static DEVICE_NODE DeviceA, DeviceB, DeviceC, DeviceRoot, DeviceChild;
    PCM_RESOURCE_LIST List;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Candidate, SharedWindow, InsideWindow;

    IopResDbInitialize();
    CHECK(IopResDbReady);

    /* Device A holds a firmware boot claim on an exclusive range. */
    List = MakeMemoryList(0x30000000, 0x100000, CmResourceShareDeviceExclusive, 0);
    IopResDbReserveBoot(&DeviceA, List);
    free(List);

    /* 1. An exclusive range overlapping another device's boot claim is a conflict; AllowBootConflict bypasses it. */
    Candidate = MemoryDescriptor(0x30000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, FALSE) == TRUE);
    CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, TRUE) == FALSE);

    /* 2. A shared bus window may overlap another device's boot setting without a conflict. */
    SharedWindow = MemoryDescriptor(0x2F000000, 0x2000000, CmResourceShareShared, CM_RESOURCE_MEMORY_WINDOW_DECODE);
    CHECK(IopResDbCheckBootDescriptor(&SharedWindow, &DeviceB, NULL, FALSE) == FALSE);

    /* A shared bus window owned by an ancestor holds a child's exclusive range. */
    DeviceChild.Parent = &DeviceRoot;
    List = MakeMemoryList(0x60000000, 0x1000000, CmResourceShareShared, CM_RESOURCE_MEMORY_WINDOW_DECODE);
    IopResDbReserve(&DeviceRoot, List, NULL);
    free(List);
    InsideWindow = MemoryDescriptor(0x60000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    CHECK(IopResDbCheckBootDescriptor(&InsideWindow, &DeviceChild, NULL, FALSE) == FALSE);

    /* 3. A claim belonging to another device is checked even when boot conflicts are allowed. */
    List = MakeMemoryList(0x40000000, 0x100000, CmResourceShareDeviceExclusive, 0);
    IopResDbReserve(&DeviceC, List, NULL);
    free(List);
    Candidate = MemoryDescriptor(0x40000000, 0x8000, CmResourceShareDeviceExclusive, 0);
    CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, FALSE) == TRUE);
    CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceB, NULL, TRUE) == TRUE);
    /* The same device's own claim is not a conflict for its candidate. */
    CHECK(IopResDbCheckBootDescriptor(&Candidate, &DeviceC, NULL, FALSE) == FALSE);

    IopResDbRelease(&DeviceA);
    IopResDbRelease(&DeviceC);
    IopResDbRelease(&DeviceRoot);

    if (Failures)
    {
        printf("pnp_resdb_boot_setting: %d failure(s)\n", Failures);
        return 1;
    }
    printf("pnp_resdb_boot_setting: PASS\n");
    return 0;
}
