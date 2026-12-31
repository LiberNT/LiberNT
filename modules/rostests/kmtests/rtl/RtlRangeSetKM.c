/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for overlapping, shared and merged address ranges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/rtlfuncs.h>

#define QUERY_SHARED_OK 1
#define QUERY_NULL_CONFLICT_OK 2

typedef struct _EXPECTED_RANGE
{
    ULONGLONG Start;
    ULONGLONG End;
    UCHAR Attributes;
    UCHAR Flags;
    ULONG_PTR Owner;
} EXPECTED_RANGE;

typedef struct _CALLBACK_LOG
{
    ULONG Count;
    ULONGLONG Starts[8];
    ULONGLONG Accepted;
} CALLBACK_LOG;

static
VOID
CheckRanges(
    ULONG Line,
    PRTL_RANGE_LIST List,
    ULONG Count,
    const EXPECTED_RANGE *Expected)
{
    RTL_RANGE_LIST_ITERATOR Iterator;
    PRTL_RANGE Range;
    NTSTATUS Status;
    ULONG Index;

    ok(List->Count == Count, "line %lu: %lu ranges, expected %lu\n", Line, List->Count, Count);
    Status = RtlGetFirstRange(List, &Iterator, &Range);
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        ok(Range->Start == Expected[Index].Start && Range->End == Expected[Index].End,
           "line %lu: range %lu is %I64x-%I64x\n", Line, Index, Range->Start, Range->End);
        ok(Range->Attributes == Expected[Index].Attributes, "line %lu: range %lu has attributes %x\n",
           Line, Index, Range->Attributes);
        ok(Range->Flags == Expected[Index].Flags, "line %lu: range %lu has flags %x\n", Line, Index, Range->Flags);
        ok(Range->Owner == (PVOID)Expected[Index].Owner, "line %lu: range %lu has owner %p\n",
           Line, Index, Range->Owner);
        Status = RtlGetNextRange(&Iterator, &Range, TRUE);
    }
    ok(Index == Count && Status == STATUS_NO_MORE_ENTRIES, "line %lu: walk ended at %lu with %lx\n",
       Line, Index, Status);
}

#define check_ranges(List, ...) \
    do { \
        static const EXPECTED_RANGE Expected[] = { __VA_ARGS__ }; \
        CheckRanges(__LINE__, List, RTL_NUMBER_OF(Expected), Expected); \
    } while (0)

static
NTSTATUS
Add(
    PRTL_RANGE_LIST List,
    ULONGLONG Start,
    ULONGLONG End,
    UCHAR Attributes,
    ULONG Flags,
    ULONG_PTR Owner)
{
    return RtlAddRange(List, Start, End, Attributes, Flags, NULL, (PVOID)Owner);
}

static
VOID
CheckGroup(
    ULONG Line,
    PRTL_RANGE_LIST List,
    ULONGLONG Start,
    ULONGLONG End,
    UCHAR Attributes,
    UCHAR Flags)
{
    PRTLP_RANGE_LIST_ENTRY Entry = CONTAINING_RECORD(List->ListHead.Flink, RTLP_RANGE_LIST_ENTRY, ListEntry);

    ok(List->ListHead.Flink == List->ListHead.Blink, "line %lu: more than one entry\n", Line);
    ok(Entry->PrivateFlags == 1, "line %lu: private flags %x\n", Line, Entry->PrivateFlags);
    ok(Entry->Start == Start && Entry->End == End, "line %lu: %I64x-%I64x\n", Line, Entry->Start, Entry->End);
    ok(Entry->Attributes == Attributes, "line %lu: attributes %x\n", Line, Entry->Attributes);
    ok(Entry->PublicFlags == Flags, "line %lu: public flags %x\n", Line, Entry->PublicFlags);
}

static
BOOLEAN
NTAPI
LogConflict(
    PVOID Context,
    PRTL_RANGE Range)
{
    CALLBACK_LOG *Log = Context;

    if (Log->Count < RTL_NUMBER_OF(Log->Starts))
        Log->Starts[Log->Count] = Range->Start;
    Log->Count++;
    return Range->Start == Log->Accepted;
}

static
VOID
TestOverlaps(VOID)
{
    RTL_RANGE_LIST List;

    RtlInitializeRangeList(&List);
    ok_eq_hex(Add(&List, 0x10, 0x1F, 4, RTL_RANGE_LIST_ADD_SHARED, 1), STATUS_SUCCESS);
    ok_eq_hex(Add(&List, 0x18, 0x27, 0, 0, 2), STATUS_RANGE_LIST_CONFLICT);
    ok_eq_ulong(List.Stamp, 1UL);
    ok_eq_hex(Add(&List, 0x18, 0x27, 0, RTL_RANGE_LIST_ADD_SHARED, 2), STATUS_SUCCESS);
    CheckGroup(__LINE__, &List, 0x10, 0x27, 4, RTL_RANGE_SHARED);

    ok_eq_hex(Add(&List, 0x08, 0x17, 1, RTL_RANGE_LIST_ADD_IF_CONFLICT, 3), STATUS_SUCCESS);
    CheckGroup(__LINE__, &List, 0x08, 0x27, 4, 0);
    check_ranges(&List,
                 { 0x08, 0x17, 1, RTL_RANGE_CONFLICT, 3 },
                 { 0x10, 0x1F, 4, RTL_RANGE_SHARED | RTL_RANGE_CONFLICT, 1 },
                 { 0x18, 0x27, 0, RTL_RANGE_SHARED, 2 });

    ok_eq_hex(Add(&List, 0x20, 0x30, 0, RTL_RANGE_LIST_ADD_SHARED, 4), STATUS_SUCCESS);
    ok_eq_ulong(List.Stamp, 4UL);

    ok_eq_hex(RtlDeleteRange(&List, 0x10, 0x1E, (PVOID)1), STATUS_RANGE_NOT_FOUND);
    ok_eq_hex(RtlDeleteRange(&List, 0x10, 0x1F, (PVOID)2), STATUS_RANGE_NOT_FOUND);
    ok_eq_ulong(List.Stamp, 4UL);
    ok_eq_hex(RtlDeleteRange(&List, 0x10, 0x1F, (PVOID)1), STATUS_SUCCESS);
    ok_eq_ulong(List.Stamp, 5UL);
    check_ranges(&List,
                 { 0x08, 0x17, 1, 0, 3 },
                 { 0x18, 0x27, 0, RTL_RANGE_SHARED, 2 },
                 { 0x20, 0x30, 0, RTL_RANGE_SHARED, 4 });
    ok(CONTAINING_RECORD(List.ListHead.Flink, RTLP_RANGE_LIST_ENTRY, ListEntry)->PrivateFlags == 0,
       "the first range is still merged\n");

    ok_eq_hex(Add(&List, 0x00, 0x40, 0, RTL_RANGE_LIST_ADD_IF_CONFLICT, 3), STATUS_SUCCESS);
    CheckGroup(__LINE__, &List, 0x00, 0x40, 1, 0);
    ok_eq_hex(RtlDeleteOwnersRanges(&List, (PVOID)3), STATUS_SUCCESS);
    ok_eq_ulong(List.Stamp, 8UL);
    check_ranges(&List,
                 { 0x18, 0x27, 0, RTL_RANGE_SHARED, 2 },
                 { 0x20, 0x30, 0, RTL_RANGE_SHARED, 4 });
    RtlFreeRangeList(&List);
}

static
VOID
TestCopyAndMerge(VOID)
{
    RTL_RANGE_LIST First, Second, Target;

    RtlInitializeRangeList(&First);
    RtlInitializeRangeList(&Second);
    RtlInitializeRangeList(&Target);
    Add(&First, 0x10, 0x1F, 0, 0, 1);
    Add(&First, 0x50, 0x5F, 0, 0, 1);
    RtlDeleteRange(&First, 0x50, 0x5F, (PVOID)1);
    Add(&Second, 0x30, 0x3F, 2, RTL_RANGE_LIST_ADD_SHARED, 2);
    Add(&Second, 0x60, 0x6F, 0, 0, 2);
    RtlDeleteRange(&Second, 0x60, 0x6F, (PVOID)2);

    ok_eq_hex(RtlCopyRangeList(&Target, &First), STATUS_SUCCESS);
    ok_eq_ulong(Target.Stamp, 3UL);
    ok_eq_hex(RtlCopyRangeList(&Target, &First), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Target.Count, 1UL);
    RtlFreeRangeList(&Target);

    RtlInitializeRangeList(&Target);
    ok_eq_hex(RtlMergeRangeLists(&Target, &First, &Second, 0), STATUS_SUCCESS);
    ok_eq_ulong(Target.Stamp, 4UL);
    check_ranges(&Target, { 0x10, 0x1F, 0, 0, 1 }, { 0x30, 0x3F, 2, RTL_RANGE_SHARED, 2 });
    ok_eq_hex(RtlMergeRangeLists(&Target, &First, &Second, 0), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Target.Count, 0UL);
    ok(IsListEmpty(&Target.ListHead), "the target keeps ranges\n");
    RtlFreeRangeList(&Target);

    Add(&Second, 0x18, 0x18, 0, 0, 2);
    RtlInitializeRangeList(&Target);
    ok_eq_hex(RtlMergeRangeLists(&Target, &First, &Second, 0), STATUS_RANGE_LIST_CONFLICT);
    RtlFreeRangeList(&Target);
    RtlInitializeRangeList(&Target);
    ok_eq_hex(RtlMergeRangeLists(&Target, &First, &Second, RTL_RANGE_LIST_ADD_IF_CONFLICT), STATUS_SUCCESS);
    check_ranges(&Target,
                 { 0x10, 0x1F, 0, RTL_RANGE_CONFLICT, 1 },
                 { 0x18, 0x18, 0, RTL_RANGE_CONFLICT, 2 },
                 { 0x30, 0x3F, 2, RTL_RANGE_SHARED, 2 });
    RtlFreeRangeList(&Target);

    RtlInitializeRangeList(&Target);
    Add(&Target, 0x100, 0x100, 0, 0, 9);
    ok_eq_hex(RtlInvertRangeList(&Target, &First), STATUS_RANGE_LIST_CONFLICT);
    RtlFreeRangeList(&Target);
    RtlInitializeRangeList(&Target);
    Add(&Target, 0x18, 0x18, 0, 0, 9);
    ok_eq_hex(RtlInvertRangeList(&Target, &First), STATUS_SUCCESS);
    check_ranges(&Target,
                 { 0x00, 0x0F, 0, 0, 0 },
                 { 0x18, 0x18, 0, 0, 9 },
                 { 0x20, 0xFFFFFFFFFFFFFFFFULL, 0, 0, 0 });
    RtlFreeRangeList(&Target);
    RtlFreeRangeList(&Second);
    RtlFreeRangeList(&First);
}

static
VOID
TestSearch(VOID)
{
    RTL_RANGE_LIST List;
    ULONGLONG Start;
    BOOLEAN Available;
    CALLBACK_LOG Log;

    RtlInitializeRangeList(&List);
    Add(&List, 0x10, 0x1F, 0, 0, 1);
    Add(&List, 0x20, 0x2F, 0, RTL_RANGE_LIST_ADD_SHARED, 2);
    Add(&List, 0x40, 0x4F, 2, 0, 0);

    ok_eq_hex(RtlFindRange(&List, 0, 0x4F, 8, 8, 0, 0, NULL, NULL, &Start), STATUS_SUCCESS);
    ok_eq_hex64(Start, 0x38ULL);
    ok_eq_hex(RtlFindRange(&List, 0, 0x4F, 0x20, 1, 0, 0, NULL, NULL, &Start), STATUS_UNSUCCESSFUL);
    ok_eq_hex(RtlFindRange(&List, 0, 0x4F, 0x20, 1, QUERY_SHARED_OK, 0, NULL, NULL, &Start), STATUS_SUCCESS);
    ok_eq_hex64(Start, 0x20ULL);
    ok_eq_hex(RtlFindRange(&List, 0, 0x4F, 8, 8, QUERY_NULL_CONFLICT_OK, 0, NULL, NULL, &Start), STATUS_SUCCESS);
    ok_eq_hex64(Start, 0x48ULL);
    ok_eq_hex(RtlFindRange(&List, 0, 0x4F, 8, 8, 0, 2, NULL, NULL, &Start), STATUS_SUCCESS);
    ok_eq_hex64(Start, 0x48ULL);
    ok_eq_hex(RtlFindRange(&List, 0x19, 0x21, 9, 4, 0, 0, NULL, NULL, &Start), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlFindRange(&List, 0x19, 0x21, 10, 1, 0, 0, NULL, NULL, &Start), STATUS_INVALID_PARAMETER);

    RtlZeroMemory(&Log, sizeof(Log));
    Log.Accepted = 0x40;
    ok_eq_hex(RtlFindRange(&List, 0x10, 0x4F, 0x40, 1, 0, 0, &Log, LogConflict, &Start), STATUS_UNSUCCESSFUL);
    ok_eq_ulong(Log.Count, 2UL);
    ok_eq_hex64(Log.Starts[0], 0x40ULL);
    ok_eq_hex64(Log.Starts[1], 0x20ULL);

    RtlZeroMemory(&Log, sizeof(Log));
    Log.Accepted = 0x10;
    ok_eq_hex(RtlIsRangeAvailable(&List, 0x10, 0x4F, 0, 0, &Log, LogConflict, &Available), STATUS_SUCCESS);
    ok_eq_bool(Available, FALSE);
    ok_eq_ulong(Log.Count, 2UL);
    ok_eq_hex64(Log.Starts[0], 0x10ULL);
    ok_eq_hex64(Log.Starts[1], 0x20ULL);
    RtlFreeRangeList(&List);
}

static
VOID
TestWalk(VOID)
{
    RTL_RANGE_LIST List;
    RTL_RANGE_LIST_ITERATOR Iterator;
    PRTL_RANGE Range;

    RtlInitializeRangeList(&List);
    Add(&List, 0x10, 0x1F, 0, RTL_RANGE_LIST_ADD_SHARED, 1);
    Add(&List, 0x18, 0x27, 0, RTL_RANGE_LIST_ADD_SHARED, 2);
    Add(&List, 0x40, 0x4F, 0, 0, 3);

    ok_eq_hex(RtlGetFirstRange(&List, &Iterator, &Range), STATUS_SUCCESS);
    ok(Iterator.MergedHead != NULL, "the walk is not inside the merged range\n");
    ok_eq_hex(RtlGetNextRange(&Iterator, &Range, TRUE), STATUS_SUCCESS);
    ok_eq_hex(RtlGetNextRange(&Iterator, &Range, TRUE), STATUS_SUCCESS);
    ok_eq_hex64(Range->Start, 0x40ULL);
    ok(Iterator.MergedHead == NULL, "the walk is still inside the merged range\n");
    ok_eq_hex(RtlGetNextRange(&Iterator, &Range, FALSE), STATUS_SUCCESS);
    ok_eq_hex64(Range->Start, 0x18ULL);
    ok_eq_hex(RtlGetNextRange(&Iterator, &Range, FALSE), STATUS_SUCCESS);
    ok_eq_hex64(Range->Start, 0x10ULL);

    Add(&List, 0x60, 0x6F, 0, 0, 3);
    ok_eq_hex(RtlGetNextRange(&Iterator, &Range, TRUE), STATUS_INVALID_PARAMETER);
    RtlFreeRangeList(&List);
}

START_TEST(RtlRangeSetKM)
{
    TestOverlaps();
    TestCopyAndMerge();
    TestSearch();
    TestWalk();
}
