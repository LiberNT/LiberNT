/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The allocator prefers a free alternative list and relocates flexible settings before keeping a fixed boot address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define RtlFillMemory(d, n, v) memset((d), (v), (n))

typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef unsigned long long ULONGLONG, *PULONGLONG, KAFFINITY, *PKAFFINITY;
typedef long long LONGLONG;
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
#define IOP_RAW_LINE_INTERRUPT_AFFINITY ((KAFFINITY)0xFFFFFFFF)
#define PAGED_CODE() ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(e) do { if (!(e)) { Failures++; printf("ASSERT %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_CONFLICTING_ADDRESSES ((NTSTATUS)0xC0000018L)
#define FIELD_OFFSET(type, field) ((ULONG)offsetof(type, field))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define TAG_IO_RESOURCE 'oRPI'
#define PagedPool 0
#define NonPagedPool 1
#define MAXULONG 0xFFFFFFFFU
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095L)
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define min(a, b) ((a) < (b) ? (a) : (b))
#define CM_RESOURCE_DMA_V3 0x00000001
#define CM_RESOURCE_MEMORY_LARGE 0x00000100
#define CM_RESOURCE_MEMORY_WINDOW_DECODE 0x00000040
#define CM_RESOURCE_PORT_WINDOW_DECODE 0x00000040
#define CM_RESOURCE_INTERRUPT_MESSAGE 0x00000002
#define CM_RESOURCE_INTERRUPT_POLICY_INCLUDED 0x00000001
#define CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN 0xFFFFFFFE
#define IrqPolicyMachineDefault 0
#define IrqPolicyAllProcessorsInMachineWhenSteered 5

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

typedef enum { Internal = 0, PCIBus = 5 } INTERFACE_TYPE;

typedef struct {
    INTERFACE_TYPE InterfaceType;
    ULONG BusNumber;
    CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;

typedef struct {
    ULONG Count;
    CM_FULL_RESOURCE_DESCRIPTOR List[1];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

typedef struct {
    UCHAR Option;
    UCHAR Type;
    UCHAR ShareDisposition;
    UCHAR Spare1;
    USHORT Flags;
    USHORT Spare2;
    union {
        struct { LARGE_INTEGER MinimumAddress; LARGE_INTEGER MaximumAddress; ULONG Length; ULONG Alignment; } Generic;
        struct { LARGE_INTEGER MinimumAddress; LARGE_INTEGER MaximumAddress; ULONG Length; ULONG Alignment; } Port;
        struct { LARGE_INTEGER MinimumAddress; LARGE_INTEGER MaximumAddress; ULONG Length; ULONG Alignment; } Memory;
        struct { ULONG MinimumVector; ULONG MaximumVector; KAFFINITY TargetedProcessors; ULONG AffinityPolicy; } Interrupt;
        struct { ULONG MinimumChannel; ULONG MaximumChannel; } Dma;
        struct { ULONG Channel; ULONG RequestLine; UCHAR TransferWidth; } DmaV3;
        struct { ULONG MinBusNumber; ULONG MaxBusNumber; ULONG Length; } BusNumber;
        struct { UCHAR Data[16]; } DevicePrivate;
        struct { ULONG Class; ULONG Type; ULONG IdLowPart; ULONG IdHighPart; } Connection;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;

typedef struct {
    UCHAR Version;
    UCHAR Revision;
    USHORT Count;
    IO_RESOURCE_DESCRIPTOR Descriptors[1];
} IO_RESOURCE_LIST, *PIO_RESOURCE_LIST;

typedef struct {
    ULONG ListSize;
    INTERFACE_TYPE InterfaceType;
    ULONG BusNumber;
    ULONG SlotNumber;
    ULONG AlternativeLists;
    IO_RESOURCE_LIST List[1];
} IO_RESOURCE_REQUIREMENTS_LIST, *PIO_RESOURCE_REQUIREMENTS_LIST;

typedef struct { PCM_RESOURCE_LIST BootResources; } DEVICE_NODE, *PDEVICE_NODE;

static int Failures;
#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define IO_RESOURCE_PREFERRED 0
#define IO_RESOURCE_ALTERNATIVE 1

static ULONGLONG ReservedStart, ReservedLength;

static int OverlapsReserved(PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate)
{
    ULONGLONG Start, Length;

    if (Candidate->Type != CmResourceTypeMemory && Candidate->Type != CmResourceTypeMemoryLarge)
        return FALSE;
    Start = (ULONGLONG)Candidate->u.Memory.Start.QuadPart;
    Length = Candidate->u.Memory.Length;
    if (Length == 0) return FALSE;
    return Start < ReservedStart + ReservedLength && ReservedStart < Start + Length;
}

static BOOLEAN IopResDbCheckDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate,
                                       PDEVICE_NODE CandidateOwner, PVOID Claimant,
                                       PCM_PARTIAL_RESOURCE_DESCRIPTOR Conflicting)
{
    (void)CandidateOwner; (void)Claimant;
    if (OverlapsReserved(Candidate))
    {
        if (Conflicting) *Conflicting = *Candidate;
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN IopResDbCheckBootDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate,
                                           PDEVICE_NODE CandidateOwner, PVOID Claimant,
                                           BOOLEAN AllowBootConflict)
{
    (void)CandidateOwner; (void)Claimant;
    if (AllowBootConflict) return FALSE;
    return OverlapsReserved(Candidate);
}

static BOOLEAN IopResDbConflictsWithChosen(PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate,
                                           PDEVICE_NODE CandidateOwner,
                                           PCM_FULL_RESOURCE_DESCRIPTOR Chosen, ULONG ChosenCount)
{
    (void)Candidate; (void)CandidateOwner; (void)Chosen; (void)ChosenCount;
    return FALSE;
}

static BOOLEAN IopResDbGetDecodingWindows(PDEVICE_NODE DeviceNode, UCHAR Type,
                                          PCM_PARTIAL_RESOURCE_DESCRIPTOR Windows,
                                          ULONG MaxWindows, PULONG WindowCount)
{
    (void)DeviceNode; (void)Type; (void)Windows; (void)MaxWindows;
    if (WindowCount) *WindowCount = 0;
    return FALSE;
}

static NTSTATUS IopSearchInsideWindows(PIO_RESOURCE_DESCRIPTOR Requirement, PDEVICE_NODE DeviceNode,
                                       PVOID Claimant, PCM_FULL_RESOURCE_DESCRIPTOR Chosen,
                                       ULONG ChosenCount, PCM_PARTIAL_RESOURCE_DESCRIPTOR Windows,
                                       ULONG WindowCount, PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    (void)Requirement; (void)DeviceNode; (void)Claimant; (void)Chosen; (void)ChosenCount;
    (void)Windows; (void)WindowCount; (void)Descriptor;
    return STATUS_CONFLICTING_ADDRESSES;
}

static VOID IopReportNoSetting(PIO_RESOURCE_DESCRIPTOR Requirement, PDEVICE_NODE DeviceNode)
{
    (void)Requirement; (void)DeviceNode;
}

static BOOLEAN IopInterruptPolicyAffinity(PIO_RESOURCE_DESCRIPTOR Requirement, BOOLEAN Message,
                                          KAFFINITY Allowed, PKAFFINITY Affinity)
{
    (void)Requirement; (void)Message;
    *Affinity = Allowed;
    return FALSE;
}

static NTSTATUS IopAllocateMessageInterrupt(PIO_RESOURCE_DESCRIPTOR Requirement,
                                            PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    (void)Requirement; (void)Descriptor;
    return STATUS_CONFLICTING_ADDRESSES;
}

static VOID IopReleaseMessageTokens(PCM_RESOURCE_LIST List) { (void)List; }
static VOID IopReleaseHalMessageVectors(ULONG Vector, ULONG MessageCount) { (void)Vector; (void)MessageCount; }

static PVOID ExAllocatePoolZero(ULONG PoolType, SIZE_T Size, ULONG Tag)
{
    (void)PoolType; (void)Tag;
    return calloc(1, Size);
}

static PVOID ExAllocatePoolWithTag(ULONG PoolType, SIZE_T Size, ULONG Tag)
{
    (void)PoolType; (void)Tag;
    return malloc(Size);
}

static VOID ExFreePoolWithTag(PVOID Buffer, ULONG Tag) { (void)Tag; free(Buffer); }

static ULONGLONG MmGetPhysicalAddressLimit(void) { return 0x1000000000ULL; }
static ULONGLONG RtlIoDecodeMemIoResource(PIO_RESOURCE_DESCRIPTOR Requirement, PULONGLONG Alignment,
                                          PULONGLONG Minimum, PULONGLONG Maximum)
{
    if (Requirement->Type != CmResourceTypePort && Requirement->Type != CmResourceTypeMemory) return 0;
    *Alignment = Requirement->u.Generic.Alignment;
    *Minimum = (ULONGLONG)Requirement->u.Generic.MinimumAddress.QuadPart;
    *Maximum = (ULONGLONG)Requirement->u.Generic.MaximumAddress.QuadPart;
    return Requirement->u.Generic.Length;
}

static ULONGLONG RtlCmDecodeMemIoResource(PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, PULONGLONG Start)
{
    *Start = (ULONGLONG)Descriptor->u.Generic.Start.QuadPart;
    return Descriptor->u.Generic.Length;
}

static BOOLEAN PipIsProducer(INTERFACE_TYPE Bus, const CM_PARTIAL_RESOURCE_DESCRIPTOR *Item,
                             const IO_RESOURCE_DESCRIPTOR *Request, ULONG Count)
{
    (void)Bus; (void)Item; (void)Request; (void)Count;
    return FALSE;
}

static BOOLEAN IopAssignPciPlaceholder(const IO_RESOURCE_DESCRIPTOR *Request, PCM_PARTIAL_RESOURCE_DESCRIPTOR Item)
{
    (void)Request; (void)Item;
    return FALSE;
}

static BOOLEAN IopHasEmptyPciWindow(INTERFACE_TYPE Bus, const IO_RESOURCE_LIST *List, ULONG First, ULONG End)
{
    (void)Bus; (void)List; (void)First; (void)End;
    return FALSE;
}

static BOOLEAN IopCanOmitPort(PDEVICE_NODE Node, const IO_RESOURCE_LIST *List, ULONG Index)
{
    (void)Node; (void)List; (void)Index;
    return FALSE;
}
static NTSTATUS RtlCmEncodeMemIoResource(PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, UCHAR Type,
                                         ULONGLONG Length, ULONGLONG Start)
{
    (void)Descriptor; (void)Type; (void)Length; (void)Start;
    return STATUS_SUCCESS;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR CmiGetNextPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Partial)
{
    return Partial + 1;
}

static PCM_FULL_RESOURCE_DESCRIPTOR CmiGetNextResourceDescriptor(PCM_FULL_RESOURCE_DESCRIPTOR Full)
{
    return Full + 1;
}

#include "pnp_boot_allocation.h"

static IO_RESOURCE_DESCRIPTOR MemoryFixed(ULONGLONG Start, ULONGLONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.Option = IO_RESOURCE_PREFERRED;
    Descriptor.u.Memory.MinimumAddress.QuadPart = (LONGLONG)Start;
    Descriptor.u.Memory.MaximumAddress.QuadPart = (LONGLONG)(Start + Length - 1);
    Descriptor.u.Memory.Length = Length;
    Descriptor.u.Memory.Alignment = Alignment;
    return Descriptor;
}

static IO_RESOURCE_DESCRIPTOR MemoryRange(ULONGLONG Min, ULONGLONG Max, ULONGLONG Length, ULONG Alignment)
{
    IO_RESOURCE_DESCRIPTOR Descriptor;
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.Type = CmResourceTypeMemory;
    Descriptor.Option = IO_RESOURCE_PREFERRED;
    Descriptor.u.Memory.MinimumAddress.QuadPart = (LONGLONG)Min;
    Descriptor.u.Memory.MaximumAddress.QuadPart = (LONGLONG)Max;
    Descriptor.u.Memory.Length = (ULONG)Length;
    Descriptor.u.Memory.Alignment = Alignment;
    return Descriptor;
}

static PCM_RESOURCE_LIST BootMemory(ULONGLONG Start, ULONG Length)
{
    CM_RESOURCE_LIST *List = (CM_RESOURCE_LIST *)calloc(1, sizeof(CM_RESOURCE_LIST));
    List->Count = 1;
    List->List[0].PartialResourceList.Count = 1;
    List->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    List->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = (LONGLONG)Start;
    List->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = Length;
    return List;
}

static PIO_RESOURCE_REQUIREMENTS_LIST MakeRequirements(
    const IO_RESOURCE_DESCRIPTOR *List0, ULONG Count0,
    const IO_RESOURCE_DESCRIPTOR *List1, ULONG Count1,
    ULONG AlternativeLists)
{
    ULONG List0Size = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                      Count0 * sizeof(IO_RESOURCE_DESCRIPTOR);
    ULONG List1Size = FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                      Count1 * sizeof(IO_RESOURCE_DESCRIPTOR);
    ULONG Total = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) +
                  List0Size + (AlternativeLists > 1 ? List1Size : 0);
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = (PIO_RESOURCE_REQUIREMENTS_LIST)calloc(1, Total);
    PIO_RESOURCE_LIST List;

    Requirements->ListSize = Total;
    Requirements->AlternativeLists = AlternativeLists;
    List = &Requirements->List[0];
    List->Count = (USHORT)Count0;
    memcpy(List->Descriptors, List0, Count0 * sizeof(IO_RESOURCE_DESCRIPTOR));
    if (AlternativeLists > 1)
    {
        List = (PIO_RESOURCE_LIST)((PUCHAR)&List->Descriptors[0] +
                                   List->Count * sizeof(IO_RESOURCE_DESCRIPTOR));
        List->Count = (USHORT)Count1;
        memcpy(List->Descriptors, List1, Count1 * sizeof(IO_RESOURCE_DESCRIPTOR));
    }
    return Requirements;
}

static ULONGLONG ResultMemoryStart(PCM_RESOURCE_LIST Result)
{
    return (ULONGLONG)Result->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart;
}

static int ResultOverlapsReserved(PCM_RESOURCE_LIST Result)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Candidate =
        &Result->List[0].PartialResourceList.PartialDescriptors[0];
    return OverlapsReserved(Candidate);
}

int main(void)
{
    DEVICE_NODE Node;
    PCM_RESOURCE_LIST Boot;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PCM_RESOURCE_LIST Result;
    NTSTATUS Status;
    IO_RESOURCE_DESCRIPTOR List0[1], List1[1];

    memset(&Node, 0, sizeof(Node));
    ReservedStart = 0x30000000;
    ReservedLength = 0x100000;              /* a reserved bridge window */
    Boot = BootMemory(0x30000000, 0x8000);
    Node.BootResources = Boot;



    /* 1. Conflicting preferred fixed list + free second list: the free list wins, not the boot overlap. */
    List0[0] = MemoryFixed(0x30000000, 0x8000, 0x8000);
    List1[0] = MemoryRange(0x40000000, 0x4000FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, List1, 1, 2);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Result != NULL && ResultMemoryStart(Result) == 0x40008000);
    CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    free(Requirements);

    /* 2. Conflicting preferred flexible single descriptor (all placements reserved) + free second list. */
    List0[0] = MemoryRange(0x30000000, 0x3007FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, List1, 1, 2);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Result != NULL && ResultMemoryStart(Result) == 0x40008000);
    CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    free(Requirements);

    /* 3. Fixed firmware setting with no alternative keeps its boot address even over the reserved window. */
    List0[0] = MemoryFixed(0x30000000, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Result != NULL && ResultMemoryStart(Result) == 0x30000000);
    CHECK(Result != NULL && ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    free(Requirements);

    /* 4. A flexible bridge window relocates away from the reserved bridge window. */
    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    Boot = BootMemory(0x30000000, 0x100000);
    Node.BootResources = Boot;
    List0[0] = MemoryRange(0x30000000, 0x4FFFFFFF, 0x100000, 0x100000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Result != NULL && ResultMemoryStart(Result) == 0x4FF00000);
    CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    free(Requirements);

    /* 5. A flexible single descriptor with other free placements relocates inside its window. */
    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    ReservedStart = 0x30000000;
    ReservedLength = 0x1000;               /* only the boot placement is blocked */
    Boot = BootMemory(0x30000000, 0x8000);
    Node.BootResources = Boot;
    List0[0] = MemoryRange(0x30000000, 0x3007FFFF, 0x8000, 0x8000);
    Requirements = MakeRequirements(List0, 1, NULL, 0, 1);
    Result = NULL;
    Status = IopFixupResourceListWithRequirements(Requirements, &Result, &Node, NULL);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Result != NULL && ResultMemoryStart(Result) > 0x30000000);
    CHECK(Result != NULL && !ResultOverlapsReserved(Result));
    if (Result) ExFreePoolWithTag(Result, TAG_IO_RESOURCE);
    free(Requirements);

    ExFreePoolWithTag(Boot, TAG_IO_RESOURCE);
    if (Failures)
    {
        printf("pnp_boot_setting_allocation: %d failure(s)\n", Failures);
        return 1;
    }
    printf("pnp_boot_setting_allocation: PASS\n");
    return 0;
}
