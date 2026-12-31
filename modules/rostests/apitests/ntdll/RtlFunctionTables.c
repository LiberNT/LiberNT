/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for function tables of generated code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if defined(_M_ARM64)

#define PACKED_DATA(Bytes) (1 | ((Bytes) << 0))
#define MISS MAXULONG
#define NO_BASE 0x77

typedef struct _TABLE
{
    LIST_ENTRY ListEntry;
    PRUNTIME_FUNCTION FunctionTable;
    LARGE_INTEGER TimeStamp;
    ULONG64 MinimumAddress;
    ULONG64 MaximumAddress;
    ULONG64 BaseAddress;
    PVOID Callback;
    PVOID Context;
    PCWSTR OutOfProcessCallbackDll;
    ULONG Type;
    ULONG EntryCount;
} TABLE, *PTABLE;

static BOOLEAN (CDECL *pAddTable)(PRUNTIME_FUNCTION, DWORD, DWORD64);
static BOOLEAN (CDECL *pDeleteTable)(PRUNTIME_FUNCTION);
static BOOLEAN (CDECL *pInstallCallback)(DWORD64, DWORD64, DWORD, PGET_RUNTIME_FUNCTION_CALLBACK, PVOID, PCWSTR);
static DWORD (NTAPI *pAddGrowable)(PVOID *, PRUNTIME_FUNCTION, DWORD, DWORD, ULONG_PTR, ULONG_PTR);
static VOID (NTAPI *pGrow)(PVOID, DWORD);
static VOID (NTAPI *pDeleteGrowable)(PVOID);
static PLIST_ENTRY (NTAPI *pGetListHead)(VOID);
static ULONG64 Base;
static PRUNTIME_FUNCTION Entries;
static ULONG_PTR CallbackContext;
static RUNTIME_FUNCTION CallbackEntry = { 0x1000, { PACKED_DATA(0x20) } };

static PRUNTIME_FUNCTION CALLBACK Callback(DWORD64 ControlPc, PVOID Context)
{
    CallbackContext = (ULONG_PTR)Context;
    return ControlPc == Base + 0x1000 ? &CallbackEntry : NULL;
}

static void SetEntry(ULONG Index, ULONG Begin, ULONG UnwindData)
{
    Entries[Index].BeginAddress = Begin;
    Entries[Index].UnwindData = UnwindData;
}

static void ResetEntries(void)
{
    SetEntry(0, 0x1000, PACKED_DATA(0x20));
    SetEntry(1, 0x2000, 0x9000);
    SetEntry(2, 0x3000, PACKED_DATA(0x100));
    *(PULONG)(Base + 0x9000) = 0x40 / sizeof(ULONG);
}

static ULONG Lookup(ULONG Rva, PULONG64 ImageBase)
{
    PRUNTIME_FUNCTION Entry;

    *ImageBase = NO_BASE;
    CallbackContext = 0;
    Entry = RtlLookupFunctionEntry(Base + Rva, ImageBase, NULL);
    return Entry == NULL ? MISS : (ULONG)(Entry - Entries);
}

#define ok_lookup(Rva, Index) do \
{ \
    ULONG64 ImageBase_; \
    ULONG Index_ = Lookup(Rva, &ImageBase_); \
    ok(Index_ == (Index), "%x: entry %ld, expected %ld\n", (Rva), (LONG)Index_, (LONG)(Index)); \
    ok(ImageBase_ == ((Index) == MISS ? NO_BASE : Base), "%x: base %I64x\n", (Rva), ImageBase_); \
} while (0)

#define ok_callback(Rva, Value) do \
{ \
    ULONG64 ImageBase_; \
    (void)Lookup(Rva, &ImageBase_); \
    ok(CallbackContext == (Value), "%x: context %Iu\n", (Rva), CallbackContext); \
    ok(ImageBase_ != NO_BASE, "%x: no base\n", (Rva)); \
} while (0)

static PTABLE LastTable(void)
{
    return CONTAINING_RECORD(pGetListHead()->Blink, TABLE, ListEntry);
}

static void CheckTable(ULONG Type, ULONG Count, ULONG Minimum, ULONG Maximum)
{
    PTABLE Table = LastTable();

    ok_ptr(Table->FunctionTable, Entries);
    ok_long(Table->Type, Type);
    ok_long(Table->EntryCount, Count);
    ok(Table->MinimumAddress == Base + Minimum, "Minimum %I64x\n", Table->MinimumAddress - Base);
    ok(Table->MaximumAddress == Base + Maximum, "Maximum %I64x\n", Table->MaximumAddress - Base);
    ok(Table->BaseAddress == Base, "Base %I64x\n", Table->BaseAddress);
    ok(Table->TimeStamp.QuadPart != 0, "No time stamp\n");
}

static NTSTATUS Catch(PVOID Routine, PVOID Table, ULONG Count)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ((VOID (NTAPI *)(PVOID, ULONG))Routine)(Table, Count);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static void TestStatic(void)
{
    ResetEntries();
    ok_bool_true(pAddTable(Entries, 3, Base), "Add returned");
    CheckTable(0, 3, 0x1000, 0x3100);
    ok_lookup(0xFFC, MISS);
    ok_lookup(0x1000, 0);
    ok_lookup(0x101C, 0);
    ok_lookup(0x1020, MISS);
    ok_lookup(0x203C, 1);
    ok_lookup(0x2040, MISS);
    ok_lookup(0x30FC, 2);
    ok_lookup(0x3100, MISS);
    ok_bool_true(pAddTable(Entries, 3, Base), "Second add returned");
    ok_bool_true(pDeleteTable(Entries), "Delete returned");
    ok_lookup(0x1000, 0);
    ok_bool_true(pDeleteTable(Entries), "Second delete returned");
    ok_bool_false(pDeleteTable(Entries), "Third delete returned");
    ok_bool_false(pDeleteTable(NULL), "Delete of NULL returned");
    ok_lookup(0x1000, MISS);

    pAddTable(Entries, 0, Base);
    CheckTable(0, 0, 0x1000, 0x1020);
    ok_lookup(0x1000, MISS);
    pDeleteTable(Entries);

    SetEntry(0, 0x3000, PACKED_DATA(0x100));
    SetEntry(2, 0x1000, PACKED_DATA(0x20));
    pAddTable(Entries, 3, Base);
    CheckTable(1, 3, 0x1000, 0x3100);
    ok_lookup(0x1000, 2);
    ok_lookup(0x2000, 1);
    ok_lookup(0x3000, 0);
    pDeleteTable(Entries);

    ResetEntries();
    SetEntry(1, 0x1010, PACKED_DATA(0x100));
    SetEntry(2, 0x1014, PACKED_DATA(0x10));
    pAddTable(Entries, 3, Base);
    CheckTable(0, 3, 0x1000, 0x1110);
    ok_lookup(0x1010, 1);
    ok_lookup(0x1020, 2);
    ok_lookup(0x1024, MISS);
    pDeleteTable(Entries);

    ResetEntries();
    SetEntry(1, 0x2000, 0x1000 | 3);
    pAddTable(Entries, 3, Base);
    ok_lookup(0x2000, 1);
    ok_lookup(0x2008, 1);
    ok_lookup(0x200C, MISS);
    pDeleteTable(Entries);

    SetEntry(1, 0x2000, 0x20 | 7);
    pAddTable(Entries, 3, Base);
    ok_lookup(0x2020, 1);
    ok_lookup(0x2024, MISS);
    pDeleteTable(Entries);
}

static void TestOrder(void)
{
    PVOID Growable;

    /* The order of overlapping tables depends on every other one, so start without any */
    while (!IsListEmpty(pGetListHead()))
        pDeleteGrowable(pGetListHead()->Flink);

    ResetEntries();
    ok_hex(pAddGrowable(&Growable, Entries, 1, 3, Base, Base + 0x5000), STATUS_SUCCESS);
    pAddTable(&Entries[1], 2, Base);
    ok_lookup(0x1000, 0);
    ok_lookup(0x2000, MISS);
    pDeleteGrowable(Growable);
    ok_lookup(0x1000, MISS);
    ok_lookup(0x2000, 1);

    ok_hex(pAddGrowable(&Growable, Entries, 1, 3, Base, Base + 0x5000), STATUS_SUCCESS);
    ok_lookup(0x1000, 0);
    ok_lookup(0x2000, 1);
    ok_bool_true(pInstallCallback(Base | 3, Base, 0x5000, Callback, (PVOID)5, NULL), "Install returned");
    ok_callback(0x1000, 5);
    ok_callback(0x2000, 5);
    ok_bool_true(pInstallCallback((Base + 0x1000) | 3, Base, 0x5000, Callback, (PVOID)6, NULL), "Install returned");
    ok_callback(0x2000, 5);
    ok_bool_true(pDeleteTable((PRUNTIME_FUNCTION)(Base | 3)), "Delete returned");
    ok_callback(0x2000, 6);
    ok_bool_true(pDeleteTable((PRUNTIME_FUNCTION)((Base + 0x1000) | 3)), "Delete returned");
    ok_lookup(0x2000, 1);
    pDeleteGrowable(Growable);
    pDeleteTable(&Entries[1]);
    ok_lookup(0x2000, MISS);
}

static void TestCallback(void)
{
    static const WCHAR Name[] = L"callback.dll";
    PRUNTIME_FUNCTION Identifier = (PRUNTIME_FUNCTION)(Base | 3);

    ok_bool_false(pInstallCallback(Base, Base, 0x5000, Callback, NULL, NULL), "Identifier 0 returned");
    ok_bool_false(pInstallCallback(Base | 1, Base, 0x5000, Callback, NULL, NULL), "Identifier 1 returned");
    ok_bool_false(pInstallCallback(Base | 3, Base, 0x80000000, Callback, NULL, NULL), "Long range returned");
    ok_bool_true(pInstallCallback(Base | 3, Base, 0x7FFFFFFF, Callback, NULL, NULL), "Longest range returned");
    ok_bool_true(pDeleteTable(Identifier), "Delete returned");
    ok_bool_true(pInstallCallback(Base | 3, Base, 0x5000, Callback, NULL, Name), "Named returned");
    ok_long(LastTable()->Type, 2);
    ok(LastTable()->OutOfProcessCallbackDll != Name, "The name was not copied\n");
    ok(!wcscmp(LastTable()->OutOfProcessCallbackDll, Name), "Other name\n");
    ok_bool_true(pDeleteTable(Identifier), "Delete returned");
}

static void TestGrowable(void)
{
    PVOID Growable = NULL, Second = (PVOID)0x55;

    ResetEntries();
    ok_hex(pAddGrowable(&Growable, Entries, 1, 3, Base, Base + 0x5000), STATUS_SUCCESS);
    ok_ptr(Growable, LastTable());
    CheckTable(3, 1, 0, 0x5000);
    ok_lookup(0x2000, MISS);
    pGrow(Growable, 2);
    ok_lookup(0x2000, 1);
    ok_lookup(0x3000, MISS);
    pGrow(Growable, 3);
    ok_lookup(0x3000, 2);
    ok_hex(Catch(pGrow, Growable, 2), STATUS_INVALID_PARAMETER);
    ok_lookup(0x3000, 2);
    ok_hex(pAddGrowable(&Second, Entries, 1, 3, Base + 0x4FFF, Base + 0x6000), STATUS_CONFLICTING_ADDRESSES);
    ok_ptr(Second, (PVOID)0x55);
    ok_hex(pAddGrowable(&Second, Entries, 0, 0, Base + 0x5000, Base + 0x6000), STATUS_SUCCESS);
    pGrow(Second, 1);
    ok_long(((PTABLE)Second)->EntryCount, 1);
    pDeleteGrowable(Second);
    ok_bool_true(pDeleteTable(Entries), "Delete returned");
    ok_lookup(0x1000, MISS);
    ok_hex(Catch(pGrow, NULL, 1), STATUS_ACCESS_VIOLATION);
    ok_hex(Catch(pDeleteGrowable, NULL, 0), STATUS_ACCESS_VIOLATION);

    SetEntry(0, 0x3000, PACKED_DATA(0x100));
    SetEntry(2, 0x1000, PACKED_DATA(0x20));
    pAddGrowable(&Growable, Entries, 3, 3, Base, Base + 0x3800);
    ok_lookup(0x1000, 2);
    ok_lookup(0x2000, MISS);
    ok_lookup(0x3000, MISS);
    pDeleteGrowable(Growable);

    ResetEntries();
    pAddTable(Entries, 1, Base);
    ok_hex(Catch(pGrow, LastTable(), 3), STATUS_INVALID_PARAMETER);
    ok_long(LastTable()->EntryCount, 1);
    ok_hex(Catch(pDeleteGrowable, LastTable(), 0), STATUS_INVALID_PARAMETER);
    ok_lookup(0x1000, 0);
    ok_bool_true(pDeleteTable(Entries), "Delete returned");
}

static void TestImageReference(void)
{
    PRUNTIME_FUNCTION Entry;
    ULONG64 ImageBase;
    ULONG UnwindData, Protect;

    Entry = RtlLookupFunctionEntry((ULONG64)TestStatic, &ImageBase, NULL);
    ok(Entry != NULL, "TestStatic has no entry\n");
    if (Entry == NULL || !VirtualProtect(Entry, sizeof(*Entry), PAGE_READWRITE, &Protect))
        return;
    UnwindData = Entry->UnwindData;
    Entry->UnwindData = (ULONG)((ULONG64)Entry - ImageBase) | 3;
    ok_ptr(RtlLookupFunctionEntry((ULONG64)TestStatic + 8, &ImageBase, NULL), Entry);
    ok_ptr(RtlLookupFunctionEntry((ULONG64)TestStatic + 12, &ImageBase, NULL), NULL);
    Entry->UnwindData = UnwindData;
    ok_ptr(RtlLookupFunctionEntry((ULONG64)TestStatic + 12, &ImageBase, NULL), Entry);
    VirtualProtect(Entry, sizeof(*Entry), Protect, &Protect);
}

START_TEST(RtlFunctionTables)
{
    HMODULE Module = GetModuleHandleW(L"ntdll.dll");

    pAddTable = (PVOID)GetProcAddress(Module, "RtlAddFunctionTable");
    pDeleteTable = (PVOID)GetProcAddress(Module, "RtlDeleteFunctionTable");
    pInstallCallback = (PVOID)GetProcAddress(Module, "RtlInstallFunctionTableCallback");
    pAddGrowable = (PVOID)GetProcAddress(Module, "RtlAddGrowableFunctionTable");
    pGrow = (PVOID)GetProcAddress(Module, "RtlGrowFunctionTable");
    pDeleteGrowable = (PVOID)GetProcAddress(Module, "RtlDeleteGrowableFunctionTable");
    pGetListHead = (PVOID)GetProcAddress(Module, "RtlGetFunctionTableListHead");
    Base = (ULONG64)VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Entries = (PRUNTIME_FUNCTION)(Base + 0x8000);

    TestStatic();
    TestCallback();
    TestGrowable();
    TestImageReference();
    TestOrder();
    VirtualFree((PVOID)Base, 0, MEM_RELEASE);
}

#else

START_TEST(RtlFunctionTables)
{
    skip("The entries of this test are ARM64 ones\n");
}

#endif
