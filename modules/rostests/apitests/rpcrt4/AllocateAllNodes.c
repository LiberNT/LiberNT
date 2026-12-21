/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for RPC allocate(all_nodes) memory topology
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wchar.h>
#include "allocate_s.h"
#include "AllocTracker.h"

#define ALLOC_ENDPOINT L"LiberNTAllocateAllNodes"
#define ALLOC_SID_SIZE(Count) FIELD_OFFSET(ALLOC_SID_BLOB, SubAuthority[Count])

#define INPUT_BAD_COUNT  0x01
#define INPUT_BAD_ROOT   0x02
#define INPUT_BAD_ARRAY  0x04
#define INPUT_BAD_TEXT   0x08
#define INPUT_BAD_SIZE   0x10
#define INPUT_BAD_META   0x20

typedef struct _TEST_NDR_MEMORY_LIST
{
    ULONG Magic;
    ULONG Size;
    ULONG Reserved;
    struct _TEST_NDR_MEMORY_LIST *Next;
} TEST_NDR_MEMORY_LIST;

static RPC_BINDING_HANDLE AllocBinding;

static CRITICAL_SECTION AllocTrackLock;
static BOOL AllocTrackLockReady;
static BOOL AllocTrackEnabled;
static RPC_ALLOC_TRACK AllocTracks[RPC_ALLOC_TRACK_MAX];
static ULONG AllocTrackCount;
static ULONG AllocTrackSequence;

static VOID AllocTrackEnsureLock(VOID)
{
    if (!AllocTrackLockReady)
    {
        InitializeCriticalSection(&AllocTrackLock);
        AllocTrackLockReady = TRUE;
    }
}

VOID RpcTestAllocTrackReset(VOID)
{
    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    AllocTrackCount = 0;
    AllocTrackSequence = 0;
    AllocTrackEnabled = TRUE;
    LeaveCriticalSection(&AllocTrackLock);
}

VOID RpcTestAllocTrackFinish(VOID)
{
    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    AllocTrackEnabled = FALSE;
    AllocTrackCount = 0;
    LeaveCriticalSection(&AllocTrackLock);
}

VOID RpcTestAllocTrackAllocation(PVOID Ptr, SIZE_T Size)
{
    RPC_ALLOC_TRACK *Track;

    if (!AllocTrackEnabled || !Ptr)
        return;
    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    if (AllocTrackCount < RPC_ALLOC_TRACK_MAX)
    {
        Track = &AllocTracks[AllocTrackCount++];
        Track->Ptr = Ptr;
        Track->Size = Size;
        Track->ThreadId = GetCurrentThreadId();
        Track->Sequence = ++AllocTrackSequence;
        Track->Freed = FALSE;
    }
    LeaveCriticalSection(&AllocTrackLock);
}

VOID RpcTestAllocTrackRelease(PVOID Ptr)
{
    ULONG Index;

    if (!AllocTrackEnabled || !Ptr)
        return;
    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (Index = AllocTrackCount; Index > 0; Index--)
    {
        if (AllocTracks[Index - 1].Ptr == Ptr && !AllocTracks[Index - 1].Freed)
        {
            AllocTracks[Index - 1].Freed = TRUE;
            break;
        }
    }
    LeaveCriticalSection(&AllocTrackLock);
}

ULONG RpcTestAllocTrackCountForThread(DWORD ThreadId)
{
    ULONG Index, Count = 0;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (Index = 0; Index < AllocTrackCount; Index++)
        if (AllocTracks[Index].ThreadId == ThreadId)
            Count++;
    LeaveCriticalSection(&AllocTrackLock);
    return Count;
}

BOOL RpcTestAllocTrackGetForThread(DWORD ThreadId, ULONG Ordinal, RPC_ALLOC_TRACK *Track)
{
    ULONG Index;
    BOOL Found = FALSE;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (Index = 0; Index < AllocTrackCount; Index++)
    {
        if (AllocTracks[Index].ThreadId != ThreadId)
            continue;
        if (Ordinal-- == 0)
        {
            *Track = AllocTracks[Index];
            Found = TRUE;
            break;
        }
    }
    LeaveCriticalSection(&AllocTrackLock);
    return Found;
}

static BOOL AllocTrackFindByPtr(PVOID Ptr, RPC_ALLOC_TRACK *Track)
{
    ULONG Index;
    BOOL Found = FALSE;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (Index = AllocTrackCount; Index > 0; Index--)
    {
        if (AllocTracks[Index - 1].Ptr == Ptr)
        {
            *Track = AllocTracks[Index - 1];
            Found = TRUE;
            break;
        }
    }
    LeaveCriticalSection(&AllocTrackLock);
    return Found;
}

static PVOID ServerSimpleNodes[5];
static ULONG ServerSimpleNodeSequences[5];
static ULONG ServerSimpleNodeCount;

static VOID ResetServerSimpleTopology(VOID)
{
    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    ServerSimpleNodeCount = 0;
    memset(ServerSimpleNodeSequences, 0, sizeof(ServerSimpleNodeSequences));
    LeaveCriticalSection(&AllocTrackLock);
}

static VOID RecordServerSimpleNode(PVOID Ptr)
{
    ULONG Index;

    ServerSimpleNodes[ServerSimpleNodeCount] = Ptr;
    ServerSimpleNodeSequences[ServerSimpleNodeCount] = 0;
    for (Index = AllocTrackCount; Index > 0; Index--)
    {
        if (AllocTracks[Index - 1].Ptr == Ptr)
        {
            ServerSimpleNodeSequences[ServerSimpleNodeCount] = AllocTracks[Index - 1].Sequence;
            break;
        }
    }
    ServerSimpleNodeCount++;
}

static VOID RecordServerSimpleTopology(const ALLOC_ROOT *Root)
{
    ULONG Index;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    ServerSimpleNodeCount = 0;
    memset(ServerSimpleNodeSequences, 0, sizeof(ServerSimpleNodeSequences));
    RecordServerSimpleNode((PVOID)Root);
    RecordServerSimpleNode(Root->Entries);
    for (Index = 0; Index < Root->Count; Index++)
    {
        if (Root->Entries[Index].Text && ServerSimpleNodeCount < ARRAYSIZE(ServerSimpleNodes))
            RecordServerSimpleNode(Root->Entries[Index].Text);
    }
    LeaveCriticalSection(&AllocTrackLock);
}

static BOOL CheckServerSimpleFreeTopology(VOID)
{
    ULONG NodeIndex, TrackIndex;
    BOOL Correct = TRUE;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (NodeIndex = 0; NodeIndex < ServerSimpleNodeCount; NodeIndex++)
    {
        BOOL Found = FALSE;

        for (TrackIndex = 0; TrackIndex < AllocTrackCount; TrackIndex++)
        {
            if (ServerSimpleNodeSequences[NodeIndex] &&
                AllocTracks[TrackIndex].Sequence == ServerSimpleNodeSequences[NodeIndex])
            {
                Found = TRUE;
                if (AllocTracks[TrackIndex].Ptr != ServerSimpleNodes[NodeIndex])
                {
                    Correct = FALSE;
                }
                else if (NodeIndex == 0)
                {
                    if (!AllocTracks[TrackIndex].Freed)
                        Correct = FALSE;
                }
                else if (AllocTracks[TrackIndex].Freed)
                {
                    Correct = FALSE;
                }
                break;
            }
        }
        if (!Found)
            Correct = FALSE;
    }
    LeaveCriticalSection(&AllocTrackLock);
    return Correct;
}

VOID RpcTestAllocTrackFreeForThread(DWORD ThreadId)
{
    PVOID Ptrs[RPC_ALLOC_TRACK_MAX];
    ULONG Index, Count = 0;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (Index = 0; Index < AllocTrackCount; Index++)
    {
        if (AllocTracks[Index].ThreadId == ThreadId && !AllocTracks[Index].Freed)
        {
            Ptrs[Count++] = AllocTracks[Index].Ptr;
            AllocTracks[Index].Freed = TRUE;
        }
    }
    LeaveCriticalSection(&AllocTrackLock);

    for (Index = 0; Index < Count; Index++)
        MIDL_user_free(Ptrs[Index]);
}

static SIZE_T AlignPointerSize(SIZE_T Value)
{
    return (Value + sizeof(void *) - 1) & ~(SIZE_T)(sizeof(void *) - 1);
}

static SIZE_T Align8(SIZE_T Value)
{
    return (Value + 7) & ~(SIZE_T)7;
}

static SIZE_T ExpectedAllocationSize(SIZE_T PayloadEnd)
{
    return Align8(PayloadEnd) + 4 * sizeof(void *) + sizeof(TEST_NDR_MEMORY_LIST);
}

#define TEST_MEML_MAGIC (('M' << 24) | ('E' << 16) | ('M' << 8) | 'L')

static BOOL CheckAllNodesBookkeeping(const void *Allocation, SIZE_T PayloadEnd, SIZE_T CapacityEnd)
{
    const unsigned char *Base = Allocation;
    const unsigned char **Context;
    const TEST_NDR_MEMORY_LIST *MemoryList;
    SIZE_T ContextOffset = Align8(CapacityEnd);
    BOOL Correct = TRUE;

    Context = (const unsigned char **)(Base + ContextOffset);
    if (Context[0] != Base + PayloadEnd ||
        Context[1] != Base ||
        Context[2] != Base + ContextOffset ||
        *(const ULONG *)&Context[3] != 0)
    {
        Correct = FALSE;
    }

    MemoryList = (const TEST_NDR_MEMORY_LIST *)(Base + ContextOffset + 4 * sizeof(void *));
    if (MemoryList->Magic != TEST_MEML_MAGIC ||
        MemoryList->Size != ContextOffset + 4 * sizeof(void *))
    {
        Correct = FALSE;
    }
    return Correct;
}

static SIZE_T UnionArmReserve(ULONG Level)
{
    if (Level == 1)
        return sizeof(ALLOC_BASIC_INFO);
    if (Level == 3)
        return sizeof(ALLOC_LARGE_INFO);
    return 0;
}

static SIZE_T UnionCapacityEnd(ULONG Level, SIZE_T PayloadEnd)
{
    return PayloadEnd + UnionArmReserve(Level);
}

static SIZE_T ExpectedControlAllocationSize(SIZE_T PayloadSize)
{
    return Align8(PayloadSize) + sizeof(TEST_NDR_MEMORY_LIST);
}

static BOOL CheckControlBookkeeping(const void *Allocation, SIZE_T PayloadSize)
{
    const TEST_NDR_MEMORY_LIST *MemoryList;

    MemoryList = (const TEST_NDR_MEMORY_LIST *)((const unsigned char *)Allocation + Align8(PayloadSize));
    return MemoryList->Magic == TEST_MEML_MAGIC && MemoryList->Size == Align8(PayloadSize);
}

static SIZE_T SimpleLayout(const ALLOC_ROOT *Root, SIZE_T *EntriesOffset, SIZE_T *TextOffsets, ULONG TextOffsetCount)
{
    SIZE_T Position = sizeof(ALLOC_ROOT);
    ULONG Index;

    Position = AlignPointerSize(Position);
    *EntriesOffset = Position;
    Position += Root->Count * sizeof(ALLOC_ENTRY);
    for (Index = 0; Index < Root->Count; Index++)
    {
        if (Index < TextOffsetCount)
            TextOffsets[Index] = (SIZE_T)-1;
        if (!Root->Entries[Index].Text)
            continue;
        Position = AlignPointerSize(Position);
        if (Index < TextOffsetCount)
            TextOffsets[Index] = Position;
        Position += (wcslen(Root->Entries[Index].Text) + 1) * sizeof(wchar_t);
    }
    return Position;
}

static wchar_t *DuplicateString(PCWSTR Text)
{
    wchar_t *Copy;
    SIZE_T Size;

    if (!Text)
        return NULL;
    Size = (wcslen(Text) + 1) * sizeof(*Text);
    Copy = MIDL_user_allocate(Size);
    if (Copy)
        memcpy(Copy, Text, Size);
    return Copy;
}

static PCWSTR SimpleText(ULONG Mode, ULONG Index)
{
    static PCWSTR Mode1[] = { L"abc", L"de" };
    static PCWSTR Mode2[] = { L"a", L"bcdef", L"" };
    static PCWSTR Mode3[] = { NULL, L"xy", NULL };

    switch (Mode)
    {
        case 1: return Index < ARRAYSIZE(Mode1) ? Mode1[Index] : NULL;
        case 2: return Index < ARRAYSIZE(Mode2) ? Mode2[Index] : NULL;
        default: return Index < ARRAYSIZE(Mode3) ? Mode3[Index] : NULL;
    }
}

static ULONG SimpleCount(ULONG Mode)
{
    return Mode == 1 ? 2 : 3;
}

static VOID FillSimple(ALLOC_ROOT *Root, ULONG Mode)
{
    ULONG Index;

    Root->Count = SimpleCount(Mode);
    Root->Entries = MIDL_user_allocate(Root->Count * sizeof(*Root->Entries));
    for (Index = 0; Index < Root->Count; Index++)
        Root->Entries[Index].Text = DuplicateString(SimpleText(Mode, Index));
}

static VOID FreeSimpleInput(ALLOC_ROOT *Root)
{
    ULONG Index;

    for (Index = 0; Index < Root->Count; Index++)
        MIDL_user_free(Root->Entries[Index].Text);
    MIDL_user_free(Root->Entries);
    MIDL_user_free(Root);
}

long s_AllocQuerySimple(handle_t BindingHandle, unsigned long Mode, PALLOC_ROOT *Root)
{
    *Root = MIDL_user_allocate(sizeof(**Root));
    if (!*Root)
        return -1;
    FillSimple(*Root, Mode);
    RecordServerSimpleTopology(*Root);
    return 0;
}

long s_AllocSetSimple(handle_t BindingHandle, PALLOC_ROOT Root)
{
    RPC_ALLOC_TRACK RootTrack, ArrayTrack, TextTrack;
    ULONG Index, Result = 0;

    if (!Root)
        return INPUT_BAD_ROOT;

    RecordServerSimpleTopology(Root);

    if (!AllocTrackFindByPtr(Root, &RootTrack))
    {
        Result |= INPUT_BAD_ROOT;
    }
    else
    {
        if (RootTrack.Size != ExpectedControlAllocationSize(sizeof(*Root)))
            Result |= INPUT_BAD_SIZE;
        if (!CheckControlBookkeeping(RootTrack.Ptr, sizeof(*Root)))
            Result |= INPUT_BAD_META;
    }

    if (!AllocTrackFindByPtr(Root->Entries, &ArrayTrack))
    {
        Result |= INPUT_BAD_ARRAY;
    }
    else
    {
        SIZE_T ArrayPayload = Root->Count * sizeof(*Root->Entries);
        if (ArrayTrack.Size != ExpectedControlAllocationSize(ArrayPayload))
            Result |= INPUT_BAD_SIZE;
        if (!CheckControlBookkeeping(ArrayTrack.Ptr, ArrayPayload))
            Result |= INPUT_BAD_META;
    }

    for (Index = 0; Index < Root->Count; Index++)
    {
        if (!Root->Entries[Index].Text)
            continue;
        if (AllocTrackFindByPtr(Root->Entries[Index].Text, &TextTrack))
            Result |= INPUT_BAD_TEXT;
    }
    return Result;
}

static VOID InitCountedString(ALLOC_COUNTED_STRING *String, PCWSTR Text)
{
    String->Length = (unsigned short)(wcslen(Text) * sizeof(wchar_t));
    String->MaximumLength = String->Length + sizeof(wchar_t);
    String->Buffer = DuplicateString(Text);
}

static PALLOC_SID_BLOB CreateSid(ULONG LastSubAuthority)
{
    static const ALLOC_SID_AUTHORITY NtAuthority = { { 0, 0, 0, 0, 0, 5 } };
    PALLOC_SID_BLOB Sid = MIDL_user_allocate(ALLOC_SID_SIZE(4));

    if (!Sid)
        return NULL;
    Sid->Revision = 1;
    Sid->SubAuthorityCount = 4;
    Sid->IdentifierAuthority = NtAuthority;
    Sid->SubAuthority[0] = 21;
    Sid->SubAuthority[1] = 1000;
    Sid->SubAuthority[2] = 2000;
    Sid->SubAuthority[3] = LastSubAuthority;
    return Sid;
}

static VOID InitAllocDomain(ALLOC_DOMAIN_INFO *Domain, ULONG Index)
{
    static PCWSTR Names[] = { L"LIBERNT-PC", L"BUILTIN", L"NT AUTHORITY" };

    InitCountedString(&Domain->Name, Names[Index % ARRAYSIZE(Names)]);
    Domain->Sid = (Index % 2) ? NULL : CreateSid(Index);
}

long s_AllocQueryDomains(handle_t BindingHandle, unsigned long Count, PALLOC_DOMAIN_LIST *List)
{
    ULONG Index;

    *List = MIDL_user_allocate(sizeof(**List));
    if (!*List)
        return -1;
    (*List)->Entries = Count;
    (*List)->MaxEntries = Count + 5;
    (*List)->Domains = MIDL_user_allocate(Count * sizeof((*List)->Domains[0]));
    for (Index = 0; Index < Count; Index++)
        InitAllocDomain(&(*List)->Domains[Index], Index);
    return 0;
}

static VOID FillBasicInfo(ALLOC_BASIC_INFO *Basic)
{
    Basic->Role = 5;
    Basic->Flags = 3;
    Basic->FlatName = DuplicateString(L"LIBERNT");
    Basic->DnsName = DuplicateString(L"libernt.local");
    Basic->ForestName = DuplicateString(L"forest.local");
    Basic->DomainGuid.Data1 = 0x12345678;
    Basic->DomainGuid.Data2 = 0xabcd;
    Basic->DomainGuid.Data3 = 0xef01;
    memcpy(Basic->DomainGuid.Data4, "\x01\x02\x03\x04\x05\x06\x07\x08", 8);
}

long s_AllocQueryUnion(handle_t BindingHandle, unsigned long Level, PALLOC_INFO *Info)
{
    ULONG Index;

    *Info = MIDL_user_allocate(sizeof(**Info));
    if (!*Info)
        return -1;
    if (Level == 1)
    {
        FillBasicInfo(&(*Info)->Basic);
    }
    else if (Level == 3)
    {
        for (Index = 0; Index < ARRAYSIZE((*Info)->Large.Values); Index++)
            (*Info)->Large.Values[Index] = ((hyper)0x11223344 << 16) + Index;
    }
    else
    {
        (*Info)->Value = 0x11223344;
    }
    return 0;
}

long s_AllocQueryEncapsulatedUnion(handle_t BindingHandle, unsigned long Level, PALLOC_ENCAPSULATED_INFO *Info)
{
    ULONG Index;

    *Info = MIDL_user_allocate(sizeof(**Info));
    if (!*Info)
        return -1;
    (*Info)->Level = Level;
    if (Level == 1)
    {
        FillBasicInfo(&(*Info)->Inner.Basic);
    }
    else if (Level == 3)
    {
        for (Index = 0; Index < ARRAYSIZE((*Info)->Inner.Large.Values); Index++)
            (*Info)->Inner.Large.Values[Index] = ((hyper)0x11223344 << 16) + Index;
    }
    else
    {
        (*Info)->Inner.Value = 0x11223344;
    }
    return 0;
}

static VOID TestAllocQuerySimple(ULONG Mode)
{
    ALLOC_ROOT *Root = NULL;
    RPC_ALLOC_TRACK Track;
    SIZE_T EntriesOffset = 0, TextOffsets[3] = { 0, 0, 0 }, PayloadEnd = 0;
    DWORD ThreadId = GetCurrentThreadId();
    ULONG Code = 0, Index, Count;
    long Ret = -1;

    RpcTestAllocTrackReset();
    ResetServerSimpleTopology();
    RpcTryExcept
    {
        Ret = AllocQuerySimple(AllocBinding, Mode, &Root);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept

    ok(Code == 0, "AllocQuerySimple(%lu) raised %lu\n", Mode, Code);
    ok(Ret == 0, "AllocQuerySimple(%lu) returned %ld\n", Mode, Ret);
    ok(Root != NULL, "AllocQuerySimple(%lu) returned no root\n", Mode);
    Count = RpcTestAllocTrackCountForThread(ThreadId);
    ok(Count == 1, "AllocQuerySimple(%lu) caused %lu client allocations instead of one\n", Mode, Count);
    ok(CheckServerSimpleFreeTopology(), "AllocQuerySimple(%lu): server free topology differs\n", Mode);
    if (!Root)
        goto out;
    PayloadEnd = SimpleLayout(Root, &EntriesOffset, TextOffsets, ARRAYSIZE(TextOffsets));
    if (Count == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        ok((unsigned char *)Root == (unsigned char *)Track.Ptr,
           "AllocQuerySimple(%lu): root %p, allocation %p\n", Mode, Root, Track.Ptr);
        ok(Track.Size == ExpectedAllocationSize(PayloadEnd),
           "AllocQuerySimple(%lu): allocation size %Iu, expected %Iu (payload end %Iu)\n",
           Mode, (UINT_PTR)Track.Size, (UINT_PTR)ExpectedAllocationSize(PayloadEnd), (UINT_PTR)PayloadEnd);
        ok((unsigned char *)Root->Entries == (unsigned char *)Track.Ptr + EntriesOffset,
           "AllocQuerySimple(%lu): entries offset %Id, expected %Iu\n",
           Mode, (INT_PTR)((unsigned char *)Root->Entries - (unsigned char *)Root), (INT_PTR)EntriesOffset);
        ok(CheckAllNodesBookkeeping(Track.Ptr, PayloadEnd, PayloadEnd),
           "AllocQuerySimple(%lu): allocation bookkeeping differs\n", Mode);
        for (Index = 0; Index < Root->Count && Index < ARRAYSIZE(TextOffsets); Index++)
        {
            if (!Root->Entries[Index].Text)
            {
                ok(SimpleText(Mode, Index) == NULL, "AllocQuerySimple(%lu): text %lu unexpectedly NULL\n", Mode, Index);
                continue;
            }
            ok((unsigned char *)Root->Entries[Index].Text == (unsigned char *)Track.Ptr + TextOffsets[Index],
               "AllocQuerySimple(%lu): text %lu offset %Id, expected %Iu\n",
               Mode, Index, (INT_PTR)((unsigned char *)Root->Entries[Index].Text - (unsigned char *)Root), (INT_PTR)TextOffsets[Index]);
            ok(!wcscmp(Root->Entries[Index].Text, SimpleText(Mode, Index)),
               "AllocQuerySimple(%lu): text %lu differs\n", Mode, Index);
        }
    }
    MIDL_user_free(Root);
out:
    RpcTestAllocTrackFreeForThread(ThreadId);
    RpcTestAllocTrackFinish();
}

static BOOL CheckServerSimpleInputFreed(ULONG *State)
{
    ULONG NodeIndex, TrackIndex;
    BOOL Correct = TRUE;

    *State = 0;
    if (ServerSimpleNodeCount < 2)
        return FALSE;

    AllocTrackEnsureLock();
    EnterCriticalSection(&AllocTrackLock);
    for (NodeIndex = 0; NodeIndex < 2; NodeIndex++)
    {
        RPC_ALLOC_TRACK *Track = NULL;

        for (TrackIndex = 0; TrackIndex < AllocTrackCount; TrackIndex++)
        {
            if (ServerSimpleNodeSequences[NodeIndex] &&
                AllocTracks[TrackIndex].Sequence == ServerSimpleNodeSequences[NodeIndex])
            {
                Track = &AllocTracks[TrackIndex];
                break;
            }
        }
        if (Track)
        {
            *State |= 1u << (NodeIndex * 2);
            if (Track->Freed)
                *State |= 2u << (NodeIndex * 2);
        }
        if (!Track || !Track->Freed)
            Correct = FALSE;
    }
    LeaveCriticalSection(&AllocTrackLock);
    return Correct;
}

static VOID TestAllocSetSimple(ULONG Mode)
{
    ALLOC_ROOT *Root;
    ULONG Code = 0, InputFreeState = 0;
    long Ret = -1;

    Root = MIDL_user_allocate(sizeof(*Root));
    FillSimple(Root, Mode);
    RpcTestAllocTrackReset();
    ResetServerSimpleTopology();
    RpcTryExcept
    {
        Ret = AllocSetSimple(AllocBinding, Root);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept
    ok(Code == 0, "AllocSetSimple(%lu) raised %lu\n", Mode, Code);
    ok(Ret == 0, "AllocSetSimple(%lu) server topology mismatch bits 0x%lx\n", Mode, Ret);
    ok(CheckServerSimpleInputFreed(&InputFreeState),
       "AllocSetSimple(%lu): server input nodes were not freed node-by-node, state 0x%lx\n",
       Mode, InputFreeState);
    RpcTestAllocTrackFinish();
    FreeSimpleInput(Root);
}

static BOOL SidEquals(const ALLOC_SID_BLOB *Sid, ULONG LastSubAuthority)
{
    return Sid && Sid->Revision == 1 && Sid->SubAuthorityCount == 4 &&
           Sid->SubAuthority[0] == 21 && Sid->SubAuthority[1] == 1000 &&
           Sid->SubAuthority[2] == 2000 && Sid->SubAuthority[3] == LastSubAuthority;
}

static BOOL PointerInside(const unsigned char *Base, SIZE_T Limit, const void *Pointer)
{
    const unsigned char *BytePointer = Pointer;

    if (!Pointer)
        return TRUE;
    return BytePointer >= Base && (SIZE_T)(BytePointer - Base) < Limit;
}

static SIZE_T DomainLayout(const ALLOC_DOMAIN_LIST *List, SIZE_T *DomainsOffset,
                           SIZE_T *NameOffsets, SIZE_T *SidOffsets, ULONG OffsetCapacity)
{
    SIZE_T Position = sizeof(ALLOC_DOMAIN_LIST);
    ULONG Index;

    Position = AlignPointerSize(Position);
    *DomainsOffset = Position;
    Position += List->Entries * sizeof(ALLOC_DOMAIN_INFO);
    for (Index = 0; Index < List->Entries; Index++)
    {
        if (Index < OffsetCapacity)
        {
            NameOffsets[Index] = (SIZE_T)-1;
            SidOffsets[Index] = (SIZE_T)-1;
        }
        if (List->Domains[Index].Name.Buffer)
        {
            Position = AlignPointerSize(Position);
            if (Index < OffsetCapacity)
                NameOffsets[Index] = Position;
            Position += List->Domains[Index].Name.MaximumLength;
        }
        if (List->Domains[Index].Sid)
        {
            Position = AlignPointerSize(Position);
            if (Index < OffsetCapacity)
                SidOffsets[Index] = Position;
            Position += ALLOC_SID_SIZE(List->Domains[Index].Sid->SubAuthorityCount);
        }
    }
    return Position;
}

static SIZE_T BasicInfoLayout(const ALLOC_BASIC_INFO *Basic, SIZE_T Position, SIZE_T *TextOffsets, ULONG OffsetCapacity)
{
    ULONG Index;

    for (Index = 0; Index < OffsetCapacity; Index++)
        TextOffsets[Index] = (SIZE_T)-1;
    if (Basic->FlatName)
    {
        Position = AlignPointerSize(Position);
        if (OffsetCapacity > 0)
            TextOffsets[0] = Position;
        Position += (wcslen(Basic->FlatName) + 1) * sizeof(wchar_t);
    }
    if (Basic->DnsName)
    {
        Position = AlignPointerSize(Position);
        if (OffsetCapacity > 1)
            TextOffsets[1] = Position;
        Position += (wcslen(Basic->DnsName) + 1) * sizeof(wchar_t);
    }
    if (Basic->ForestName)
    {
        Position = AlignPointerSize(Position);
        if (OffsetCapacity > 2)
            TextOffsets[2] = Position;
        Position += (wcslen(Basic->ForestName) + 1) * sizeof(wchar_t);
    }
    return Position;
}

static SIZE_T UnionLayout(const ALLOC_INFO *Info, ULONG Level, SIZE_T *TextOffsets, ULONG OffsetCapacity)
{
    SIZE_T Position = sizeof(ALLOC_INFO);

    if (Level != 1)
    {
        ULONG Index;

        for (Index = 0; Index < OffsetCapacity; Index++)
            TextOffsets[Index] = (SIZE_T)-1;
        return Position;
    }
    return BasicInfoLayout(&Info->Basic, Position, TextOffsets, OffsetCapacity);
}

static SIZE_T EncapsulatedUnionLayout(const ALLOC_ENCAPSULATED_INFO *Info, SIZE_T *TextOffsets, ULONG OffsetCapacity)
{
    if (Info->Level != 1)
    {
        ULONG Index;

        for (Index = 0; Index < OffsetCapacity; Index++)
            TextOffsets[Index] = (SIZE_T)-1;
        return sizeof(*Info);
    }
    return BasicInfoLayout(&Info->Inner.Basic, sizeof(*Info), TextOffsets, OffsetCapacity);
}

static VOID TestAllocQueryDomains(ULONG Count)
{
    static PCWSTR Names[] = { L"LIBERNT-PC", L"BUILTIN", L"NT AUTHORITY" };
    ALLOC_DOMAIN_LIST *List = NULL;
    RPC_ALLOC_TRACK Track;
    DWORD ThreadId = GetCurrentThreadId();
    ULONG Code = 0, Index, AllocationCount;
    long Ret = -1;
    BOOL Inside = TRUE, Contents = TRUE;
    SIZE_T DomainsOffset = 0, PayloadEnd = 0;
    SIZE_T NameOffsets[3] = { 0, 0, 0 }, SidOffsets[3] = { 0, 0, 0 };

    RpcTestAllocTrackReset();
    RpcTryExcept
    {
        Ret = AllocQueryDomains(AllocBinding, Count, &List);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept

    ok(Code == 0, "AllocQueryDomains(%lu) raised %lu\n", Count, Code);
    ok(Ret == 0, "AllocQueryDomains(%lu) returned %ld\n", Count, Ret);
    ok(List != NULL, "AllocQueryDomains(%lu) returned no list\n", Count);
    AllocationCount = RpcTestAllocTrackCountForThread(ThreadId);
    ok(AllocationCount == 1, "AllocQueryDomains(%lu) caused %lu client allocations instead of one\n",
       Count, AllocationCount);
    if (!List)
        goto out;
    ok(List->Entries == Count, "AllocQueryDomains(%lu): entries %lu\n", Count, List->Entries);
    ok(List->MaxEntries == Count + 5, "AllocQueryDomains(%lu): MaxEntries %lu\n", Count, List->MaxEntries);
    for (Index = 0; Index < List->Entries && Index < Count; Index++)
    {
        PCWSTR ExpectedName = Names[Index % ARRAYSIZE(Names)];
        ALLOC_DOMAIN_INFO *Domain = &List->Domains[Index];

        if (!Domain->Name.Buffer ||
            Domain->Name.Length != wcslen(ExpectedName) * sizeof(wchar_t) ||
            wcsncmp(Domain->Name.Buffer, ExpectedName, Domain->Name.Length / sizeof(wchar_t)) ||
            Domain->Name.MaximumLength != Domain->Name.Length + sizeof(wchar_t))
        {
            Contents = FALSE;
        }
        if ((Index % 2) != 0)
        {
            if (Domain->Sid)
                Contents = FALSE;
        }
        else if (!SidEquals(Domain->Sid, Index))
        {
            Contents = FALSE;
        }
    }
    ok(Contents, "AllocQueryDomains(%lu): returned contents differ\n", Count);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        SIZE_T Limit = Track.Size - sizeof(TEST_NDR_MEMORY_LIST) - 4 * sizeof(void *);
        unsigned char *Base = Track.Ptr;

        if ((unsigned char *)List != Base || !PointerInside(Base, Limit, List->Domains))
            Inside = FALSE;
        for (Index = 0; Index < List->Entries && Index < Count; Index++)
        {
            if (!PointerInside(Base, Limit, List->Domains[Index].Name.Buffer) ||
                !PointerInside(Base, Limit, List->Domains[Index].Sid))
            {
                Inside = FALSE;
            }
        }
    }
    ok(Inside, "AllocQueryDomains(%lu): not all nodes are inside the root allocation\n", Count);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track) && List->Entries <= 3)
    {
        PayloadEnd = DomainLayout(List, &DomainsOffset, NameOffsets, SidOffsets, ARRAYSIZE(NameOffsets));
        ok(Track.Size == ExpectedAllocationSize(PayloadEnd),
           "AllocQueryDomains(%lu): allocation size %Iu, expected %Iu (payload end %Iu)\n",
           Count, (UINT_PTR)Track.Size, (UINT_PTR)ExpectedAllocationSize(PayloadEnd), (UINT_PTR)PayloadEnd);
        ok((unsigned char *)List->Domains == (unsigned char *)Track.Ptr + DomainsOffset,
           "AllocQueryDomains(%lu): domains offset %Id, expected %Iu\n",
           Count, (INT_PTR)((unsigned char *)List->Domains - (unsigned char *)List), (INT_PTR)DomainsOffset);
        ok(CheckAllNodesBookkeeping(Track.Ptr, PayloadEnd, PayloadEnd),
           "AllocQueryDomains(%lu): allocation bookkeeping differs\n", Count);
        for (Index = 0; Index < List->Entries; Index++)
        {
            if (List->Domains[Index].Name.Buffer)
            {
                ok((unsigned char *)List->Domains[Index].Name.Buffer == (unsigned char *)Track.Ptr + NameOffsets[Index],
                   "AllocQueryDomains(%lu): name %lu offset %Id, expected %Iu\n",
                   Count, Index, (INT_PTR)((unsigned char *)List->Domains[Index].Name.Buffer - (unsigned char *)List),
                   (INT_PTR)NameOffsets[Index]);
            }
            if (List->Domains[Index].Sid)
            {
                ok((unsigned char *)List->Domains[Index].Sid == (unsigned char *)Track.Ptr + SidOffsets[Index],
                   "AllocQueryDomains(%lu): sid %lu offset %Id, expected %Iu\n",
                   Count, Index, (INT_PTR)((unsigned char *)List->Domains[Index].Sid - (unsigned char *)List),
                   (INT_PTR)SidOffsets[Index]);
            }
        }
    }
    MIDL_user_free(List);
out:
    RpcTestAllocTrackFreeForThread(ThreadId);
    RpcTestAllocTrackFinish();
}

static VOID TestAllocQueryUnion(ULONG Level)
{
    ALLOC_INFO *Info = NULL;
    RPC_ALLOC_TRACK Track;
    DWORD ThreadId = GetCurrentThreadId();
    ULONG Code = 0, AllocationCount;
    long Ret = -1;
    BOOL Inside = TRUE, Contents = TRUE;
    SIZE_T TextOffsets[3] = { 0, 0, 0 }, PayloadEnd = 0, CapacityEnd;

    RpcTestAllocTrackReset();
    RpcTryExcept
    {
        Ret = AllocQueryUnion(AllocBinding, Level, &Info);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept

    ok(Code == 0, "AllocQueryUnion(%lu) raised %lu\n", Level, Code);
    ok(Ret == 0, "AllocQueryUnion(%lu) returned %ld\n", Level, Ret);
    ok(Info != NULL, "AllocQueryUnion(%lu) returned no data\n", Level);
    AllocationCount = RpcTestAllocTrackCountForThread(ThreadId);
    ok(AllocationCount == 1, "AllocQueryUnion(%lu) caused %lu client allocations instead of one\n",
       Level, AllocationCount);
    if (!Info)
        goto out;
    if (Level == 1)
    {
        if (Info->Basic.Role != 5 || Info->Basic.Flags != 3 ||
            !Info->Basic.FlatName || wcscmp(Info->Basic.FlatName, L"LIBERNT") ||
            !Info->Basic.DnsName || wcscmp(Info->Basic.DnsName, L"libernt.local") ||
            !Info->Basic.ForestName || wcscmp(Info->Basic.ForestName, L"forest.local") ||
            Info->Basic.DomainGuid.Data1 != 0x12345678 ||
            Info->Basic.DomainGuid.Data2 != 0xabcd ||
            Info->Basic.DomainGuid.Data3 != 0xef01)
        {
            Contents = FALSE;
        }
    }
    else if (Level == 3)
    {
        ULONG Index;

        for (Index = 0; Index < ARRAYSIZE(Info->Large.Values); Index++)
        {
            if (Info->Large.Values[Index] != (((hyper)0x11223344 << 16) + Index))
            {
                Contents = FALSE;
                break;
            }
        }
    }
    else if (Info->Value != 0x11223344)
    {
        Contents = FALSE;
    }
    ok(Contents, "AllocQueryUnion(%lu): returned contents differ\n", Level);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        SIZE_T Limit = Track.Size - sizeof(TEST_NDR_MEMORY_LIST) - 4 * sizeof(void *);
        unsigned char *Base = Track.Ptr;

        if ((unsigned char *)Info != Base)
            Inside = FALSE;
        if (Level == 1 &&
            (!PointerInside(Base, Limit, Info->Basic.FlatName) ||
             !PointerInside(Base, Limit, Info->Basic.DnsName) ||
             !PointerInside(Base, Limit, Info->Basic.ForestName)))
        {
            Inside = FALSE;
        }
    }
    ok(Inside, "AllocQueryUnion(%lu): not all nodes are inside the root allocation\n", Level);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        PayloadEnd = UnionLayout(Info, Level, TextOffsets, ARRAYSIZE(TextOffsets));
        CapacityEnd = UnionCapacityEnd(Level, PayloadEnd);
        ok(Track.Size == ExpectedAllocationSize(CapacityEnd),
           "AllocQueryUnion(%lu): allocation size %Iu, expected %Iu (payload end %Iu, capacity end %Iu)\n",
           Level, (UINT_PTR)Track.Size, (UINT_PTR)ExpectedAllocationSize(CapacityEnd), (UINT_PTR)PayloadEnd, (UINT_PTR)CapacityEnd);
        ok(CheckAllNodesBookkeeping(Track.Ptr, PayloadEnd, CapacityEnd),
           "AllocQueryUnion(%lu): allocation bookkeeping differs\n", Level);
        if (Level == 1)
        {
            if (Info->Basic.FlatName)
            {
                ok((unsigned char *)Info->Basic.FlatName == (unsigned char *)Track.Ptr + TextOffsets[0],
                   "AllocQueryUnion(%lu): flat name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Basic.FlatName - (unsigned char *)Info), (INT_PTR)TextOffsets[0]);
            }
            if (Info->Basic.DnsName)
            {
                ok((unsigned char *)Info->Basic.DnsName == (unsigned char *)Track.Ptr + TextOffsets[1],
                   "AllocQueryUnion(%lu): DNS name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Basic.DnsName - (unsigned char *)Info), (INT_PTR)TextOffsets[1]);
            }
            if (Info->Basic.ForestName)
            {
                ok((unsigned char *)Info->Basic.ForestName == (unsigned char *)Track.Ptr + TextOffsets[2],
                   "AllocQueryUnion(%lu): forest name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Basic.ForestName - (unsigned char *)Info), (INT_PTR)TextOffsets[2]);
            }
        }
    }
    MIDL_user_free(Info);
out:
    RpcTestAllocTrackFreeForThread(ThreadId);
    RpcTestAllocTrackFinish();
}

static VOID TestAllocQuerySimpleAllocationFailure(VOID)
{
    ALLOC_ROOT *Root = (ALLOC_ROOT *)(ULONG_PTR)1;
    DWORD ThreadId = GetCurrentThreadId();
    ULONG Code = 0, Count;
    long Ret = -1;

    RpcTestAllocTrackReset();
    RpcTestAllocFailNext(ThreadId);
    RpcTryExcept
    {
        Ret = AllocQuerySimple(AllocBinding, 1, &Root);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept
    RpcTestAllocFailClear();

    Count = RpcTestAllocTrackCountForThread(ThreadId);
    ok(Code == RPC_X_NO_MEMORY, "AllocQuerySimple allocation failure raised %lu\n", Code);
    ok(Ret == -1, "AllocQuerySimple allocation failure returned %ld\n", Ret);
    ok(Root == (ALLOC_ROOT *)(ULONG_PTR)1, "AllocQuerySimple allocation failure changed root to %p\n", Root);
    ok(Count == 0, "AllocQuerySimple allocation failure left %lu client allocations\n", Count);
    RpcTestAllocTrackFinish();
}

static VOID TestAllocQueryEncapsulatedUnion(ULONG Level)
{
    ALLOC_ENCAPSULATED_INFO *Info = NULL;
    RPC_ALLOC_TRACK Track;
    DWORD ThreadId = GetCurrentThreadId();
    ULONG Code = 0, AllocationCount;
    long Ret = -1;
    BOOL Inside = TRUE, Contents = TRUE;
    SIZE_T TextOffsets[3] = { 0, 0, 0 }, PayloadEnd = 0, CapacityEnd;

    RpcTestAllocTrackReset();
    RpcTryExcept
    {
        Ret = AllocQueryEncapsulatedUnion(AllocBinding, Level, &Info);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = RpcExceptionCode();
    }
    RpcEndExcept

    ok(Code == 0, "AllocQueryEncapsulatedUnion(%lu) raised %lu\n", Level, Code);
    ok(Ret == 0, "AllocQueryEncapsulatedUnion(%lu) returned %ld\n", Level, Ret);
    ok(Info != NULL, "AllocQueryEncapsulatedUnion(%lu) returned no data\n", Level);
    AllocationCount = RpcTestAllocTrackCountForThread(ThreadId);
    ok(AllocationCount == 1, "AllocQueryEncapsulatedUnion(%lu) caused %lu client allocations instead of one\n",
       Level, AllocationCount);
    if (!Info)
        goto out;
    if (Info->Level != Level)
        Contents = FALSE;
    if (Level == 1)
    {
        if (Info->Inner.Basic.Role != 5 || Info->Inner.Basic.Flags != 3 ||
            !Info->Inner.Basic.FlatName || wcscmp(Info->Inner.Basic.FlatName, L"LIBERNT") ||
            !Info->Inner.Basic.DnsName || wcscmp(Info->Inner.Basic.DnsName, L"libernt.local") ||
            !Info->Inner.Basic.ForestName || wcscmp(Info->Inner.Basic.ForestName, L"forest.local") ||
            Info->Inner.Basic.DomainGuid.Data1 != 0x12345678 ||
            Info->Inner.Basic.DomainGuid.Data2 != 0xabcd ||
            Info->Inner.Basic.DomainGuid.Data3 != 0xef01)
        {
            Contents = FALSE;
        }
    }
    else if (Level == 3)
    {
        ULONG Index;

        for (Index = 0; Index < ARRAYSIZE(Info->Inner.Large.Values); Index++)
        {
            if (Info->Inner.Large.Values[Index] != (((hyper)0x11223344 << 16) + Index))
            {
                Contents = FALSE;
                break;
            }
        }
    }
    else if (Info->Inner.Value != 0x11223344)
    {
        Contents = FALSE;
    }
    ok(Contents, "AllocQueryEncapsulatedUnion(%lu): returned contents differ\n", Level);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        SIZE_T Limit = Track.Size - sizeof(TEST_NDR_MEMORY_LIST) - 4 * sizeof(void *);
        unsigned char *Base = Track.Ptr;

        if ((unsigned char *)Info != Base)
            Inside = FALSE;
        if (Level == 1 &&
            (!PointerInside(Base, Limit, Info->Inner.Basic.FlatName) ||
             !PointerInside(Base, Limit, Info->Inner.Basic.DnsName) ||
             !PointerInside(Base, Limit, Info->Inner.Basic.ForestName)))
        {
            Inside = FALSE;
        }
    }
    ok(Inside, "AllocQueryEncapsulatedUnion(%lu): not all nodes are inside the root allocation\n", Level);
    if (AllocationCount == 1 && RpcTestAllocTrackGetForThread(ThreadId, 0, &Track))
    {
        PayloadEnd = EncapsulatedUnionLayout(Info, TextOffsets, ARRAYSIZE(TextOffsets));
        CapacityEnd = PayloadEnd + UnionArmReserve(Level);
        ok(Track.Size == ExpectedAllocationSize(CapacityEnd),
           "AllocQueryEncapsulatedUnion(%lu): allocation size %Iu, expected %Iu (payload end %Iu, capacity end %Iu)\n",
           Level, (UINT_PTR)Track.Size, (UINT_PTR)ExpectedAllocationSize(CapacityEnd), (UINT_PTR)PayloadEnd, (UINT_PTR)CapacityEnd);
        ok(CheckAllNodesBookkeeping(Track.Ptr, PayloadEnd, CapacityEnd),
           "AllocQueryEncapsulatedUnion(%lu): allocation bookkeeping differs\n", Level);
        if (Level == 1)
        {
            if (Info->Inner.Basic.FlatName)
            {
                ok((unsigned char *)Info->Inner.Basic.FlatName == (unsigned char *)Track.Ptr + TextOffsets[0],
                   "AllocQueryEncapsulatedUnion(%lu): flat name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Inner.Basic.FlatName - (unsigned char *)Info), (INT_PTR)TextOffsets[0]);
            }
            if (Info->Inner.Basic.DnsName)
            {
                ok((unsigned char *)Info->Inner.Basic.DnsName == (unsigned char *)Track.Ptr + TextOffsets[1],
                   "AllocQueryEncapsulatedUnion(%lu): DNS name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Inner.Basic.DnsName - (unsigned char *)Info), (INT_PTR)TextOffsets[1]);
            }
            if (Info->Inner.Basic.ForestName)
            {
                ok((unsigned char *)Info->Inner.Basic.ForestName == (unsigned char *)Track.Ptr + TextOffsets[2],
                   "AllocQueryEncapsulatedUnion(%lu): forest name offset %Id, expected %Iu\n",
                   Level, (INT_PTR)((unsigned char *)Info->Inner.Basic.ForestName - (unsigned char *)Info), (INT_PTR)TextOffsets[2]);
            }
        }
    }
    MIDL_user_free(Info);
out:
    RpcTestAllocTrackFreeForThread(ThreadId);
    RpcTestAllocTrackFinish();
}

START_TEST(AllocateAllNodes)
{
    RPC_WSTR StringBinding = NULL;
    RPC_STATUS Status;

    Status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT, (RPC_WSTR)ALLOC_ENDPOINT, NULL);
    ok(Status == RPC_S_OK, "RpcServerUseProtseqEpW returned %ld\n", Status);
    Status = RpcServerRegisterIf(s_AllocateAllNodes_v1_0_s_ifspec, NULL, NULL);
    ok(Status == RPC_S_OK, "RpcServerRegisterIf returned %ld\n", Status);
    Status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    ok(Status == RPC_S_OK, "RpcServerListen returned %ld\n", Status);
    if (Status != RPC_S_OK)
        return;

    Status = RpcStringBindingComposeW(NULL, (RPC_WSTR)L"ncalrpc", NULL, (RPC_WSTR)ALLOC_ENDPOINT, NULL, &StringBinding);
    ok(Status == RPC_S_OK, "RpcStringBindingComposeW returned %ld\n", Status);
    Status = RpcBindingFromStringBindingW(StringBinding, &AllocBinding);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %ld\n", Status);
    RpcStringFreeW(&StringBinding);

    if (Status == RPC_S_OK)
    {
        TestAllocQuerySimple(1);
        TestAllocQuerySimple(2);
        TestAllocQuerySimple(3);
        TestAllocQuerySimpleAllocationFailure();
        TestAllocSetSimple(1);
        TestAllocQueryDomains(1);
        TestAllocQueryDomains(3);
        TestAllocQueryUnion(1);
        TestAllocQueryUnion(2);
        TestAllocQueryUnion(3);
        TestAllocQueryEncapsulatedUnion(1);
        TestAllocQueryEncapsulatedUnion(2);
        TestAllocQueryEncapsulatedUnion(3);
        RpcBindingFree(&AllocBinding);
    }

    Status = RpcMgmtStopServerListening(NULL);
    ok(Status == RPC_S_OK, "RpcMgmtStopServerListening returned %ld\n", Status);
    Status = RpcMgmtWaitServerListen();
    ok(Status == RPC_S_OK, "RpcMgmtWaitServerListen returned %ld\n", Status);
    Status = RpcServerUnregisterIf(NULL, NULL, FALSE);
    ok(Status == RPC_S_OK, "RpcServerUnregisterIf returned %ld\n", Status);
}
