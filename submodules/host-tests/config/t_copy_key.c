/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A key is copied to another hive as a whole or not at all
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmhiveload.c"
#include "ntos/config/cmcontrolset.c"
#include <hostrt.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define LARGE_CLASS 5000
#define LARGE_VALUE 9000

static CMHIVE Source, Target;
static CM_KEY_CONTROL_BLOCK Kcb, LowKcb;
static ULONG Destroyed;

/* What the files under test need from the rest of the registry and of the kernel: no key but the restored one is open */
ULONG CmpHashTableSize = 0;
static CM_KEY_HASH_TABLE_ENTRY CacheTable[1];
PCM_KEY_HASH_TABLE_ENTRY CmpCacheTable = CacheTable;
BOOLEAN CmpSpecialBootCondition = FALSE, CmpSelfHeal = FALSE, CmpNoWrite = FALSE;
ULONG CmpBootType = 0;
PCMHIVE CmiVolatileHive;
const LUID SeRestorePrivilege = { SE_RESTORE_PRIVILEGE, 0 }, SeBackupPrivilege = { SE_BACKUP_PRIVILEGE, 0 };
HIVE_LIST_ENTRY CmpMachineHiveList[CMP_SYSTEM_HIVE + 1];
VOID NTAPI CmpLazyFlush(VOID) { }
BOOLEAN NTAPI CmpTestRegistryLock(VOID) { return TRUE; }
BOOLEAN NTAPI CmpTestRegistryLockExclusive(VOID) { return TRUE; }
VOID NTAPI CmpForgetCachedSecurity(PCM_KEY_SECURITY_CACHE Cached) { }
BOOLEAN NTAPI RtlValidRelativeSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, ULONG Length, SECURITY_INFORMATION Required)
{
    return Length >= sizeof(SECURITY_DESCRIPTOR_RELATIVE) && ((PISECURITY_DESCRIPTOR_RELATIVE)Descriptor)->Revision == SECURITY_DESCRIPTOR_REVISION;
}
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return TRUE; }
static PCM_KEY_NODE UpdatedFrom;
VOID NTAPI CmpCleanUpSubKeyInfo(PCM_KEY_CONTROL_BLOCK Block) { }
VOID NTAPI CmpCleanUpKcbValueCache(PCM_KEY_CONTROL_BLOCK Block) { }
VOID NTAPI CmpUpdateKcbFromNode(PCM_KEY_CONTROL_BLOCK Block, PCM_KEY_NODE Node) { UpdatedFrom = Node; }
VOID NTAPI CmpFlushNotifiesOnKeyBodyList(PCM_KEY_CONTROL_BLOCK Block, BOOLEAN LockHeld) { }
VOID NTAPI CmpRemoveKeyControlBlock(PCM_KEY_CONTROL_BLOCK Block) { }

/* No memory is left once an allocation has failed */
static BOOLEAN StaysOut;
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    PVOID Block;

    if (HostPoolFailAfter == 0)
    {
        if (!StaysOut)
            HostPoolFailAfter = -1;
        return NULL;
    }
    if (HostPoolFailAfter > 0)
        HostPoolFailAfter--;
    HostPoolAllocations++;
    Block = malloc(Size);
    memset(Block, 0xA5, Size);
    return Block;
}
VOID NTAPI CmpReportNotify(PCM_KEY_CONTROL_BLOCK Block, PHHIVE Hive, HCELL_INDEX Cell, ULONG Filter) { }

static ULONG LocksHeld;
VOID NTAPI CmpLockRegistryExclusive(VOID) { HOST_CHECK(!LocksHeld++); }
VOID NTAPI CmpUnlockRegistry(VOID) { HOST_CHECK(!--LocksHeld); }

/* The walk over the open keys below one of them, as cmkeycache.c has it */
#include "copy_key_walk.h"

/* The Select key: the last known good control set is number 2 */
static ULONG SavedNumber;
NTSTATUS NTAPI ZwOpenKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    *Handle = (HANDLE)4;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwQueryValueKey(HANDLE Handle, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Data, ULONG Length, PULONG Returned)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Data;

    Value->Type = REG_DWORD;
    Value->DataLength = sizeof(ULONG);
    *(PULONG)Value->Data = 2;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwSetValueKey(HANDLE Handle, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Length)
{
    if (Name->Buffer[0] == L'L')
        SavedNumber = *(PULONG)Data;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Block) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwFlushKey(HANDLE Handle) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

static PVOID NTAPI Allocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag) { return ExAllocatePoolWithTag(PagedPool, (Size + 15) & ~(SIZE_T)15, Tag); }
static VOID NTAPI Free(PVOID Buffer, ULONG Quota) { ExFreePool(Buffer); }
static BOOLEAN NTAPI WriteFile(PHHIVE Hive, ULONG Type, PULONG Offset, PVOID Buffer, SIZE_T Length) { return TRUE; }

/* A new hive is the target, the file that is restored is the source hive */
NTSTATUS NTAPI CmpInitializeScratchHive(PCMHIVE *Hive)
{
    *Hive = &Target;
    memset(&Target, 0, sizeof(Target));
    CmpInitSecurityCache(&Target);
    return HvInitialize(&Target.Hive, HINIT_CREATE, HIVE_VOLATILE, HFILE_TYPE_PRIMARY, NULL, Allocate, Free, WriteFile, NULL, 1, NULL);
}
NTSTATUS NTAPI CmpInitializeHive(PCMHIVE *Hive, ULONG Operation, ULONG Flags, ULONG FileType, PVOID Data, HANDLE Primary, HANDLE Log1,
                                 HANDLE Log2, HANDLE External, PCUNICODE_STRING Name, ULONG Check)
{
    *Hive = &Source;
    return STATUS_SUCCESS;
}
static PCMHIVE Scratch = &Source;
NTSTATUS NTAPI CmpDestroyHive(PCMHIVE Hive)
{
    HOST_CHECK(Hive == Scratch);
    Destroyed++;
    return STATUS_SUCCESS;
}

static PCM_KEY_NODE Node(PCMHIVE Hive, HCELL_INDEX Cell) { return (PCM_KEY_NODE)HvGetCell(&Hive->Hive, Cell); }
static HCELL_INDEX RootCell(PCMHIVE Hive) { return Hive->Hive.BaseBlock->RootCell; }

static HCELL_INDEX NewCell(PCMHIVE Hive, ULONG Length, UCHAR Fill)
{
    HCELL_INDEX Cell = HvAllocateCell(&Hive->Hive, Length, Stable, HCELL_NIL);

    if (Cell == HCELL_NIL)
        HostFail("no cell for the hive of the test");
    memset(HvGetCell(&Hive->Hive, Cell), Fill, Length);
    return Cell;
}

static VOID AddValue(PCMHIVE Hive, HCELL_INDEX Key, CHAR Name, ULONG Length)
{
    HCELL_INDEX Cell = NewCell(Hive, FIELD_OFFSET(CM_KEY_VALUE, Name) + 1, 0);
    HCELL_INDEX Data = NewCell(Hive, Length, Name);
    PCM_KEY_VALUE Value = (PCM_KEY_VALUE)HvGetCell(&Hive->Hive, Cell);

    Value->Signature = CM_KEY_VALUE_SIGNATURE;
    Value->NameLength = 1;
    Value->DataLength = Length;
    Value->Data = Data;
    Value->Type = REG_BINARY;
    Value->Flags = VALUE_COMP_NAME;
    Value->Name[0] = Name;
    HOST_CHECK(NT_SUCCESS(CmpAddValueToList(&Hive->Hive, Cell, Node(Hive, Key)->ValueList.Count, Stable, &Node(Hive, Key)->ValueList)));
}

/* Every key of a hive has the security of its root */
static HCELL_INDEX AddKey(PCMHIVE Hive, HCELL_INDEX Parent, PCWSTR Text, ULONG ClassLength)
{
    PCM_KEY_NODE Key;
    UNICODE_STRING Name;
    HCELL_INDEX Cell, Class = HCELL_NIL;

    RtlInitUnicodeString(&Name, Text);
    if (ClassLength)
        Class = NewCell(Hive, ClassLength, (UCHAR)Text[0]);
    Cell = NewCell(Hive, FIELD_OFFSET(CM_KEY_NODE, Name) + CmpNameSize(&Hive->Hive, &Name), 0);
    Key = Node(Hive, Cell);
    Key->Signature = CM_KEY_NODE_SIGNATURE;
    Key->Flags = KEY_COMP_NAME;
    Key->Parent = Parent;
    Key->Class = Class;
    Key->ClassLength = (USHORT)ClassLength;
    Key->SubKeyLists[Stable] = Key->SubKeyLists[Volatile] = Key->ValueList.List = HCELL_NIL;
    Key->NameLength = CmpCopyName(&Hive->Hive, Key->Name, &Name);
    Key->Security = Node(Hive, RootCell(Hive))->Security;
    ((PCM_KEY_SECURITY)HvGetCell(&Hive->Hive, Key->Security))->ReferenceCount++;
    HOST_CHECK(CmpAddSubKey(&Hive->Hive, Parent, Cell));
    Node(Hive, Parent)->MaxNameLen = max(Node(Hive, Parent)->MaxNameLen, Name.Length);
    Node(Hive, Parent)->MaxClassLen = max(Node(Hive, Parent)->MaxClassLen, ClassLength);
    return Cell;
}

static VOID CreateHive(PCMHIVE Hive, UCHAR Control)
{
    HCELL_INDEX Cell;
    PCM_KEY_SECURITY Security;
    PISECURITY_DESCRIPTOR_RELATIVE Descriptor;

    memset(Hive, 0, sizeof(*Hive));
    CmpInitSecurityCache(Hive);
    if (!NT_SUCCESS(HvInitialize(&Hive->Hive, HINIT_CREATE, HIVE_NOLAZYFLUSH, HFILE_TYPE_PRIMARY, NULL, Allocate, Free, NULL, NULL, 1, NULL)) ||
        !CmCreateRootNode(&Hive->Hive, L"R"))
    {
        HostFail("no hive");
    }
    Cell = NewCell(Hive, FIELD_OFFSET(CM_KEY_SECURITY, Descriptor) + sizeof(*Descriptor), 0);
    Security = (PCM_KEY_SECURITY)HvGetCell(&Hive->Hive, Cell);
    Security->Signature = CM_KEY_SECURITY_SIGNATURE;
    Security->Flink = Security->Blink = Cell;
    Security->ReferenceCount = 1;
    Security->DescriptorLength = sizeof(*Descriptor);
    Descriptor = (PISECURITY_DESCRIPTOR_RELATIVE)&Security->Descriptor;
    Descriptor->Revision = SECURITY_DESCRIPTOR_REVISION;
    Descriptor->Sbz1 = Control;
    Descriptor->Control = SE_SELF_RELATIVE;
    Node(Hive, RootCell(Hive))->Security = Cell;
}

static HCELL_INDEX CreateSource(VOID)
{
    HCELL_INDEX Top, Middle, Leaf;

    CreateHive(&Source, 1);
    Top = AddKey(&Source, RootCell(&Source), L"Top", LARGE_CLASS);
    AddValue(&Source, Top, 'a', 10);
    AddValue(&Source, Top, 'b', LARGE_VALUE);
    Middle = AddKey(&Source, Top, L"Middle", 20);
    AddKey(&Source, Top, L"Other", 0);
    Leaf = AddKey(&Source, Middle, L"Leaf", LARGE_CLASS);
    AddValue(&Source, Leaf, 'c', LARGE_VALUE);
    return Top;
}

/* The cells a hive holds, and those that its keys lead to */
static ULONG CountCells(PCMHIVE Hive)
{
    ULONG Block, Offset, Size, Count = 0;
    PHBIN Bin;

    for (Block = 0; Block < Hive->Hive.Storage[Stable].Length / HBLOCK_SIZE; Block += Bin->Size / HBLOCK_SIZE)
    {
        Bin = HvpLookupBin(&Hive->Hive, Stable, Block);
        for (Offset = sizeof(HBIN); Offset < Bin->Size; Offset += Size)
        {
            LONG Header = ((PHCELL)((PUCHAR)Bin + Offset))->Size;

            Size = Header < 0 ? -Header : Header;
            Count += Header < 0;
        }
    }
    return Count;
}

static HCELL_INDEX Seen[256];
static ULONG SeenCount;

static VOID See(HCELL_INDEX Cell)
{
    ULONG i;

    if (Cell == HCELL_NIL)
        return;
    for (i = 0; i < SeenCount; i++)
    {
        if (Seen[i] == Cell)
            return;
    }
    if (SeenCount == RTL_NUMBER_OF(Seen))
        HostFail("too many cells");
    Seen[SeenCount++] = Cell;
}
static VOID SeeKey(PCMHIVE Hive, HCELL_INDEX Cell)
{
    PCM_KEY_NODE Key = Node(Hive, Cell);
    ULONG i;

    See(Cell);
    See(Key->Class);
    See(Key->Security);
    See(Key->ValueList.List);
    See(Key->SubKeyLists[Stable]);
    for (i = 0; i < Key->ValueList.Count; i++)
    {
        HCELL_INDEX Value = HvGetCell(&Hive->Hive, Key->ValueList.List)->u.KeyList[i];

        See(Value);
        See(((PCM_KEY_VALUE)HvGetCell(&Hive->Hive, Value))->Data);
    }
    for (i = 0; i < Key->SubKeyCounts[Stable]; i++)
    {
        HCELL_INDEX Child = CmpFindSubKeyByNumber(&Hive->Hive, Key, i);
        ULONG Length = Node(Hive, Child)->NameLength * sizeof(WCHAR);

        HOST_CHECK_MSG(Length <= Key->MaxNameLen, "%.*s: longest name %u, a key has %u", Key->NameLength, (char *)Key->Name,
                       Key->MaxNameLen, (unsigned)Length);
        HOST_CHECK_MSG(Node(Hive, Child)->ClassLength <= Key->MaxClassLen, "%.*s: longest class %u, a key has %u", Key->NameLength,
                       (char *)Key->Name, (unsigned)Key->MaxClassLen, Node(Hive, Child)->ClassLength);
        SeeKey(Hive, Child);
    }
}

static VOID CheckHive(PCMHIVE Hive)
{
    ULONG Cells = CountCells(Hive);

    SeenCount = 0;
    SeeKey(Hive, RootCell(Hive));
    HOST_CHECK_MSG(Cells == SeenCount, "%u cells, the keys lead to %u", (unsigned)Cells, (unsigned)SeenCount);
    HOST_CHECK(CmCheckRegistry(Hive, CM_CHECK_REGISTRY_VALIDATE_HIVE) == CM_CHECK_REGISTRY_GOOD);
}

/* The pages of a hive as they were written last */
static PUCHAR Written;
static ULONG WrittenBlocks;

static PVOID Page(PCMHIVE Hive, ULONG Block)
{
    PHBIN Bin = HvpLookupBin(&Hive->Hive, Stable, Block);

    return (PUCHAR)Bin + Block * HBLOCK_SIZE - Bin->FileOffset;
}

static VOID WriteOut(PCMHIVE Hive)
{
    ULONG i;

    WrittenBlocks = Hive->Hive.Storage[Stable].Length / HBLOCK_SIZE;
    Written = malloc(WrittenBlocks * HBLOCK_SIZE);
    for (i = 0; i < WrittenBlocks; i++)
        memcpy(Written + i * HBLOCK_SIZE, Page(Hive, i), HBLOCK_SIZE);
    RtlClearAllBits(&Hive->Hive.DirtyVector);
    Hive->Hive.DirtyCount = 0;
}

static VOID CheckDirty(PCMHIVE Hive)
{
    ULONG i;

    for (i = 0; i < Hive->Hive.Storage[Stable].Length / HBLOCK_SIZE; i++)
    {
        if (i < WrittenBlocks &&
            !memcmp(Written + i * HBLOCK_SIZE, Page(Hive, i), HBLOCK_SIZE))
        {
            continue;
        }
        HOST_CHECK_MSG(RtlCheckBit(&Hive->Hive.DirtyVector, i), "page %u has changed and will not be written", (unsigned)i);
    }
}

static PCMHIVE CopyHive = &Target;

static VOID CheckCopy(HCELL_INDEX SourceCell, HCELL_INDEX Cell, BOOLEAN Children)
{
    PCM_KEY_NODE Old = Node(&Source, SourceCell), Key = Node(CopyHive, Cell);
    ULONG i;

    HOST_CHECK(Key->Signature == CM_KEY_NODE_SIGNATURE);
    HOST_CHECK(CopyHive == &Source || (Key->NameLength == Old->NameLength && !memcmp(Key->Name, Old->Name, Key->NameLength)));
    HOST_CHECK(Key->ValueList.Count == Old->ValueList.Count);
    HOST_CHECK_MSG(Key->Security != HCELL_NIL, "the copy of %.*s has no security", Old->NameLength, (char *)Old->Name);
    HOST_CHECK(Key->ClassLength == Old->ClassLength);
    HOST_CHECK_MSG((Key->Class == HCELL_NIL) == (Old->Class == HCELL_NIL), "the copy of %.*s has no class", Old->NameLength, (char *)Old->Name);
    if (Key->Class != HCELL_NIL && Old->Class != HCELL_NIL)
        HOST_CHECK(!memcmp(HvGetCell(&CopyHive->Hive, Key->Class), HvGetCell(&Source.Hive, Old->Class), Key->ClassLength));
    if (!Children)
    {
        HOST_CHECK(Key->SubKeyCounts[Stable] == 0 && Key->SubKeyLists[Stable] == HCELL_NIL);
        return;
    }
    HOST_CHECK(Key->SubKeyCounts[Stable] == Old->SubKeyCounts[Stable]);
    for (i = 0; i < Old->SubKeyCounts[Stable] && i < Key->SubKeyCounts[Stable]; i++)
    {
        HCELL_INDEX Child = CmpFindSubKeyByNumber(&CopyHive->Hive, Key, i);

        HOST_CHECK(Node(CopyHive, Child)->Parent == Cell);
        CheckCopy(CmpFindSubKeyByNumber(&Source.Hive, Old, i), Child, TRUE);
    }
}

enum { CopyKey, CopyTree, MergeTree, RestoreTree, SaveMerged, SaveNewSet, SaveOldSet, CopyCount };
static const char *const CopyNames[] = { "key", "tree", "merge", "restore", "merged file", "new control set", "old control set" };

static VOID Report(ULONG Kind, LONG Failing, BOOLEAN Damaged, BOOLEAN Copied)
{
    printf("%s, %s %d: %s\n", CopyNames[Kind], Damaged ? "damaged security" : StaysOut ? "no memory after allocation" : "failing allocation", (int)Failing,
           Copied ? "copied" : "refused");
    fflush(stdout);
}

/* A tree laid over another one in a new hive, as NtSaveMergedKeys does */
static ULONG SaveWithout(LONG Failing, BOOLEAN Damaged)
{
    HCELL_INDEX Top, Low, Middle, Leaf;
    ULONG Used;
    BOOLEAN Saved;

    Top = CreateSource();
    Low = AddKey(&Source, RootCell(&Source), L"Low", 0);
    AddValue(&Source, Low, 'a', 3000);
    Middle = AddKey(&Source, Low, L"Middle", 0);
    AddKey(&Source, Middle, L"M", 0);
    Kcb.KeyHive = LowKcb.KeyHive = &Source.Hive;
    Kcb.KeyCell = Top;
    LowKcb.KeyCell = Low;
    CheckHive(&Source);
    Scratch = &Target;
    if (Damaged)
        ((PCM_KEY_SECURITY)HvGetCell(&Source.Hive, Node(&Source, Top)->Security))->Signature = 0;
    HostPoolAllocations = 0;
    HostPoolFailAfter = Failing;
    Saved = NT_SUCCESS(CmSaveMergedKeys(&Kcb, &LowKcb, (HANDLE)8));
    Used = HostPoolAllocations;
    HostPoolFailAfter = -1;

    Report(SaveMerged, Failing, Damaged, Saved);
    HOST_CHECK(Saved || Failing >= 0 || Damaged);
    HOST_CHECK(!Saved || (Destroyed == 1 && !Damaged));
    if (!Saved)
        return Used;
    CheckHive(&Target);
    Low = RootCell(&Target);
    HOST_CHECK(Node(&Target, Low)->SubKeyCounts[Stable] == 2 && Node(&Target, Low)->ValueList.Count == 2);
    Middle = CmpFindSubKeyByNumber(&Target.Hive, Node(&Target, Low), 0);
    HOST_CHECK(Node(&Target, Middle)->SubKeyCounts[Stable] == 2);
    Leaf = CmpFindSubKeyByNumber(&Target.Hive, Node(&Target, Middle), 0);
    CheckCopy(CmpFindSubKeyByNumber(&Source.Hive, Node(&Source, CmpFindSubKeyByNumber(&Source.Hive, Node(&Source, Top), 0)), 0), Leaf, TRUE);
    return Used;
}

/* No room is left in the pages of the hive, so that new cells do not touch them */
static VOID FillPages(PCMHIVE Hive)
{
    ULONG Length = Hive->Hive.Storage[Stable].Length;

    while (Hive->Hive.Storage[Stable].Length == Length)
        NewCell(Hive, 4, 0xEE);
}

/* The old control set and a key in it are open */
static CM_KEY_CONTROL_BLOCK SetKcb, GoneKcb;

static VOID OpenKeys(HCELL_INDEX Set, HCELL_INDEX Key)
{
    SetKcb.KeyHive = GoneKcb.KeyHive = &Source.Hive;
    SetKcb.KeyCell = Set;
    GoneKcb.KeyCell = Key;
    SetKcb.RefCount = GoneKcb.RefCount = 1;
    SetKcb.TotalLevels = 3;
    GoneKcb.TotalLevels = 5;
    GoneKcb.ParentKcb = &SetKcb;
    SetKcb.KeyHash.NextHash = &GoneKcb.KeyHash;
    CacheTable[0].Entry = &SetKcb.KeyHash;
    CmpHashTableSize = 1;
}

/* The control set that the system came up on is saved, as a new set or over an old one */
static ULONG SaveSetWithout(BOOLEAN Old, LONG Failing, BOOLEAN Damaged)
{
    HCELL_INDEX Set, Middle, Gone, Copy = HCELL_NIL, OldCell = HCELL_NIL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ControlSet002");
    PCM_KEY_SECURITY Security;
    ULONG Used, Cells, SeenBefore;
    BOOLEAN Saved;

    CreateHive(&Source, 1);
    CopyHive = &Source;
    Set = AddKey(&Source, RootCell(&Source), L"ControlSet001", LARGE_CLASS);
    AddValue(&Source, Set, 'a', LARGE_VALUE);
    Middle = AddKey(&Source, Set, L"Middle", 20);
    AddKey(&Source, AddKey(&Source, Middle, L"Deep", 0), L"LongerName", LARGE_CLASS);
    AddKey(&Source, Set, L"Other", 0);
    if (Old)
    {
        /* It has a key and values that the present one has no more */
        Copy = AddKey(&Source, RootCell(&Source), L"ControlSet002", LARGE_CLASS);
        AddValue(&Source, Copy, 'z', LARGE_VALUE);
        Middle = AddKey(&Source, Copy, L"Middle", 20);
        AddValue(&Source, Middle, 'y', 10);
        Gone = AddKey(&Source, Middle, L"Gone", 0);
        FillPages(&Source);
        AddKey(&Source, Middle, L"Deep", 0);
        OldCell = Copy;
        OpenKeys(Copy, Gone);
    }
    FillPages(&Source);
    CmpMachineHiveList[CMP_SYSTEM_HIVE].CmHive = &Source;
    Cells = CountCells(&Source);
    Security = (PCM_KEY_SECURITY)HvGetCell(&Source.Hive, Node(&Source, Set)->Security);
    SeenCount = 0;
    SeeKey(&Source, RootCell(&Source));
    SeenBefore = SeenCount;
    WriteOut(&Source);
    if (Damaged)
        Security->Signature = 0;
    HostPoolAllocations = 0;
    HostPoolFailAfter = Failing;
    Saved = NT_SUCCESS(CmpSaveBootControlSet(1));
    Used = HostPoolAllocations;
    HostPoolFailAfter = -1;
    Security->Signature = CM_KEY_SECURITY_SIGNATURE;

    Report(Old ? SaveOldSet : SaveNewSet, Failing, Damaged, Saved);
    HOST_CHECK(!LocksHeld);
    HOST_CHECK(Saved || Failing >= 0 || Damaged);
    HOST_CHECK_MSG(!Saved || !Damaged || Old, "a control set without its security counts as saved");
    HOST_CHECK(SavedNumber == (Saved ? 2 : 0));
    CheckDirty(&Source);
    Copy = CmpFindSubKeyByName(&Source.Hive, Node(&Source, RootCell(&Source)), &Name);
    if (Saved)
    {
        HOST_CHECK(Copy != HCELL_NIL);
        CheckCopy(Set, Copy, TRUE);
        HOST_CHECK_MSG(!Old || (SetKcb.KeyCell == Copy && !SetKcb.Delete && UpdatedFrom == Node(&Source, Copy)),
                       "the open control set does not show the saved one");
        HOST_CHECK_MSG(!Old || GoneKcb.Delete, "an open key that is gone does not know it");
    }
    else
    {
        /* The old set is whole, a new one is not there */
        HOST_CHECK_MSG(Copy == OldCell && CountCells(&Source) == Cells, "a save that failed leaves %d cells", (int)(CountCells(&Source) - Cells));
        HOST_CHECK(!Old || (!GoneKcb.Delete && SetKcb.KeyCell == Copy));
        if (Copy != OldCell || Old)
            return Used;
    }
    SeenCount = 0;
    SeeKey(&Source, RootCell(&Source));
    HOST_CHECK_MSG(CountCells(&Source) - Cells == SeenCount - SeenBefore, "%u new cells, the keys lead to %u", (unsigned)(CountCells(&Source) - Cells),
                   (unsigned)(SeenCount - SeenBefore));
    if (Copy != HCELL_NIL)
    {
        HOST_CHECK_MSG(Node(&Source, Copy)->Class != HCELL_NIL && Node(&Source, Copy)->ClassLength == LARGE_CLASS,
                       "the saved control set has no class");
        HOST_CHECK_MSG(Node(&Source, Copy)->Security != HCELL_NIL, "the saved control set has no security");
    }
    else
    {
        HOST_CHECK(CountCells(&Source) == Cells);
    }
    return Used;
}

/* Copies with one allocation that fails, or with a source whose security is damaged */
static ULONG CopyWithout(ULONG Kind, LONG Failing, BOOLEAN Damaged)
{
    HCELL_INDEX Anchor = HCELL_NIL, Copy = HCELL_NIL, Top, Here = HCELL_NIL;
    CM_KEY_BODY Body = { 0 };
    ULONG Cells, Used;
    BOOLEAN Copied, Linked;

    if (Kind == SaveMerged)
        return SaveWithout(Failing, Damaged);
    if (Kind == SaveNewSet || Kind == SaveOldSet)
        return SaveSetWithout(Kind == SaveOldSet, Failing, Damaged);
    Top = CreateSource();
    CreateHive(&Target, 2);
    if (Kind == RestoreTree)
    {
        Here = AddKey(&Target, RootCell(&Target), L"Here", 0);
        AddValue(&Target, Here, 'o', 100);
        AddKey(&Target, Here, L"Old", 0);
        Kcb.KeyHive = &Target.Hive;
        Kcb.KeyCell = Here;
        Body.KeyControlBlock = &Kcb;
    }
    if (Damaged)
        ((PCM_KEY_SECURITY)HvGetCell(&Source.Hive, Node(&Source, Top)->Security))->Signature = 0;
    CheckHive(&Target);
    Cells = CountCells(&Target);
    HostPoolAllocations = 0;
    HostPoolFailAfter = Failing;

    switch (Kind)
    {
        case CopyKey:
            Copy = CmpCopyOneKey(&Source.Hive, Top, &Target.Hive, Stable, &Anchor);
            Copied = Copy != HCELL_NIL;
            break;
        case CopyTree:
            Copied = NT_SUCCESS(CmpDeepCopyKey(&Source.Hive, Top, &Target.Hive, Stable, &Copy));
            break;
        case MergeTree:
            Copied = NT_SUCCESS(CmpOverlayKeyTree(&Source.Hive, RootCell(&Source), &Target.Hive, RootCell(&Target), Stable));
            if (Copied)
                Copy = CmpFindSubKeyByNumber(&Target.Hive, Node(&Target, RootCell(&Target)), 0);
            break;
        default:
            Copied = NT_SUCCESS(CmpRestoreKeyFromFile(&Body, NULL, 0));
            HOST_CHECK(Destroyed == 1);
            if (Copied)
                Copy = CmpFindSubKeyByNumber(&Target.Hive, Node(&Target, Here), 0);
            break;
    }
    Used = HostPoolAllocations;
    HostPoolFailAfter = -1;
    Report(Kind, Failing, Damaged, Copied);

    HOST_CHECK(Copied || Failing >= 0 || Damaged);
    HOST_CHECK_MSG(!Copied || !Damaged, "a key without its security counts as copied");
    if (Copied)
    {
        CheckCopy(Top, Copy, Kind != CopyKey);
        if (Kind == CopyKey || Kind == CopyTree)
        {
            HOST_CHECK(Node(&Target, Copy)->Parent == HCELL_NIL);
            HOST_CHECK(CmpLinkCopiedKey(&Target.Hive, RootCell(&Target), Copy));
        }
        Linked = Node(&Target, Copy)->Parent == (Kind == RestoreTree ? Here : RootCell(&Target));
        HOST_CHECK_MSG(Linked, "the copy does not know its parent");
        CheckHive(&Target);
        if (Kind != RestoreTree && Linked)
        {
            while (Node(&Target, Copy)->SubKeyCounts[Stable] != 0)
            {
                HCELL_INDEX Last = Copy;

                while (Node(&Target, Last)->SubKeyCounts[Stable] != 0)
                    Last = CmpFindSubKeyByNumber(&Target.Hive, Node(&Target, Last), 0);
                HOST_CHECK(NT_SUCCESS(CmpFreeKeyByCell(&Target.Hive, Last, TRUE)));
            }
            HOST_CHECK(NT_SUCCESS(CmpFreeKeyByCell(&Target.Hive, Copy, TRUE)));
            CheckHive(&Target);
            HOST_CHECK(CountCells(&Target) == Cells);
        }
    }
    else
    {
        CheckHive(&Target);
        if (Kind != RestoreTree)
            HOST_CHECK(CountCells(&Target) == Cells && Node(&Target, RootCell(&Target))->SubKeyCounts[Stable] == 0);
        else
            HOST_CHECK(Node(&Target, Here)->ValueList.Count == 1);
    }
    return Used;
}

/* Every copy has a process of its own */
static ULONG RunCopy(ULONG Kind, LONG Failing, BOOLEAN Damaged, BOOLEAN AllFail)
{
    unsigned int Counts[3] = { 0, 0, 0 };
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("no process");
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        alarm(20);
        StaysOut = AllFail;
        Counts[2] = CopyWithout(Kind, Failing, Damaged);
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        fprintf(stderr, "%s, %d: check failed: ended early, status %#x\n", CopyNames[Kind], (int)Failing, Status);
        Counts[0] = Counts[1] = 1;
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    return Counts[2];
}

int main(void)
{
    ULONG Kind, Total, i;

    for (Kind = 0; Kind < CopyCount; Kind++)
    {
        Total = RunCopy(Kind, -1, FALSE, FALSE);
        HOST_CHECK(Total != 0);
        for (i = 0; i < Total; i++)
        {
            RunCopy(Kind, i, FALSE, FALSE);
            RunCopy(Kind, i, FALSE, TRUE);
        }
        RunCopy(Kind, -1, TRUE, FALSE);
    }
    return HOST_CHECK_DONE();
}
