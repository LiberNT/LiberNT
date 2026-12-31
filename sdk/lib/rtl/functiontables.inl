/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Function tables that a process registers for generated code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The including file defines the entry type, its extent, the public names and the allocator */

#define CALLBACK_IDENTIFIER_BITS 0x3
#define MAXIMUM_CALLBACK_RANGE 0x7FFFFFFF

typedef enum _FUNCTION_TABLE_TYPE
{
    RF_SORTED,
    RF_UNSORTED,
    RF_CALLBACK,
    RF_KERNEL_DYNAMIC
} FUNCTION_TABLE_TYPE;

typedef struct _DYNAMIC_FUNCTION_TABLE
{
    LIST_ENTRY ListEntry;
    FUNCTION_TABLE_ENTRY *FunctionTable;
    LARGE_INTEGER TimeStamp;
    ULONG64 MinimumAddress;
    ULONG64 MaximumAddress;
    ULONG64 BaseAddress;
    PGET_RUNTIME_FUNCTION_CALLBACK Callback;
    PVOID Context;
    PWSTR OutOfProcessCallbackDll;
    FUNCTION_TABLE_TYPE Type;
    ULONG EntryCount;
    RTL_BALANCED_NODE TreeNodeMin;
    RTL_BALANCED_NODE TreeNodeMax;
} DYNAMIC_FUNCTION_TABLE, *PDYNAMIC_FUNCTION_TABLE;

C_ASSERT(FIELD_OFFSET(DYNAMIC_FUNCTION_TABLE, FunctionTable) == 0x10);
C_ASSERT(FIELD_OFFSET(DYNAMIC_FUNCTION_TABLE, BaseAddress) == 0x30);
C_ASSERT(FIELD_OFFSET(DYNAMIC_FUNCTION_TABLE, OutOfProcessCallbackDll) == 0x48);
C_ASSERT(FIELD_OFFSET(DYNAMIC_FUNCTION_TABLE, EntryCount) == 0x54);
C_ASSERT(FIELD_OFFSET(DYNAMIC_FUNCTION_TABLE, TreeNodeMin) == 0x58);
C_ASSERT(sizeof(DYNAMIC_FUNCTION_TABLE) == 0x88);

/* Callbacks have trees of their own, and a lookup asks them first */
typedef struct _FUNCTION_TABLE_TREES
{
    RTL_AVL_TREE Min;
    RTL_AVL_TREE Max;
} FUNCTION_TABLE_TREES, *PFUNCTION_TABLE_TREES;

static LIST_ENTRY FunctionTables = { &FunctionTables, &FunctionTables };
static FUNCTION_TABLE_TREES StaticTables, CallbackTables;
static RTL_SRWLOCK FunctionTablesLock = RTL_SRWLOCK_INIT;

#define TableFromEntry(Entry) CONTAINING_RECORD(Entry, DYNAMIC_FUNCTION_TABLE, ListEntry)

static
PDYNAMIC_FUNCTION_TABLE
AllocateFunctionTable(
    _In_ FUNCTION_TABLE_TYPE Type,
    _In_opt_ FUNCTION_TABLE_ENTRY *FunctionTable,
    _In_ ULONG EntryCount,
    _In_ ULONG64 BaseAddress,
    _In_ SIZE_T ExtraBytes)
{
    PDYNAMIC_FUNCTION_TABLE Table;

    Table = FUNCTION_TABLE_ALLOCATE(sizeof(*Table) + ExtraBytes);
    if (Table == NULL)
        return NULL;

    RtlZeroMemory(Table, sizeof(*Table));
    Table->Type = Type;
    Table->FunctionTable = FunctionTable;
    Table->EntryCount = EntryCount;
    Table->BaseAddress = BaseAddress;
    NtQuerySystemTime(&Table->TimeStamp);
    return Table;
}

static
PDYNAMIC_FUNCTION_TABLE
TableFromNode(
    _In_ PRTL_BALANCED_NODE Node,
    _In_ BOOLEAN ByMaximum)
{
    if (ByMaximum)
        return CONTAINING_RECORD(Node, DYNAMIC_FUNCTION_TABLE, TreeNodeMax);
    return CONTAINING_RECORD(Node, DYNAMIC_FUNCTION_TABLE, TreeNodeMin);
}

static
PFUNCTION_TABLE_TREES
TreesOfTable(
    _In_ PDYNAMIC_FUNCTION_TABLE Table)
{
    return Table->Type == RF_CALLBACK ? &CallbackTables : &StaticTables;
}

/* The tables of a tree may overlap. Its order then decides which one a lookup meets first. */
static
VOID
InsertTreeNode(
    _Inout_ PRTL_AVL_TREE Tree,
    _In_ ULONG64 Key,
    _Inout_ PRTL_BALANCED_NODE Node,
    _In_ BOOLEAN ByMaximum)
{
    PRTL_BALANCED_NODE Parent = NULL, Next = Tree->Root;
    BOOLEAN Right = FALSE;

    while (Next != NULL)
    {
        Parent = Next;
        Right = Key >= TableFromNode(Parent, ByMaximum)->MinimumAddress;
        Next = Parent->Children[Right];
    }
    RtlAvlInsertNodeEx(Tree, Parent, Right, Node);
}

static
VOID
LinkFunctionTable(
    _Inout_ PDYNAMIC_FUNCTION_TABLE Table)
{
    PFUNCTION_TABLE_TREES Trees = TreesOfTable(Table);

    InsertTailList(&FunctionTables, &Table->ListEntry);
    InsertTreeNode(&Trees->Min, Table->MinimumAddress, &Table->TreeNodeMin, FALSE);
    InsertTreeNode(&Trees->Max, Table->MaximumAddress, &Table->TreeNodeMax, TRUE);
}

static
VOID
UnlinkFunctionTable(
    _Inout_ PDYNAMIC_FUNCTION_TABLE Table)
{
    PFUNCTION_TABLE_TREES Trees = TreesOfTable(Table);

    ASSERT(Trees->Min.Root != NULL);
    ASSERT(Trees->Max.Root != NULL);
    RemoveEntryList(&Table->ListEntry);
    RtlAvlRemoveNode(&Trees->Min, &Table->TreeNodeMin);
    RtlAvlRemoveNode(&Trees->Max, &Table->TreeNodeMax);
}

static
VOID
InsertFunctionTable(
    _Inout_ PDYNAMIC_FUNCTION_TABLE Table)
{
    RtlAcquireSRWLockExclusive(&FunctionTablesLock);
    LinkFunctionTable(Table);
    RtlReleaseSRWLockExclusive(&FunctionTablesLock);
}

static
FUNCTION_TABLE_ENTRY *
SearchSortedEntries(
    _In_ PDYNAMIC_FUNCTION_TABLE Table,
    _In_ ULONG64 Rva)
{
    FUNCTION_TABLE_ENTRY *Entries = Table->FunctionTable, *Entry;
    ULONG Low = 0, High = Table->EntryCount, Middle;

    if (High == 0)
        return NULL;

    /* New code goes to the end of a growing table, so its last entry is the best first guess */
    if (Rva >= Entries[High - 1].BeginAddress)
        Low = High;

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (Rva < Entries[Middle].BeginAddress)
            High = Middle;
        else
            Low = Middle + 1;
    }

    if (Low == 0)
        return NULL;
    Entry = &Entries[Low - 1];
    return Rva < FUNCTION_TABLE_ENTRY_END(Table->BaseAddress, Entry) ? Entry : NULL;
}

static
FUNCTION_TABLE_ENTRY *
SearchUnsortedEntries(
    _In_ PDYNAMIC_FUNCTION_TABLE Table,
    _In_ ULONG64 Rva)
{
    FUNCTION_TABLE_ENTRY *Entry = Table->FunctionTable;
    ULONG Index;

    for (Index = 0; Index < Table->EntryCount; Index++, Entry++)
    {
        if (Rva >= Entry->BeginAddress && Rva < FUNCTION_TABLE_ENTRY_END(Table->BaseAddress, Entry))
            return Entry;
    }
    return NULL;
}

static
PDYNAMIC_FUNCTION_TABLE
SearchTree(
    _In_ PRTL_AVL_TREE Tree,
    _In_ ULONG64 ControlPc,
    _In_ BOOLEAN ByMaximum)
{
    PRTL_BALANCED_NODE Node = Tree->Root;
    PDYNAMIC_FUNCTION_TABLE Table;

    while (Node != NULL)
    {
        Table = TableFromNode(Node, ByMaximum);
        if (ControlPc < Table->MinimumAddress)
            Node = Node->Left;
        else if (ControlPc >= Table->MaximumAddress)
            Node = Node->Right;
        else
            return Table;
    }
    return NULL;
}

static
PDYNAMIC_FUNCTION_TABLE
FindCoveringTable(
    _In_ PFUNCTION_TABLE_TREES Trees,
    _In_ ULONG64 ControlPc)
{
    PDYNAMIC_FUNCTION_TABLE Table;

    Table = SearchTree(&Trees->Min, ControlPc, FALSE);
    if (Table == NULL)
        Table = SearchTree(&Trees->Max, ControlPc, TRUE);
    return Table;
}

FUNCTION_TABLE_ENTRY *
NTAPI
FUNCTION_TABLE_LOOKUP(
    _In_ ULONG64 ControlPc,
    _Out_ PULONG64 ImageBase,
    _In_opt_ FUNCTION_TABLE_HISTORY *HistoryTable)
{
    PGET_RUNTIME_FUNCTION_CALLBACK Callback = NULL;
    PDYNAMIC_FUNCTION_TABLE Table;
    FUNCTION_TABLE_ENTRY *Found = NULL;
    PVOID Context = NULL;

    UNREFERENCED_PARAMETER(HistoryTable);

    if (ReadPointerAcquire((PVOID *)&FunctionTables.Flink) == &FunctionTables)
        return NULL;

    RtlAcquireSRWLockShared(&FunctionTablesLock);
    Table = FindCoveringTable(&CallbackTables, ControlPc);
    if (Table != NULL)
    {
        Callback = Table->Callback;
        Context = Table->Context;
        *ImageBase = Table->BaseAddress;
    }
    else if ((Table = FindCoveringTable(&StaticTables, ControlPc)) != NULL)
    {
        if (Table->Type == RF_UNSORTED)
            Found = SearchUnsortedEntries(Table, ControlPc - Table->BaseAddress);
        else
            Found = SearchSortedEntries(Table, ControlPc - Table->BaseAddress);
        if (Found != NULL)
            *ImageBase = Table->BaseAddress;
    }
    RtlReleaseSRWLockShared(&FunctionTablesLock);

    /* The callback may register or remove tables itself */
    if (Table != NULL && Callback != NULL)
        Found = (FUNCTION_TABLE_ENTRY *)Callback(ControlPc, Context);
    return Found;
}

PLIST_ENTRY
NTAPI
FUNCTION_TABLE_API(GetFunctionTableListHead)(VOID)
{
    return &FunctionTables;
}

BOOLEAN
FUNCTION_TABLE_CDECL
FUNCTION_TABLE_API(AddFunctionTable)(
    _In_reads_(EntryCount) FUNCTION_TABLE_ENTRY *FunctionTable,
    _In_ DWORD EntryCount,
    _In_ ULONG64 BaseAddress)
{
    FUNCTION_TABLE_TYPE Type = RF_SORTED;
    ULONG64 First = FunctionTable[0].BeginAddress;
    ULONG64 End = FUNCTION_TABLE_ENTRY_END(BaseAddress, &FunctionTable[0]);
    PDYNAMIC_FUNCTION_TABLE Table;
    ULONG Index;

    for (Index = 1; Index < EntryCount; Index++)
    {
        if (FunctionTable[Index].BeginAddress < FunctionTable[Index - 1].BeginAddress)
            Type = RF_UNSORTED;
        First = min(First, FunctionTable[Index].BeginAddress);
        End = max(End, FUNCTION_TABLE_ENTRY_END(BaseAddress, &FunctionTable[Index]));
    }

    Table = AllocateFunctionTable(Type, FunctionTable, EntryCount, BaseAddress, 0);
    if (Table == NULL)
        return FALSE;
    Table->MinimumAddress = BaseAddress + First;
    Table->MaximumAddress = BaseAddress + End;
    InsertFunctionTable(Table);
    return TRUE;
}

BOOLEAN
FUNCTION_TABLE_CDECL
FUNCTION_TABLE_API(InstallFunctionTableCallback)(
    _In_ ULONG64 TableIdentifier,
    _In_ ULONG64 BaseAddress,
    _In_ DWORD Length,
    _In_ PGET_RUNTIME_FUNCTION_CALLBACK Callback,
    _In_opt_ PVOID Context,
    _In_opt_ PCWSTR OutOfProcessCallbackDll)
{
    PDYNAMIC_FUNCTION_TABLE Table;
    SIZE_T NameBytes = 0;

    if ((TableIdentifier & CALLBACK_IDENTIFIER_BITS) != CALLBACK_IDENTIFIER_BITS ||
        Length > MAXIMUM_CALLBACK_RANGE)
    {
        return FALSE;
    }

    if (OutOfProcessCallbackDll != NULL)
        NameBytes = (wcslen(OutOfProcessCallbackDll) + 1) * sizeof(WCHAR);
    Table = AllocateFunctionTable(RF_CALLBACK, (FUNCTION_TABLE_ENTRY *)TableIdentifier, 0, BaseAddress, NameBytes);
    if (Table == NULL)
        return FALSE;

    Table->MinimumAddress = BaseAddress;
    Table->MaximumAddress = BaseAddress + Length;
    Table->Callback = Callback;
    Table->Context = Context;
    if (NameBytes != 0)
    {
        Table->OutOfProcessCallbackDll = (PWSTR)(Table + 1);
        RtlCopyMemory(Table->OutOfProcessCallbackDll, OutOfProcessCallbackDll, NameBytes);
    }
    InsertFunctionTable(Table);
    return TRUE;
}

BOOLEAN
FUNCTION_TABLE_CDECL
FUNCTION_TABLE_API(DeleteFunctionTable)(
    _In_ FUNCTION_TABLE_ENTRY *FunctionTable)
{
    PDYNAMIC_FUNCTION_TABLE Table = NULL;
    PLIST_ENTRY Entry;

    RtlAcquireSRWLockExclusive(&FunctionTablesLock);
    for (Entry = FunctionTables.Flink; Entry != &FunctionTables; Entry = Entry->Flink)
    {
        if (TableFromEntry(Entry)->FunctionTable == FunctionTable)
        {
            Table = TableFromEntry(Entry);
            UnlinkFunctionTable(Table);
            break;
        }
    }
    RtlReleaseSRWLockExclusive(&FunctionTablesLock);

    if (Table == NULL)
        return FALSE;
    FUNCTION_TABLE_FREE(Table);
    return TRUE;
}

DWORD
NTAPI
FUNCTION_TABLE_API(AddGrowableFunctionTable)(
    _Out_ PVOID *DynamicTable,
    _In_reads_(MaximumEntryCount) FUNCTION_TABLE_ENTRY *FunctionTable,
    _In_ DWORD EntryCount,
    _In_ DWORD MaximumEntryCount,
    _In_ ULONG_PTR RangeBase,
    _In_ ULONG_PTR RangeEnd)
{
    PDYNAMIC_FUNCTION_TABLE Table, Other;
    BOOLEAN Conflict = FALSE;
    PLIST_ENTRY Entry;

    if (EntryCount > MaximumEntryCount || RangeBase >= RangeEnd)
        __fastfail(FAST_FAIL_INVALID_ARG);

    Table = AllocateFunctionTable(RF_KERNEL_DYNAMIC, FunctionTable, EntryCount, RangeBase, 0);
    if (Table == NULL)
        return STATUS_NO_MEMORY;
    Table->MinimumAddress = RangeBase;
    Table->MaximumAddress = RangeEnd;

    RtlAcquireSRWLockExclusive(&FunctionTablesLock);
    for (Entry = FunctionTables.Flink; Entry != &FunctionTables && !Conflict; Entry = Entry->Flink)
    {
        Other = TableFromEntry(Entry);
        Conflict = Other->Type == RF_KERNEL_DYNAMIC &&
                   Other->MinimumAddress < RangeEnd &&
                   Other->MaximumAddress > RangeBase;
    }
    if (!Conflict)
        LinkFunctionTable(Table);
    RtlReleaseSRWLockExclusive(&FunctionTablesLock);

    if (Conflict)
    {
        FUNCTION_TABLE_FREE(Table);
        return STATUS_CONFLICTING_ADDRESSES;
    }
    *DynamicTable = Table;
    return STATUS_SUCCESS;
}

VOID
NTAPI
FUNCTION_TABLE_API(GrowFunctionTable)(
    _Inout_ PVOID DynamicTable,
    _In_ DWORD NewEntryCount)
{
    PDYNAMIC_FUNCTION_TABLE Table = DynamicTable;
    BOOLEAN Shrinks;

    if (Table->Type != RF_KERNEL_DYNAMIC)
        RtlRaiseStatus(STATUS_INVALID_PARAMETER);

    RtlAcquireSRWLockExclusive(&FunctionTablesLock);
    Shrinks = NewEntryCount < Table->EntryCount;
    if (!Shrinks)
        Table->EntryCount = NewEntryCount;
    RtlReleaseSRWLockExclusive(&FunctionTablesLock);

    if (Shrinks)
        RtlRaiseStatus(STATUS_INVALID_PARAMETER);
}

VOID
NTAPI
FUNCTION_TABLE_API(DeleteGrowableFunctionTable)(
    _In_ PVOID DynamicTable)
{
    PDYNAMIC_FUNCTION_TABLE Table = DynamicTable;
    PLIST_ENTRY Entry;

    if (Table->Type != RF_KERNEL_DYNAMIC)
        RtlRaiseStatus(STATUS_INVALID_PARAMETER);

    RtlAcquireSRWLockExclusive(&FunctionTablesLock);
    for (Entry = FunctionTables.Flink; Entry != &FunctionTables; Entry = Entry->Flink)
    {
        if (Entry == &Table->ListEntry)
        {
            UnlinkFunctionTable(Table);
            break;
        }
    }
    RtlReleaseSRWLockExclusive(&FunctionTablesLock);

    if (Entry == &FunctionTables)
        RtlRaiseStatus(STATUS_BAD_FUNCTION_TABLE);
    FUNCTION_TABLE_FREE(Table);
}
