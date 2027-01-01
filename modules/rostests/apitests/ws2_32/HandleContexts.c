/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The table of handle contexts that ws2_32 exports: results of its calls and its use from many threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <pseh/pseh2.h>

#define CRASHED  0xDEAD
/* Two handles this far apart share the bucket, and the slot in tables of 31 and of 61 */
#define DISTANCE ((ULONG_PTR)1024 * 31 * 61)
#define THREADS  4
#define OWNED    40
#define ROUNDS   200

typedef struct
{
    LONG References;
    HANDLE Handle;
} HANDLE_CONTEXT;

typedef BOOL (WINAPI *PVISIT)(PVOID Argument, HANDLE_CONTEXT *Context);

static DWORD (WINAPI *Create)(PVOID *Table);
static DWORD (WINAPI *Destroy)(PVOID Table);
static BOOL (WINAPI *Enumerate)(PVOID Table, PVISIT Visit, PVOID Argument);
static HANDLE_CONTEXT *(WINAPI *Insert)(PVOID Table, HANDLE_CONTEXT *Context);
static HANDLE_CONTEXT *(WINAPI *Reference)(PVOID Table, HANDLE Handle);
static DWORD (WINAPI *Remove)(PVOID Table, HANDLE_CONTEXT *Context);

static PVOID SharedTable;
static HANDLE_CONTEXT Fixed = { 1, (HANDLE)(ULONG_PTR)0x100 };
static volatile LONG Mistakes, Changing;

typedef struct
{
    PVOID Table;
    ULONG Count, StopAfter;
    BOOL Remove;
} WALK;

static HANDLE_CONTEXT
At(ULONG_PTR Handle)
{
    HANDLE_CONTEXT Context = { 1, (HANDLE)Handle };

    return Context;
}

static DWORD
TryRemove(PVOID Table, HANDLE_CONTEXT *Context)
{
    volatile DWORD Error = CRASHED;

    _SEH2_TRY
    {
        Error = Remove(Table, Context);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = CRASHED;
    }
    _SEH2_END;

    return Error;
}

static BOOL
Finds(PVOID Table, HANDLE_CONTEXT *Context)
{
    HANDLE_CONTEXT *Found = Reference(Table, Context->Handle);

    if (Found)
        InterlockedDecrement(&Found->References);

    return Found == Context;
}

static BOOL WINAPI
Visit(PVOID Argument, HANDLE_CONTEXT *Context)
{
    WALK *Walk = Argument;

    Walk->Count++;
    if (Walk->Remove)
        ok_dec(Remove(Walk->Table, Context), ERROR_SUCCESS);

    return Walk->Count == Walk->StopAfter ? FALSE : 2;
}

static void
TestResults(void)
{
    HANDLE_CONTEXT First = At(0x100), Same = At(0x100), Second = At(0x100 + DISTANCE), Third = At(0x104), Never = At(0x108);
    PVOID Table = NULL;
    WALK Walk;

    ok_dec(Destroy(NULL), ERROR_INVALID_PARAMETER);
    ok_dec(Create(&Table), ERROR_SUCCESS);
    if (!Table)
        return;

    ok(Reference(Table, First.Handle) == NULL, "Found in an empty table\n");
    ok_dec(TryRemove(Table, &First), ERROR_INVALID_PARAMETER);
    ZeroMemory(&Walk, sizeof(Walk));
    ok_int(Enumerate(Table, Visit, &Walk), TRUE);
    ok_dec(Walk.Count, 0);

    ok(Insert(Table, &First) == &First, "Not inserted\n");
    ok_long(First.References, 1);
    ok(Reference(Table, First.Handle) == &First, "Not found\n");
    ok_long(First.References, 2);
    ok(Reference(Table, Second.Handle) == NULL, "The handle in the same slot was found\n");
    ok_dec(TryRemove(Table, &Never), ERROR_INVALID_PARAMETER);
    ok_dec(TryRemove(Table, &Second), ERROR_INVALID_PARAMETER);
    ok_dec(TryRemove(Table, &Same), ERROR_INVALID_PARAMETER);
    ok(Finds(Table, &First), "Lost\n");

    ok(Insert(Table, &Same) == &First, "The context that was there is not returned\n");
    ok(Insert(Table, &Same) == &Same, "Not the context itself\n");
    ok(Finds(Table, &Same), "Not replaced\n");
    ok(Insert(Table, &Second) == &Second, "Not inserted\n");
    ok(Insert(Table, &Third) == &Third, "Not inserted\n");
    ok(Finds(Table, &Same) && Finds(Table, &Second) && Finds(Table, &Third), "Lost while the table grew\n");
    ok_dec(TryRemove(Table, &First), ERROR_INVALID_PARAMETER);

    ZeroMemory(&Walk, sizeof(Walk));
    ok_int(Enumerate(Table, Visit, &Walk), 2);
    ok_dec(Walk.Count, 3);
    ZeroMemory(&Walk, sizeof(Walk));
    Walk.StopAfter = 2;
    ok_int(Enumerate(Table, Visit, &Walk), FALSE);
    ok_dec(Walk.Count, 2);

    ok_dec(TryRemove(Table, &Same), ERROR_SUCCESS);
    ok_dec(TryRemove(Table, &Same), ERROR_INVALID_PARAMETER);
    ok(Reference(Table, Same.Handle) == NULL, "Found after its removal\n");

    ZeroMemory(&Walk, sizeof(Walk));
    Walk.Table = Table;
    Walk.Remove = TRUE;
    ok_int(Enumerate(Table, Visit, &Walk), 2);
    ok_dec(Walk.Count, 2);
    ok(!Reference(Table, Second.Handle) && !Reference(Table, Third.Handle), "Found after the removal of all\n");
    ok(First.References == 2 && Same.References == 1 && Second.References == 1 && Third.References == 1, "A reference is left\n");

    ok_dec(Destroy(Table), ERROR_SUCCESS);
}

static DWORD WINAPI
Change(PVOID Argument)
{
    HANDLE_CONTEXT Mine[OWNED];
    ULONG Round, Index;

    for (Round = 0; Round < ROUNDS; Round++)
    {
        for (Index = 0; Index < OWNED; Index++)
        {
            Mine[Index] = At(0x100 + DISTANCE * (1 + (ULONG_PTR)Argument * OWNED + Index));
            if (Insert(SharedTable, &Mine[Index]) != &Mine[Index] || !Finds(SharedTable, &Mine[Index]) || !Finds(SharedTable, &Fixed))
                InterlockedIncrement(&Mistakes);
        }

        for (Index = 0; Index < OWNED; Index++)
        {
            if (Remove(SharedTable, &Mine[Index]) != ERROR_SUCCESS || Reference(SharedTable, Mine[Index].Handle) || Mine[Index].References != 1)
                InterlockedIncrement(&Mistakes);
        }
    }

    InterlockedDecrement(&Changing);
    return 0;
}

static BOOL WINAPI
CountFixed(PVOID Argument, HANDLE_CONTEXT *Context)
{
    if (Context == &Fixed)
        ++*(ULONG *)Argument;

    return TRUE;
}

static void
TestThreads(void)
{
    HANDLE Threads[THREADS];
    ULONG Index, Count, Miscounted = 0;

    ok_dec(Create(&SharedTable), ERROR_SUCCESS);
    ok(Insert(SharedTable, &Fixed) == &Fixed, "Not inserted\n");

    Changing = THREADS;
    for (Index = 0; Index < THREADS; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, Change, (PVOID)(ULONG_PTR)Index, 0, NULL);
        ok(Threads[Index] != NULL, "No thread, error %lu\n", GetLastError());
        if (!Threads[Index])
            return;
    }

    do
    {
        Count = 0;
        Enumerate(SharedTable, CountFixed, &Count);
        Miscounted += Count != 1;
        Sleep(1);
    } while (Changing);

    ok_dec(WaitForMultipleObjects(THREADS, Threads, TRUE, 60000), WAIT_OBJECT_0);
    for (Index = 0; Index < THREADS; Index++)
        CloseHandle(Threads[Index]);

    ok(!Mistakes, "%ld wrong results\n", Mistakes);
    ok(!Miscounted, "%lu wrong enumerations\n", Miscounted);
    ok_long(Fixed.References, 1);
    ok_dec(Remove(SharedTable, &Fixed), ERROR_SUCCESS);
    ok_dec(Destroy(SharedTable), ERROR_SUCCESS);
}

START_TEST(HandleContexts)
{
    HMODULE Library = LoadLibraryW(L"ws2_32.dll");

    Create = (PVOID)GetProcAddress(Library, "WahCreateHandleContextTable");
    Destroy = (PVOID)GetProcAddress(Library, "WahDestroyHandleContextTable");
    Enumerate = (PVOID)GetProcAddress(Library, "WahEnumerateHandleContexts");
    Insert = (PVOID)GetProcAddress(Library, "WahInsertHandleContext");
    Reference = (PVOID)GetProcAddress(Library, "WahReferenceContextByHandle");
    Remove = (PVOID)GetProcAddress(Library, "WahRemoveHandleContext");
    ok(Create && Destroy && Enumerate && Insert && Reference && Remove, "A function is missing\n");
    if (!Create || !Destroy || !Enumerate || !Insert || !Reference || !Remove)
        return;

    TestResults();
    TestThreads();
}
