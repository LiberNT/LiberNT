/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The cells that hold the values of a key are checked, read, copied and freed as a whole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmbigdata.c"
#include <hostrt.h>
#include "cmhive.h"
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) Check(!!(x), __LINE__, #x)
#define LARGE 40000
#define SEGMENTS 3
#define FIRST_BIN 4096
#define SEGMENT_BIN 0x4000
#define IMAGE_SIZE (HBLOCK_SIZE + FIRST_BIN + SEGMENTS * SEGMENT_BIN)
#define OUTSIDE 0x00400020
#define CHECK_FLAGS CM_CHECK_REGISTRY_VALIDATE_HIVE

typedef struct _IMAGE
{
    PUCHAR Data;
    ULONG Next;
    HCELL_INDEX Root, ValueList, Value, Big, List, Free, Tail, Segments[SEGMENTS];
} IMAGE;

static ULONG Failures, Cases, Allocations, FailAt;
static const char *Context = "";

static BOOLEAN
Check(BOOLEAN Passed, int Line, const char *Text)
{
    if (!Passed && Failures++ < 20)
        printf("%s: line %d: %s failed\n", Context, Line, Text);
    return Passed;
}

PVOID NTAPI
CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag)
{
    PVOID Buffer;

    (void)Paged;
    (void)Tag;
    if (++Allocations == FailAt || posix_memalign(&Buffer, 16, Size))
        return NULL;
    memset(Buffer, 0xCC, Size);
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

static UCHAR
Pattern(ULONG Index)
{
    return (UCHAR)(Index / 251 + Index % 251);
}

static BOOLEAN
IsPattern(const UCHAR *Data, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        if (Data[i] != Pattern(i))
            return FALSE;
    }
    return TRUE;
}

static PVOID
Data(IMAGE *Image, HCELL_INDEX Cell)
{
    return Image->Data + HBLOCK_SIZE + Cell + sizeof(HCELL);
}

static HCELL_INDEX
Cell(IMAGE *Image, ULONG Size)
{
    HCELL_INDEX Index = Image->Next;
    ULONG Total = (Size + sizeof(HCELL) + 7) & ~7;

    ((PHCELL)(Image->Data + HBLOCK_SIZE + Index))->Size = -(LONG)Total;
    Image->Next += Total;
    return Index;
}

static VOID
Bin(IMAGE *Image, ULONG Offset, ULONG Size)
{
    PHBIN Header = (PHBIN)(Image->Data + HBLOCK_SIZE + Offset);

    Header->Signature = HV_HBIN_SIGNATURE;
    Header->FileOffset = Offset;
    Header->Size = Size;
    Image->Next = Offset + sizeof(HBIN);
}

static HCELL_INDEX
FreeUpTo(IMAGE *Image, ULONG End)
{
    HCELL_INDEX Index = Image->Next;

    if (Index != End)
        ((PHCELL)(Image->Data + HBLOCK_SIZE + Index))->Size = (LONG)(End - Index);
    Image->Next = End;
    return Index;
}

static VOID
BuildImage(IMAGE *Image, USHORT Minor)
{
    PHBASE_BLOCK Base;
    PCM_KEY_NODE Key;
    PCM_KEY_VALUE Value;
    PCM_BIG_DATA Big;
    PUCHAR Bytes;
    ULONG i, j, Size;

    memset(Image, 0, sizeof(*Image));
    Image->Data = calloc(1, IMAGE_SIZE);
    Bin(Image, 0, FIRST_BIN);
    Image->Root = Cell(Image, FIELD_OFFSET(CM_KEY_NODE, Name) + 1);
    Image->ValueList = Cell(Image, sizeof(HCELL_INDEX));
    Image->Value = Cell(Image, FIELD_OFFSET(CM_KEY_VALUE, Name) + 1);
    Image->Big = Cell(Image, sizeof(CM_BIG_DATA));
    Image->List = Cell(Image, (SEGMENTS + 1) * sizeof(HCELL_INDEX));
    Image->Free = FreeUpTo(Image, FIRST_BIN - 8);
    Image->Tail = Cell(Image, 4);

    if (Minor >= HSYS_WHISTLER_BETA1)
    {
        for (i = 0; i < SEGMENTS; i++)
        {
            Bin(Image, FIRST_BIN + i * SEGMENT_BIN, SEGMENT_BIN);
            Size = i == SEGMENTS - 1 ? LARGE % CM_KEY_VALUE_BIG : CM_KEY_VALUE_BIG;
            Image->Segments[i] = Cell(Image, CM_KEY_VALUE_BIG);
            Bytes = Data(Image, Image->Segments[i]);
            for (j = 0; j < Size; j++)
                Bytes[j] = Pattern(i * CM_KEY_VALUE_BIG + j);
            FreeUpTo(Image, FIRST_BIN + (i + 1) * SEGMENT_BIN);
        }
        Big = Data(Image, Image->Big);
        Big->Signature = CM_BIG_DATA_SIGNATURE;
        Big->Count = SEGMENTS;
        Big->List = Image->List;
        memcpy(Data(Image, Image->List), Image->Segments, sizeof(Image->Segments));
    }
    else
    {
        Bin(Image, FIRST_BIN, SEGMENTS * SEGMENT_BIN);
        Image->Big = Cell(Image, LARGE);
        Bytes = Data(Image, Image->Big);
        for (j = 0; j < LARGE; j++)
            Bytes[j] = Pattern(j);
        FreeUpTo(Image, FIRST_BIN + SEGMENTS * SEGMENT_BIN);
    }

    Key = Data(Image, Image->Root);
    Key->Signature = CM_KEY_NODE_SIGNATURE;
    Key->Flags = KEY_HIVE_ENTRY | KEY_NO_DELETE | KEY_COMP_NAME;
    Key->Parent = Key->Security = Key->Class = HCELL_NIL;
    Key->SubKeyLists[Stable] = Key->SubKeyLists[Volatile] = HCELL_NIL;
    Key->ValueList.Count = 1;
    Key->ValueList.List = Image->ValueList;
    Key->NameLength = 1;
    *(PCHAR)Key->Name = 'R';
    *(PHCELL_INDEX)Data(Image, Image->ValueList) = Image->Value;

    Value = Data(Image, Image->Value);
    Value->Signature = CM_KEY_VALUE_SIGNATURE;
    Value->NameLength = 1;
    Value->DataLength = LARGE;
    Value->Data = Image->Big;
    Value->Type = 3;
    Value->Flags = VALUE_COMP_NAME;
    *(PCHAR)Value->Name = 'V';

    Base = (PHBASE_BLOCK)Image->Data;
    Base->Signature = HV_HBLOCK_SIGNATURE;
    Base->Sequence1 = Base->Sequence2 = 1;
    Base->Major = HSYS_MAJOR;
    Base->Minor = Minor;
    Base->Type = HFILE_TYPE_PRIMARY;
    Base->Format = HBASE_FORMAT_MEMORY;
    Base->RootCell = Image->Root;
    Base->Length = IMAGE_SIZE - HBLOCK_SIZE;
    Base->Cluster = 1;
}

static VOID
LoadImage(IMAGE *Image, PCMHIVE Hive)
{
    PHBASE_BLOCK Base = (PHBASE_BLOCK)Image->Data;

    Base->CheckSum = HvpHiveHeaderChecksum(Base);
    memset(Hive, 0, sizeof(*Hive));
    if (!CHECK(NT_SUCCESS(HvInitialize(&Hive->Hive, HINIT_MEMORY, 0, HFILE_TYPE_PRIMARY, Image->Data,
                                       CmpAllocate, CmpFree, NULL, NULL, 1, NULL))))
        exit(1);
    RtlClearAllBits(&Hive->Hive.DirtyVector);
    Hive->Hive.DirtyCount = 0;
}

static VOID
CreateHive(PCMHIVE Hive, USHORT Minor)
{
    memset(Hive, 0, sizeof(*Hive));
    if (!NT_SUCCESS(HvInitialize(&Hive->Hive, HINIT_CREATE, HIVE_NOLAZYFLUSH, HFILE_TYPE_PRIMARY, NULL,
                                 CmpAllocate, CmpFree, NULL, NULL, 1, NULL)) ||
        !CmCreateRootNode(&Hive->Hive, L"R"))
        abort();
    Hive->Hive.Version = Hive->Hive.BaseBlock->Minor = Minor;
}

static ULONG
CountCells(PHHIVE Hive, HSTORAGE_TYPE Storage)
{
    ULONG Block, Offset, Size, Count = 0;
    PHCELL Header;
    PHBIN Header2;

    for (Block = 0; Block < Hive->Storage[Storage].Length / HBLOCK_SIZE; Block += Header2->Size / HBLOCK_SIZE)
    {
        Header2 = HvpLookupBin(Hive, Storage, Block);
        if (!CHECK(HvpCheckBinCells(Header2)))
            exit(1);
        for (Offset = sizeof(HBIN); Offset < Header2->Size; Offset += Size)
        {
            Header = (PHCELL)((PUCHAR)Header2 + Offset);
            Size = abs(Header->Size);
            Count += Header->Size < 0;
        }
    }
    return Count;
}

static PCHILD_LIST
RootValues(PHHIVE Hive)
{
    return &((PCM_KEY_NODE)HvGetCell(Hive, Hive->BaseBlock->RootCell))->ValueList;
}

static PCM_KEY_VALUE
FirstValue(PHHIVE Hive, PCHILD_LIST List)
{
    return (PCM_KEY_VALUE)HvGetCell(Hive, ((PCELL_DATA)HvGetCell(Hive, List->List))->u.KeyList[0]);
}

static VOID
CheckValue(PHHIVE Hive, PCHILD_LIST List)
{
    PCM_KEY_VALUE Value;
    HCELL_INDEX ToRelease;
    BOOLEAN Allocated;
    PVOID Buffer;
    ULONG Length;

    if (!CHECK(List->Count == 1))
        return;
    Value = FirstValue(Hive, List);
    if (!CHECK(CmpReadValueData(Hive, Value, &Length, &Buffer, &Allocated, &ToRelease)))
        return;
    CHECK(Length == LARGE);
    if (!Allocated)
    {
        CHECK((ULONG)HvGetCellSize(Hive, Buffer) >= LARGE);
    }
    else
    {
        PCM_BIG_DATA Big = (PCM_BIG_DATA)HvGetCell(Hive, Value->Data);
        PCELL_DATA Segments = HvGetCell(Hive, Big->List);
        ULONG i;

        CHECK(Hive->Version >= HSYS_WHISTLER_BETA1);
        for (i = 0; i < Big->Count; i++)
            CHECK((ULONG)HvGetCellSize(Hive, HvGetCell(Hive, Segments->u.KeyList[i])) >= CM_KEY_VALUE_BIG);
    }
    CHECK(IsPattern(Buffer, LARGE));
    if (Allocated)
        ExFreePool(Buffer);
}

static VOID
Whole(ULONG Minor)
{
    IMAGE Image;
    CMHIVE Hive;
    ULONG Cells;

    BuildImage(&Image, (USHORT)Minor);
    LoadImage(&Image, &Hive);
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS) == CM_CHECK_REGISTRY_GOOD);
    CHECK(Hive.Hive.DirtyCount == 0);
    CheckValue(&Hive.Hive, RootValues(&Hive.Hive));

    Cells = CountCells(&Hive.Hive, Stable);
    CHECK(CmpFreeValue(&Hive.Hive, Image.Value));
    CHECK(CountCells(&Hive.Hive, Stable) == Cells - (Minor >= HSYS_WHISTLER_BETA1 ? 3 + SEGMENTS : 2));
}

/* The largest value of one cell, and one byte more */
static VOID
Write(ULONG Size)
{
    IMAGE Image;
    CMHIVE Hive;
    PCM_KEY_VALUE Value;
    HCELL_INDEX ToRelease;
    PUCHAR Bytes = malloc(Size);
    BOOLEAN Allocated;
    PVOID Buffer;
    ULONG Length, i;

    for (i = 0; i < Size; i++)
        Bytes[i] = Pattern(i);
    BuildImage(&Image, HSYS_WHISTLER);
    LoadImage(&Image, &Hive);
    CHECK(CmpWriteValueData(&Hive.Hive, Stable, Image.Value, REG_BINARY, Bytes, Size, 0) == STATUS_SUCCESS);
    Value = (PCM_KEY_VALUE)HvGetCell(&Hive.Hive, Image.Value);
    CHECK(Value->DataLength == Size);
    if (!CHECK(CmpReadValueData(&Hive.Hive, Value, &Length, &Buffer, &Allocated, &ToRelease)))
        return;
    CHECK(Length == Size && Allocated == (Size > CM_KEY_VALUE_BIG));
    CHECK(IsPattern(Buffer, Size));
    if (Allocated)
        ExFreePool(Buffer);
    free(Bytes);
}

static VOID
Dirty(ULONG Unused)
{
    IMAGE Image;
    CMHIVE Hive;
    ULONG i;

    BuildImage(&Image, HSYS_WHISTLER);
    LoadImage(&Image, &Hive);
    CHECK(CmpMarkValueDataDirty(&Hive.Hive, (PCM_KEY_VALUE)HvGetCell(&Hive.Hive, Image.Value)));
    CHECK(HvIsCellDirty(&Hive.Hive, Image.Big));
    CHECK(HvIsCellDirty(&Hive.Hive, Image.List));
    for (i = 0; i < SEGMENTS; i++)
        CHECK(HvIsCellDirty(&Hive.Hive, Image.Segments[i]));
}

static VOID
CopyBetween(ULONG Minors)
{
    PCHILD_LIST List;
    CMHIVE Source, Target;
    IMAGE Image;
    ULONG Cells, Failing;
    BOOLEAN Reached;
    NTSTATUS Status;

    for (Failing = 0, Reached = TRUE; Failing == 0 || Reached; Failing++)
    {
        BuildImage(&Image, (USHORT)(Minors >> 8));
        LoadImage(&Image, &Source);
        CreateHive(&Target, (USHORT)(Minors & 0xFF));
        List = RootValues(&Target.Hive);
        Cells = CountCells(&Target.Hive, Stable);
        Allocations = 0;
        FailAt = Failing;
        Status = CmpCopyKeyValueList(&Source.Hive, RootValues(&Source.Hive), &Target.Hive, List, Stable);
        Reached = Failing == 0 || Allocations >= Failing;
        FailAt = 0;
        List = RootValues(&Target.Hive);
        HvFree(&Source.Hive);
        free(Image.Data);
        if (NT_SUCCESS(Status))
        {
            CHECK(CmCheckRegistry(&Target, CHECK_FLAGS) == CM_CHECK_REGISTRY_GOOD);
            CheckValue(&Target.Hive, List);
        }
        else
        {
            CHECK(Reached);
            CHECK(List->Count == 0 && List->List == HCELL_NIL);
            CHECK(CountCells(&Target.Hive, Stable) == Cells);
        }
        HvFree(&Target.Hive);
    }
}

static VOID
CopyStorage(ULONG Unused)
{
    CHILD_LIST Shadow = { 0, HCELL_NIL };
    PCHILD_LIST List;
    ULONG Cells;
    IMAGE Image;
    CMHIVE Hive;

    BuildImage(&Image, HSYS_WHISTLER);
    LoadImage(&Image, &Hive);
    List = RootValues(&Hive.Hive);
    Cells = CountCells(&Hive.Hive, Stable);
    CHECK(NT_SUCCESS(CmpCopyKeyValueList(&Hive.Hive, List, &Hive.Hive, &Shadow, Volatile)));
    CHECK(CountCells(&Hive.Hive, Stable) == Cells);
    CHECK(CountCells(&Hive.Hive, Volatile) == 4 + SEGMENTS);
    CHECK(CmpFreeValue(&Hive.Hive, Image.Value));
    CheckValue(&Hive.Hive, &Shadow);

    HvFreeCell(&Hive.Hive, List->List);
    CHECK(NT_SUCCESS(CmpCopyKeyValueList(&Hive.Hive, &Shadow, &Hive.Hive, List, Stable)));
    List = RootValues(&Hive.Hive);
    CHECK(CmpFreeValue(&Hive.Hive, ((PCELL_DATA)HvGetCell(&Hive.Hive, Shadow.List))->u.KeyList[0]));
    HvFreeCell(&Hive.Hive, Shadow.List);
    CHECK(CountCells(&Hive.Hive, Volatile) == 0);
    CHECK(CountCells(&Hive.Hive, Stable) == Cells);
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS) == CM_CHECK_REGISTRY_GOOD);
    CheckValue(&Hive.Hive, List);
}

enum
{
    BigSignature, BigShort, CountNone, CountFew, CountSpare, CountMany, ListNone, ListOutside, ListInside, ListIsBig, ListIsFree, ListShort,
    SegmentNone, SegmentOutside, SegmentInside, SegmentIsFree, SegmentIsKey, SegmentShort, SegmentTwice, DamageCount
};

static const char *const DamageNames[] =
{
    "signature", "short header", "no segments", "too few segments", "a spare segment", "more segments than the list", "no list",
    "list outside of the hive", "list inside of a cell", "list is the header", "list is free", "short list",
    "empty segment", "segment outside of the hive", "segment inside of a cell", "segment is free", "segment is the key",
    "short segment", "segment used twice"
};

static VOID
Damage(IMAGE *Image, ULONG Kind)
{
    PCM_BIG_DATA Big = Data(Image, Image->Big);
    PHCELL_INDEX List = Data(Image, Image->List);

    switch (Kind)
    {
        case BigSignature: Big->Signature = 0x7878; break;
        case BigShort:
            memcpy(Data(Image, Image->Tail), Big, 4);
            ((PCM_KEY_VALUE)Data(Image, Image->Value))->Data = Image->Tail;
            break;
        case CountNone: Big->Count = 0; break;
        case CountFew: Big->Count = SEGMENTS - 1; break;
        case CountSpare:
            List[SEGMENTS] = Image->Tail;
            Big->Count = SEGMENTS + 1;
            break;
        case CountMany: Big->Count = 2000; break;
        case ListNone: Big->List = HCELL_NIL; break;
        case ListOutside: Big->List = OUTSIDE; break;
        case ListInside: Big->List += 4; break;
        case ListIsBig: Big->List = Image->Big; break;
        case ListIsFree: Big->List = Image->Free; break;
        case ListShort:
            *(PHCELL_INDEX)Data(Image, Image->Tail) = List[0];
            Big->List = Image->Tail;
            break;
        case SegmentNone: List[1] = HCELL_NIL; break;
        case SegmentOutside: List[1] = OUTSIDE; break;
        case SegmentInside: List[1] += 4; break;
        case SegmentIsFree: List[1] = Image->Free; break;
        case SegmentIsKey: List[1] = Image->Root; break;
        case SegmentShort: List[1] = Image->Tail; break;
        case SegmentTwice: List[1] = List[0]; break;
    }
}

static VOID
LoadDamaged(ULONG Kind)
{
    IMAGE Image;
    CMHIVE Hive;

    BuildImage(&Image, HSYS_WHISTLER);
    Damage(&Image, Kind);
    LoadImage(&Image, &Hive);
    CmpSelfHeal = FALSE;
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS) != CM_CHECK_REGISTRY_GOOD);
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS | CM_CHECK_REGISTRY_FIX_HIVE) == CM_CHECK_REGISTRY_GOOD);
    CHECK(RootValues(&Hive.Hive)->Count == 0);
    CHECK(Hive.Hive.DirtyCount != 0);
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS) == CM_CHECK_REGISTRY_GOOD);
}

static VOID
ReadDamaged(ULONG Kind)
{
    HCELL_INDEX ToRelease;
    BOOLEAN Allocated;
    PVOID Buffer;
    ULONG Length;
    IMAGE Image;
    CMHIVE Hive;

    if (Kind == SegmentTwice || Kind == CountSpare)
        return;
    BuildImage(&Image, HSYS_WHISTLER);
    Damage(&Image, Kind);
    LoadImage(&Image, &Hive);
    CHECK(!CmpReadValueData(&Hive.Hive, (PCM_KEY_VALUE)HvGetCell(&Hive.Hive, Image.Value),
                            &Length, &Buffer, &Allocated, &ToRelease));
    CHECK(Buffer == NULL && !Allocated);
}

static BOOLEAN
HasWholeCells(ULONG Kind)
{
    return Kind == CountFew || Kind == CountSpare || Kind == SegmentIsKey || Kind == SegmentShort || Kind == SegmentTwice;
}

static VOID
DirtyDamaged(ULONG Kind)
{
    IMAGE Image;
    CMHIVE Hive;

    BuildImage(&Image, HSYS_WHISTLER);
    Damage(&Image, Kind);
    LoadImage(&Image, &Hive);
    CHECK(CmpMarkBigValueDataDirty(&Hive.Hive, ((PCM_KEY_VALUE)HvGetCell(&Hive.Hive, Image.Value))->Data) ==
          HasWholeCells(Kind));
}

static VOID
FreeDamaged(ULONG Kind)
{
    IMAGE Image;
    CMHIVE Hive;
    ULONG Cells;

    if (Kind == SegmentTwice)
        return;
    BuildImage(&Image, HSYS_WHISTLER);
    Damage(&Image, Kind);
    LoadImage(&Image, &Hive);
    Cells = CountCells(&Hive.Hive, Stable);
    CmpFreeBigValueData(&Hive.Hive, ((PCM_KEY_VALUE)HvGetCell(&Hive.Hive, Image.Value))->Data);
    if (HasWholeCells(Kind))
        CHECK(CountCells(&Hive.Hive, Stable) == Cells - 2 - (Kind == CountFew ? SEGMENTS - 1 : Kind == CountSpare ? SEGMENTS + 1 : SEGMENTS));
    else
        CHECK(CountCells(&Hive.Hive, Stable) == Cells);
}

static VOID
LoadUncounted(ULONG Index)
{
    PCHILD_LIST List;
    IMAGE Image;
    CMHIVE Hive;

    BuildImage(&Image, HSYS_MINOR);
    List = &((PCM_KEY_NODE)Data(&Image, Image.Root))->ValueList;
    List->Count = 0;
    List->List = Index;
    LoadImage(&Image, &Hive);
    CHECK(CmCheckRegistry(&Hive, CHECK_FLAGS) == CM_CHECK_REGISTRY_GOOD);
    List = RootValues(&Hive.Hive);
    CHECK(List->Count == 0);
    CHECK(List->List == HCELL_NIL);
    CHECK((Hive.Hive.DirtyCount != 0) == (Index != HCELL_NIL));
}

static ULONG
Run(const char *Name, const char *Detail, VOID (*Test)(ULONG), ULONG Argument)
{
    char Text[128];
    int Status;
    pid_t Child;

    snprintf(Text, sizeof(Text), "%s%s%s", Name, *Detail ? ": " : "", Detail);
    Cases++;
    fflush(stdout);
    Child = fork();
    if (Child == 0)
    {
        Context = Text;
        Test(Argument);
        fflush(stdout);
        _exit(Failures != 0);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child)
        abort();
    if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
        return 0;
    printf("FAILED %s (%s %d)\n", Text, WIFEXITED(Status) ? "exit" : "signal",
           WIFEXITED(Status) ? WEXITSTATUS(Status) : WTERMSIG(Status));
    return 1;
}

int
main(void)
{
    ULONG Kind, Failed = 0;

    Failed += Run("one cell", "", Whole, HSYS_MINOR);
    Failed += Run("segments", "", Whole, HSYS_WHISTLER);
    Failed += Run("write", "one full cell", Write, CM_KEY_VALUE_BIG);
    Failed += Run("write", "one byte over a cell", Write, CM_KEY_VALUE_BIG + 1);
    Failed += Run("mark dirty", "", Dirty, 0);
    Failed += Run("copy", "segments to segments", CopyBetween, HSYS_WHISTLER << 8 | HSYS_WHISTLER);
    Failed += Run("copy", "segments to one cell", CopyBetween, HSYS_WHISTLER << 8 | HSYS_MINOR);
    Failed += Run("copy", "one cell to segments", CopyBetween, HSYS_MINOR << 8 | HSYS_WHISTLER);
    Failed += Run("copy", "one cell to one cell", CopyBetween, HSYS_MINOR << 8 | HSYS_MINOR);
    Failed += Run("copy", "through volatile storage", CopyStorage, 0);
    for (Kind = 0; Kind < DamageCount; Kind++)
    {
        Failed += Run("load", DamageNames[Kind], LoadDamaged, Kind);
        Failed += Run("read", DamageNames[Kind], ReadDamaged, Kind);
        Failed += Run("dirty", DamageNames[Kind], DirtyDamaged, Kind);
        Failed += Run("free", DamageNames[Kind], FreeDamaged, Kind);
    }
    Failed += Run("no values", "no list", LoadUncounted, HCELL_NIL);
    Failed += Run("no values", "list outside of the hive", LoadUncounted, OUTSIDE);
    Failed += Run("no values", "odd list index", LoadUncounted, 0x21);
    printf("value_cells: %u cases, %u failed\n", (unsigned)Cases, (unsigned)Failed);
    return Failed != 0;
}
