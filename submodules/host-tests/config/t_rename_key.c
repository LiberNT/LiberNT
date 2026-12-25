/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A key rename that runs out of memory at any point leaves the key as it was
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cmlib.h>

#define _In_
#define CHILD_COUNT 3
#define NAME_CHARS 300
#define REG_NOTIFY_CHANGE_NAME 1

#define CHECK(x) Check(!!(x), __LINE__, #x)
#undef ASSERT
#define ASSERT(x) CHECK(x)

#ifndef STATUS_ACCESS_DENIED
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#endif
#ifndef STATUS_CANNOT_DELETE
#define STATUS_CANNOT_DELETE ((NTSTATUS)0xC0000121)
#endif
#define CMP_KEY_NAME_MAX 0x8000

typedef struct _CM_KEY_CONTROL_BLOCK
{
    PHHIVE KeyHive;
    HCELL_INDEX KeyCell;
    PCM_KEY_CONTROL_BLOCK ParentKcb;
} CM_KEY_CONTROL_BLOCK;

static ULONG Allocations, FailAt, Checks, Failures, Prepared, Committed, Cancelled;
static char Context[128];

static BOOLEAN
Check(BOOLEAN Passed, int Line, const char *Text)
{
    Checks++;
    if (!Passed && Failures++ < 20)
        printf("%s: line %d: %s failed\n", Context, Line, Text);
    return Passed;
}

static BOOLEAN
MustFail(VOID)
{
    return ++Allocations == FailAt;
}

PVOID NTAPI
CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag)
{
    PVOID Buffer;

    (void)Paged;
    (void)Tag;
    if (MustFail() || posix_memalign(&Buffer, 16, Size))
        return NULL;
    return Buffer;
}

VOID NTAPI
CmpFree(PVOID Buffer, ULONG Quota)
{
    (void)Quota;
    free(Buffer);
}

BOOLEAN NTAPI
CmpFileFlush(PHHIVE Hive, ULONG FileType, PLARGE_INTEGER FileOffset, ULONG Length)
{
    (void)Hive;
    (void)FileType;
    (void)FileOffset;
    (void)Length;
    return TRUE;
}

static NTSTATUS
CmpKeyIsUsable(PCM_KEY_CONTROL_BLOCK Kcb)
{
    (void)Kcb;
    return STATUS_SUCCESS;
}

static PVOID
CmpPrepareKeyControlBlockRename(PCM_KEY_CONTROL_BLOCK Kcb, PUNICODE_STRING NewName)
{
    (void)NewName;
    if (MustFail())
        return NULL;
    Prepared++;
    return Kcb;
}

static VOID
CmpCommitKeyControlBlockRename(PVOID Rename, HCELL_INDEX NewCell)
{
    Committed++;
    ((PCM_KEY_CONTROL_BLOCK)Rename)->KeyCell = NewCell;
}

static VOID
CmpCancelKeyControlBlockRename(PVOID Rename)
{
    (void)Rename;
    Cancelled++;
}

#define CmpCleanUpSubKeyInfo(Kcb) ((void)(Kcb))
#define CmpReportNotify(Kcb, Hive, Cell, Filter) ((void)(Kcb))
#define KeQuerySystemTime(Time) ((Time)->QuadPart = 1)

#include "cmrenamekey.inc"

static VOID
MakeName(PUNICODE_STRING Name, PWCHAR Buffer, const char *Prefix, ULONG Number, ULONG Length)
{
    char Text[NAME_CHARS + 1];
    ULONG i, Used = snprintf(Text, sizeof(Text), "%s%05u", Prefix, (unsigned)Number);

    for (i = 0; i < Length; i++)
        Buffer[i] = i < Used ? Text[i] : L'x';
    Name->Buffer = Buffer;
    Name->Length = Name->MaximumLength = (USHORT)(Length * sizeof(WCHAR));
}

static HCELL_INDEX
AddKey(PHHIVE Hive, HCELL_INDEX Parent, PUNICODE_STRING Name)
{
    HCELL_INDEX Cell = HvAllocateCell(Hive, FIELD_OFFSET(CM_KEY_NODE, Name) + CmpNameSize(Hive, Name), Stable, HCELL_NIL);
    PCM_KEY_NODE Node;

    if (Cell == HCELL_NIL)
        abort();
    Node = (PCM_KEY_NODE)HvGetCell(Hive, Cell);
    Node->Signature = CM_KEY_NODE_SIGNATURE;
    Node->Parent = Parent;
    Node->SubKeyLists[Stable] = Node->SubKeyLists[Volatile] = HCELL_NIL;
    Node->ValueList.List = Node->Security = Node->Class = HCELL_NIL;
    Node->NameLength = CmpCopyName(Hive, Node->Name, Name);
    if (Node->NameLength < Name->Length)
        Node->Flags = KEY_COMP_NAME;
    HvMarkCellDirty(Hive, Parent, FALSE);
    if (!CmpAddSubKey(Hive, Parent, Cell))
        abort();
    return Cell;
}

static VOID
FillFreeSpace(PHHIVE Hive)
{
    ULONG Size;

    for (Size = 4096; Size >= 8; Size /= 2)
    {
        do
        {
            Allocations = 0;
            FailAt = 1;
        } while (HvAllocateCell(Hive, Size, Stable, HCELL_NIL) != HCELL_NIL);
    }
    FailAt = 0;
}

static VOID
CheckHive(PHHIVE Hive, HCELL_INDEX Root, ULONG Count, HCELL_INDEX Target, PUNICODE_STRING Present, PUNICODE_STRING Missing)
{
    PCM_KEY_NODE Node = (PCM_KEY_NODE)HvGetCell(Hive, Root), Key;
    ULONG i, Allocated = 0, Linked = 0, Seen = 0;
    HCELL_INDEX Cell;

    CHECK(Node->SubKeyCounts[Stable] == Count);
    for (i = 0; i < Node->SubKeyCounts[Stable]; i++)
    {
        Cell = CmpFindSubKeyByNumber(Hive, Node, i);
        if (Cell == HCELL_NIL)
            continue;
        Key = (PCM_KEY_NODE)HvGetCell(Hive, Cell);
        Allocated += HvGetCellSize(Hive, Key) > 0;
        Linked += Key->Signature == CM_KEY_NODE_SIGNATURE && Key->Parent == Root;
        Seen += Cell == Target;
    }
    CHECK(Allocated == Count);
    CHECK(Linked == Count);
    CHECK(Seen == 1);
    CHECK(CmpFindSubKeyByName(Hive, Node, Present) == Target);
    CHECK(CmpFindSubKeyByName(Hive, Node, Missing) == HCELL_NIL);

    Key = (PCM_KEY_NODE)HvGetCell(Hive, Target);
    CHECK(Key->SubKeyCounts[Stable] == CHILD_COUNT);
    for (i = 0; i < CHILD_COUNT; i++)
    {
        Cell = CmpFindSubKeyByNumber(Hive, Key, i);
        if (CHECK(Cell != HCELL_NIL))
            CHECK(((PCM_KEY_NODE)HvGetCell(Hive, Cell))->Parent == Target);
    }
}

static BOOLEAN
TryRename(ULONG Count, ULONG OldLength, ULONG NewLength, BOOLEAN Full, ULONG Failing)
{
    WCHAR OldBuffer[NAME_CHARS], NewBuffer[NAME_CHARS], Buffer[NAME_CHARS];
    CM_KEY_CONTROL_BLOCK Parent = { 0 }, Kcb = { 0 };
    static CMHIVE CmHive;
    UNICODE_STRING OldName, NewName, Name;
    PHHIVE Hive = &CmHive.Hive;
    HCELL_INDEX Root, Target = HCELL_NIL, Cell;
    BOOLEAN Reached;
    NTSTATUS Status;
    ULONG i;

    snprintf(Context, sizeof(Context), "%u keys, %u to %u characters, %s, failing allocation %u", (unsigned)Count,
             (unsigned)OldLength, (unsigned)NewLength, Full ? "full" : "free space", (unsigned)Failing);
    FailAt = Prepared = Committed = Cancelled = 0;
    memset(&CmHive, 0, sizeof(CmHive));
    if (!NT_SUCCESS(HvInitialize(Hive, HINIT_CREATE, HIVE_NOLAZYFLUSH, HFILE_TYPE_PRIMARY, 0, CmpAllocate, CmpFree,
                                 NULL, NULL, 1, NULL)) ||
        !CmCreateRootNode(Hive, L"Root"))
        abort();
    Root = Hive->BaseBlock->RootCell;
    for (i = 0; i < Count; i++)
    {
        MakeName(&Name, Buffer, "Key", i, i == Count / 2 ? OldLength : 8);
        Cell = AddKey(Hive, Root, &Name);
        if (i == Count / 2)
            Target = Cell;
    }
    MakeName(&OldName, OldBuffer, "Key", Count / 2, OldLength);
    MakeName(&NewName, NewBuffer, "New", 0, NewLength);
    for (i = 0; i < CHILD_COUNT; i++)
    {
        MakeName(&Name, Buffer, "Child", i, 10);
        AddKey(Hive, Target, &Name);
    }
    if (Full)
        FillFreeSpace(Hive);

    Parent.KeyHive = Kcb.KeyHive = Hive;
    Parent.KeyCell = Root;
    Kcb.KeyCell = Target;
    Kcb.ParentKcb = &Parent;
    Allocations = 0;
    FailAt = Failing;
    Status = CmRenameKey(&Kcb, &NewName);
    Reached = FailAt != 0 && Allocations >= FailAt;
    FailAt = 0;

    CHECK(Status == STATUS_SUCCESS || (Reached && Status == STATUS_INSUFFICIENT_RESOURCES));
    CHECK(Prepared == Committed + Cancelled);
    CHECK(Committed == (Status == STATUS_SUCCESS));
    if (Status == STATUS_SUCCESS)
    {
        CHECK(Kcb.KeyCell != Target);
        CheckHive(Hive, Root, Count, Kcb.KeyCell, &NewName, &OldName);
    }
    else
    {
        CHECK(Kcb.KeyCell == Target);
        CheckHive(Hive, Root, Count, Target, &OldName, &NewName);
    }
    HvFree(Hive);
    return Reached;
}

int
main(void)
{
    static const ULONG Counts[] = { 1, 4, 200, 1100 };
    static const ULONG Lengths[] = { 8, 26, 255, NAME_CHARS };
    ULONG Count, Old, New, Full, Failing;

    for (Count = 0; Count < sizeof(Counts) / sizeof(Counts[0]); Count++)
        for (Old = 0; Old < 4; Old++)
            for (New = 0; New < 4; New++)
                for (Full = 0; Full < 2; Full++)
                {
                    TryRename(Counts[Count], Lengths[Old], Lengths[New], Full != 0, 0);
                    for (Failing = 1; TryRename(Counts[Count], Lengths[Old], Lengths[New], Full != 0, Failing); Failing++)
                        ;
                }
    printf("rename_key: %u checks, %u failures\n", (unsigned)Checks, (unsigned)Failures);
    return Failures != 0;
}
