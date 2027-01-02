/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sorted lists of owned address ranges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RANGE_TAG 'gRtR'

#define RANGE_PRIVATE_MERGED 0x0001

#define RANGE_QUERY_SHARED_OK 0x00000001
#define RANGE_QUERY_NULL_CONFLICT_OK 0x00000002

#define RangeEntry(Link) CONTAINING_RECORD((Link), RTLP_RANGE_LIST_ENTRY, ListEntry)

static
BOOLEAN
RtlpRangeIsMerged(
    _In_ const RTLP_RANGE_LIST_ENTRY *Entry)
{
    return (Entry->PrivateFlags & RANGE_PRIVATE_MERGED) != 0;
}

static
BOOLEAN
RtlpRangesIntersect(
    _In_ const RTLP_RANGE_LIST_ENTRY *Entry,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    return Entry->Start <= End && Start <= Entry->End;
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpAllocateRange(
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _In_ UCHAR Attributes,
    _In_ UCHAR PublicFlags,
    _In_opt_ PVOID UserData,
    _In_opt_ PVOID Owner)
{
    PRTLP_RANGE_LIST_ENTRY Entry;

    ASSERT(Start <= End);

    Entry = RtlpAllocateMemory(sizeof(*Entry), RANGE_TAG);
    if (Entry == NULL)
        return NULL;

    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->Start = Start;
    Entry->End = End;
    Entry->Allocated.UserData = UserData;
    Entry->Allocated.Owner = Owner;
    Entry->Attributes = Attributes;
    Entry->PublicFlags = PublicFlags;
    InitializeListHead(&Entry->ListEntry);
    return Entry;
}

static
VOID
RtlpFreeRange(
    _In_ PRTLP_RANGE_LIST_ENTRY Entry)
{
    if (RtlpRangeIsMerged(Entry))
    {
        while (!IsListEmpty(&Entry->Merged.ListHead))
            RtlpFreeMemory(RangeEntry(RemoveHeadList(&Entry->Merged.ListHead)), RANGE_TAG);
    }
    RtlpFreeMemory(Entry, RANGE_TAG);
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpCopyRange(
    _In_ PRTLP_RANGE_LIST_ENTRY Entry)
{
    PRTLP_RANGE_LIST_ENTRY Copy, Part;
    PLIST_ENTRY Link;

    Copy = RtlpAllocateMemory(sizeof(*Copy), RANGE_TAG);
    if (Copy == NULL)
        return NULL;

    *Copy = *Entry;
    InitializeListHead(&Copy->ListEntry);
    if (!RtlpRangeIsMerged(Entry))
        return Copy;

    InitializeListHead(&Copy->Merged.ListHead);
    for (Link = Entry->Merged.ListHead.Flink; Link != &Entry->Merged.ListHead; Link = Link->Flink)
    {
        Part = RtlpAllocateMemory(sizeof(*Part), RANGE_TAG);
        if (Part == NULL)
        {
            RtlpFreeRange(Copy);
            return NULL;
        }
        *Part = *RangeEntry(Link);
        InsertTailList(&Copy->Merged.ListHead, &Part->ListEntry);
    }
    return Copy;
}

static
VOID
RtlpInsertSorted(
    _In_ PLIST_ENTRY Head,
    _In_ PRTLP_RANGE_LIST_ENTRY Entry)
{
    PLIST_ENTRY Link;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        if (Entry->Start < RangeEntry(Link)->Start)
            break;
    }
    InsertTailList(Link, &Entry->ListEntry);
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpWrapRange(
    _In_ PRTLP_RANGE_LIST_ENTRY Entry)
{
    PRTLP_RANGE_LIST_ENTRY Group;

    ASSERT(!RtlpRangeIsMerged(Entry));

    Group = RtlpAllocateRange(Entry->Start, Entry->End, Entry->Attributes, Entry->PublicFlags & RTL_RANGE_SHARED, NULL, NULL);
    if (Group == NULL)
        return NULL;

    Group->PrivateFlags = RANGE_PRIVATE_MERGED;
    InitializeListHead(&Group->Merged.ListHead);
    InsertHeadList(&Entry->ListEntry, &Group->ListEntry);
    RemoveEntryList(&Entry->ListEntry);
    InsertTailList(&Group->Merged.ListHead, &Entry->ListEntry);
    return Group;
}

static
VOID
RtlpAbsorbRange(
    _In_ PRTLP_RANGE_LIST_ENTRY Group,
    _In_ PRTLP_RANGE_LIST_ENTRY Entry)
{
    ASSERT(RtlpRangeIsMerged(Group));
    ASSERT(!RtlpRangeIsMerged(Entry));

    if (Entry->Start < Group->Start)
        Group->Start = Entry->Start;
    if (Entry->End > Group->End)
        Group->End = Entry->End;
    if (!(Entry->PublicFlags & RTL_RANGE_SHARED))
        Group->PublicFlags &= ~RTL_RANGE_SHARED;
    RtlpInsertSorted(&Group->Merged.ListHead, Entry);
}

static
BOOLEAN
RtlpResolveConflicts(
    _Inout_ PRTLP_RANGE_LIST_ENTRY Current,
    _Inout_ PRTLP_RANGE_LIST_ENTRY Entry,
    _In_ BOOLEAN Mark)
{
    PRTLP_RANGE_LIST_ENTRY Part = Current;
    PLIST_ENTRY Link = NULL;
    BOOLEAN Conflict = FALSE;

    if (RtlpRangeIsMerged(Current))
        Link = Current->Merged.ListHead.Flink;

    do
    {
        if (Link != NULL)
        {
            Part = RangeEntry(Link);
            Link = Link->Flink;
        }

        if (!RtlpRangesIntersect(Part, Entry->Start, Entry->End) ||
            ((Entry->PublicFlags & RTL_RANGE_SHARED) && (Part->PublicFlags & RTL_RANGE_SHARED)))
        {
            continue;
        }

        Conflict = TRUE;
        if (Mark)
        {
            Part->PublicFlags |= RTL_RANGE_CONFLICT;
            Entry->PublicFlags |= RTL_RANGE_CONFLICT;
        }
    } while (Link != NULL && Link != &Current->Merged.ListHead);

    return Conflict;
}

static
NTSTATUS
RtlpInsertRange(
    _In_ PLIST_ENTRY Head,
    _In_ PRTLP_RANGE_LIST_ENTRY Entry,
    _In_ ULONG Flags)
{
    PRTLP_RANGE_LIST_ENTRY Group, Current;
    PLIST_ENTRY Link, Next;
    PLIST_ENTRY First, Scan;

    ASSERT(!RtlpRangeIsMerged(Entry));

    for (First = Head->Flink; First != Head; First = First->Flink)
    {
        if (Entry->Start <= RangeEntry(First)->End)
            break;
    }

    if (First == Head || Entry->End < RangeEntry(First)->Start)
    {
        InsertTailList(First, &Entry->ListEntry);
        return STATUS_SUCCESS;
    }

    for (Link = First; Link != Head; Link = Link->Flink)
    {
        Current = RangeEntry(Link);
        if (!RtlpRangesIntersect(Current, Entry->Start, Entry->End))
            break;
        if (RtlpResolveConflicts(Current, Entry, (Flags & RTL_RANGE_LIST_ADD_IF_CONFLICT) != 0) &&
            !(Flags & RTL_RANGE_LIST_ADD_IF_CONFLICT))
        {
            return STATUS_RANGE_LIST_CONFLICT;
        }
    }

    Group = RangeEntry(First);
    if (!RtlpRangeIsMerged(Group))
    {
        Group = RtlpWrapRange(Group);
        if (Group == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (Link = Group->ListEntry.Flink; Link != Head; Link = Next)
    {
        Next = Link->Flink;
        Current = RangeEntry(Link);
        if (!RtlpRangesIntersect(Current, Entry->Start, Entry->End))
            break;

        RemoveEntryList(Link);
        if (!RtlpRangeIsMerged(Current))
        {
            RtlpAbsorbRange(Group, Current);
            continue;
        }
        while (!IsListEmpty(&Current->Merged.ListHead))
        {
            Scan = RemoveHeadList(&Current->Merged.ListHead);
            RtlpAbsorbRange(Group, RangeEntry(Scan));
        }
        RtlpFreeRange(Current);
    }

    RtlpAbsorbRange(Group, Entry);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpSplitGroup(
    _In_ PRTLP_RANGE_LIST_ENTRY Group)
{
    PRTLP_RANGE_LIST_ENTRY Entry;
    LIST_ENTRY Parts;
    PLIST_ENTRY Link, Position;
    NTSTATUS Status;

    ASSERT(RtlpRangeIsMerged(Group));

    InitializeListHead(&Parts);
    while (!IsListEmpty(&Group->Merged.ListHead))
    {
        Entry = RangeEntry(RemoveHeadList(&Group->Merged.ListHead));
        Entry->PublicFlags &= ~RTL_RANGE_CONFLICT;
        Status = RtlpInsertRange(&Parts, Entry, RTL_RANGE_LIST_ADD_IF_CONFLICT);
        if (!NT_SUCCESS(Status))
        {
            InsertHeadList(&Group->Merged.ListHead, &Entry->ListEntry);
            while (!IsListEmpty(&Parts))
            {
                PRTLP_RANGE_LIST_ENTRY Part = RangeEntry(RemoveHeadList(&Parts));

                if (!RtlpRangeIsMerged(Part))
                {
                    RtlpInsertSorted(&Group->Merged.ListHead, Part);
                    continue;
                }
                while (!IsListEmpty(&Part->Merged.ListHead))
                    RtlpInsertSorted(&Group->Merged.ListHead, RangeEntry(RemoveHeadList(&Part->Merged.ListHead)));
                RtlpFreeRange(Part);
            }
            return Status;
        }
    }

    Position = &Group->ListEntry;
    while (!IsListEmpty(&Parts))
    {
        Link = RemoveTailList(&Parts);
        InsertHeadList(Position, Link);
    }
    RemoveEntryList(&Group->ListEntry);
    RtlpFreeRange(Group);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpDeleteRanges(
    _Inout_ PRTL_RANGE_LIST RangeList,
    _In_opt_ PVOID Owner,
    _In_ BOOLEAN Exact,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    PRTLP_RANGE_LIST_ENTRY Entry, Part;
    PLIST_ENTRY Link, Next, Inner, InnerNext;
    BOOLEAN Changed;
    NTSTATUS Status;

    for (Link = RangeList->ListHead.Flink; Link != &RangeList->ListHead; Link = Next)
    {
        Next = Link->Flink;
        Entry = RangeEntry(Link);

        if (!RtlpRangeIsMerged(Entry))
        {
            if (Entry->Allocated.Owner != Owner || (Exact && (Entry->Start != Start || Entry->End != End)))
                continue;
            RemoveEntryList(Link);
            RtlpFreeRange(Entry);
            ASSERT(RangeList->Count != 0);
            RangeList->Count--;
            RangeList->Stamp++;
            if (Exact)
                return STATUS_SUCCESS;
            continue;
        }

        Changed = FALSE;
        for (Inner = Entry->Merged.ListHead.Flink; Inner != &Entry->Merged.ListHead; Inner = InnerNext)
        {
            InnerNext = Inner->Flink;
            Part = RangeEntry(Inner);
            if (Part->Allocated.Owner != Owner || (Exact && (Part->Start != Start || Part->End != End)))
                continue;
            RemoveEntryList(Inner);
            RtlpFreeRange(Part);
            ASSERT(RangeList->Count != 0);
            RangeList->Count--;
            RangeList->Stamp++;
            Changed = TRUE;
            if (Exact)
                break;
        }
        if (!Changed)
            continue;

        Status = RtlpSplitGroup(Entry);
        if (Exact || !NT_SUCCESS(Status))
            return Status;
    }

    return Exact ? STATUS_RANGE_NOT_FOUND : STATUS_SUCCESS;
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpFirstLeaf(
    _Inout_ PRTL_RANGE_LIST_ITERATOR Iterator,
    _In_ PLIST_ENTRY Link,
    _In_ BOOLEAN Forward)
{
    PRTLP_RANGE_LIST_ENTRY Entry = RangeEntry(Link);

    if (!RtlpRangeIsMerged(Entry))
    {
        Iterator->MergedHead = NULL;
        return Entry;
    }

    ASSERT(!IsListEmpty(&Entry->Merged.ListHead));
    Iterator->MergedHead = &Entry->Merged.ListHead;
    return RangeEntry(Forward ? Entry->Merged.ListHead.Flink : Entry->Merged.ListHead.Blink);
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpStep(
    _Inout_ PRTL_RANGE_LIST_ITERATOR Iterator,
    _In_ BOOLEAN Forward)
{
    PRTLP_RANGE_LIST_ENTRY Entry = Iterator->Current;
    PLIST_ENTRY Link;

    Link = Forward ? Entry->ListEntry.Flink : Entry->ListEntry.Blink;
    if (Iterator->MergedHead != NULL)
    {
        if (Link != Iterator->MergedHead)
            return RangeEntry(Link);

        Entry = CONTAINING_RECORD(Iterator->MergedHead, RTLP_RANGE_LIST_ENTRY, Merged.ListHead);
        Link = Forward ? Entry->ListEntry.Flink : Entry->ListEntry.Blink;
        Iterator->MergedHead = NULL;
    }

    if (Link == Iterator->RangeListHead)
        return NULL;
    return RtlpFirstLeaf(Iterator, Link, Forward);
}

static
PRTLP_RANGE_LIST_ENTRY
RtlpFindObstacle(
    _In_ PRTL_RANGE_LIST RangeList,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _In_ ULONG Flags,
    _In_ UCHAR AttributeAvailableMask,
    _In_opt_ PVOID Context,
    _In_opt_ PRTL_CONFLICT_RANGE_CALLBACK Callback,
    _In_ BOOLEAN Forward)
{
    PLIST_ENTRY Head = &RangeList->ListHead, Link;
    RTL_RANGE_LIST_ITERATOR Iterator;
    PRTLP_RANGE_LIST_ENTRY Entry;

    Link = Forward ? Head->Flink : Head->Blink;
    if (Link == Head)
        return NULL;

    Iterator.RangeListHead = Head;
    for (Entry = RtlpFirstLeaf(&Iterator, Link, Forward);
         Entry != NULL;
         Iterator.Current = Entry, Entry = RtlpStep(&Iterator, Forward))
    {
        if (!RtlpRangesIntersect(Entry, Start, End) ||
            ((Flags & RANGE_QUERY_SHARED_OK) && (Entry->PublicFlags & RTL_RANGE_SHARED)) ||
            (Entry->Attributes & AttributeAvailableMask) ||
            ((Flags & RANGE_QUERY_NULL_CONFLICT_OK) && Entry->Allocated.Owner == NULL) ||
            (Callback != NULL && Callback(Context, (PRTL_RANGE)Entry)))
        {
            continue;
        }
        return Entry;
    }
    return NULL;
}

VOID
NTAPI
RtlInitializeRangeList(
    _Out_ PRTL_RANGE_LIST RangeList)
{
    RtlZeroMemory(RangeList, RTL_SIZEOF_THROUGH_FIELD(RTL_RANGE_LIST, Stamp));
    InitializeListHead(&RangeList->ListHead);
}

VOID
NTAPI
RtlFreeRangeList(
    _In_ PRTL_RANGE_LIST RangeList)
{
    PLIST_ENTRY Link = RangeList->ListHead.Flink, Next;

    for (; Link != &RangeList->ListHead; Link = Next)
    {
        Next = Link->Flink;
        RtlpFreeRange(RangeEntry(Link));
    }
    InitializeListHead(&RangeList->ListHead);
    RangeList->Count = 0;
    RangeList->Flags = 0;
}

NTSTATUS
NTAPI
RtlCopyRangeList(
    _Out_ PRTL_RANGE_LIST CopyRangeList,
    _In_ PRTL_RANGE_LIST RangeList)
{
    PRTLP_RANGE_LIST_ENTRY Copy;
    PLIST_ENTRY Link;

    if (CopyRangeList->Count != 0)
        return STATUS_INVALID_PARAMETER;

    CopyRangeList->Flags = RangeList->Flags;
    CopyRangeList->Count = RangeList->Count;
    CopyRangeList->Stamp = RangeList->Stamp;
    for (Link = RangeList->ListHead.Flink; Link != &RangeList->ListHead; Link = Link->Flink)
    {
        Copy = RtlpCopyRange(RangeEntry(Link));
        if (Copy == NULL)
        {
            RtlFreeRangeList(CopyRangeList);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        InsertTailList(&CopyRangeList->ListHead, &Copy->ListEntry);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAddRange(
    _Inout_ PRTL_RANGE_LIST RangeList,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _In_ UCHAR Attributes,
    _In_ ULONG Flags,
    _In_opt_ PVOID UserData,
    _In_opt_ PVOID Owner)
{
    PRTLP_RANGE_LIST_ENTRY Entry;
    NTSTATUS Status;

    if (End < Start)
        return STATUS_INVALID_PARAMETER;

    Entry = RtlpAllocateRange(Start,
                              End,
                              Attributes,
                              (Flags & RTL_RANGE_LIST_ADD_SHARED) ? RTL_RANGE_SHARED : 0,
                              UserData,
                              Owner);
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlpInsertRange(&RangeList->ListHead, Entry, Flags);
    if (!NT_SUCCESS(Status))
    {
        RtlpFreeRange(Entry);
        return Status;
    }

    RangeList->Count++;
    RangeList->Stamp++;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDeleteRange(
    _Inout_ PRTL_RANGE_LIST RangeList,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _In_ PVOID Owner)
{
    return RtlpDeleteRanges(RangeList, Owner, TRUE, Start, End);
}

NTSTATUS
NTAPI
RtlDeleteOwnersRanges(
    _Inout_ PRTL_RANGE_LIST RangeList,
    _In_ _Maybenull_ PVOID Owner)
{
    return RtlpDeleteRanges(RangeList, Owner, FALSE, 0, 0);
}

NTSTATUS
NTAPI
RtlGetFirstRange(
    _In_ PRTL_RANGE_LIST RangeList,
    _Out_ PRTL_RANGE_LIST_ITERATOR Iterator,
    _Outptr_ PRTL_RANGE *Range)
{
    Iterator->RangeListHead = &RangeList->ListHead;
    Iterator->MergedHead = NULL;
    Iterator->Current = NULL;
    Iterator->Stamp = RangeList->Stamp;

    if (!IsListEmpty(&RangeList->ListHead))
        Iterator->Current = RtlpFirstLeaf(Iterator, RangeList->ListHead.Flink, TRUE);

    *Range = Iterator->Current;
    return Iterator->Current != NULL ? STATUS_SUCCESS : STATUS_NO_MORE_ENTRIES;
}

NTSTATUS
NTAPI
RtlGetNextRange(
    _Inout_ PRTL_RANGE_LIST_ITERATOR Iterator,
    _Outptr_ PRTL_RANGE *Range,
    _In_ BOOLEAN MoveForwards)
{
    PRTL_RANGE_LIST RangeList = CONTAINING_RECORD(Iterator->RangeListHead, RTL_RANGE_LIST, ListHead);

    if (RangeList->Stamp != Iterator->Stamp)
        return STATUS_INVALID_PARAMETER;

    if (Iterator->Current != NULL)
        Iterator->Current = RtlpStep(Iterator, MoveForwards);

    *Range = Iterator->Current;
    return Iterator->Current != NULL ? STATUS_SUCCESS : STATUS_NO_MORE_ENTRIES;
}

NTSTATUS
NTAPI
RtlIsRangeAvailable(
    _In_ PRTL_RANGE_LIST RangeList,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _In_ ULONG Flags,
    _In_ UCHAR AttributeAvailableMask,
    _In_opt_ PVOID Context,
    _In_opt_ PRTL_CONFLICT_RANGE_CALLBACK Callback,
    _Out_ PBOOLEAN Available)
{
    *Available = RtlpFindObstacle(RangeList,
                                  Start,
                                  End,
                                  Flags,
                                  AttributeAvailableMask,
                                  Context,
                                  Callback,
                                  TRUE) == NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFindRange(
    _In_ PRTL_RANGE_LIST RangeList,
    _In_ ULONGLONG Minimum,
    _In_ ULONGLONG Maximum,
    _In_ ULONG Length,
    _In_ ULONG Alignment,
    _In_ ULONG Flags,
    _In_ UCHAR AttributeAvailableMask,
    _In_opt_ PVOID Context,
    _In_opt_ PRTL_CONFLICT_RANGE_CALLBACK Callback,
    _Out_ PULONGLONG Start)
{
    PRTLP_RANGE_LIST_ENTRY Obstacle;
    ULONGLONG Candidate;

    if (Alignment == 0 || Length == 0 || Maximum < Minimum || Maximum - Minimum < Length - 1)
        return STATUS_INVALID_PARAMETER;

    Candidate = Maximum - (Length - 1);
    Candidate -= Candidate % Alignment;
    if (Candidate < Minimum)
        return STATUS_INVALID_PARAMETER;

    while (Candidate >= Minimum)
    {
        Obstacle = RtlpFindObstacle(RangeList,
                                    Candidate,
                                    Candidate + (Length - 1),
                                    Flags,
                                    AttributeAvailableMask,
                                    Context,
                                    Callback,
                                    FALSE);
        if (Obstacle == NULL)
        {
            *Start = Candidate;
            return STATUS_SUCCESS;
        }

        if (Obstacle->Start < Length)
            break;
        Candidate = Obstacle->Start - Length;
        Candidate -= Candidate % Alignment;
    }
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
NTAPI
RtlMergeRangeLists(
    _Out_ PRTL_RANGE_LIST MergedRangeList,
    _In_ PRTL_RANGE_LIST RangeList1,
    _In_ PRTL_RANGE_LIST RangeList2,
    _In_ ULONG Flags)
{
    RTL_RANGE_LIST_ITERATOR Iterator;
    PRTL_RANGE Range;
    PRTLP_RANGE_LIST_ENTRY Entry;
    NTSTATUS Status;

    Status = RtlCopyRangeList(MergedRangeList, RangeList1);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeRangeList(MergedRangeList);
        return Status;
    }

    for (Status = RtlGetFirstRange(RangeList2, &Iterator, &Range);
         NT_SUCCESS(Status);
         Status = RtlGetNextRange(&Iterator, &Range, TRUE))
    {
        Entry = RtlpCopyRange(CONTAINING_RECORD(&Range->Start, RTLP_RANGE_LIST_ENTRY, Start));
        if (Entry == NULL)
        {
            RtlFreeRangeList(MergedRangeList);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        Status = RtlpInsertRange(&MergedRangeList->ListHead,
                                 Entry,
                                 (Entry->PublicFlags & RTL_RANGE_CONFLICT) ? RTL_RANGE_LIST_ADD_IF_CONFLICT : Flags);
        if (!NT_SUCCESS(Status))
        {
            RtlpFreeRange(Entry);
            RtlFreeRangeList(MergedRangeList);
            return Status;
        }
        MergedRangeList->Count++;
    }

    MergedRangeList->Stamp += RangeList2->Count;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlInvertRangeListEx(
    _Out_ PRTL_RANGE_LIST InvertedRangeList,
    _In_ PRTL_RANGE_LIST RangeList,
    _In_ UCHAR Attributes,
    _In_opt_ PVOID UserData,
    _In_opt_ PVOID Owner)
{
    PRTLP_RANGE_LIST_ENTRY Entry;
    PLIST_ENTRY Link;
    ULONGLONG Next = 0;
    NTSTATUS Status;

    for (Link = RangeList->ListHead.Flink; Link != &RangeList->ListHead; Link = Link->Flink)
    {
        Entry = RangeEntry(Link);
        if (Entry->Start > Next)
        {
            Status = RtlAddRange(InvertedRangeList, Next, Entry->Start - 1, Attributes, 0, UserData, Owner);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        if (Entry->End == MAXULONGLONG)
            return STATUS_SUCCESS;
        Next = Entry->End + 1;
    }

    return RtlAddRange(InvertedRangeList, Next, MAXULONGLONG, Attributes, 0, UserData, Owner);
}

NTSTATUS
NTAPI
RtlInvertRangeList(
    _Out_ PRTL_RANGE_LIST InvertedRangeList,
    _In_ PRTL_RANGE_LIST RangeList)
{
    return RtlInvertRangeListEx(InvertedRangeList, RangeList, 0, NULL, NULL);
}
