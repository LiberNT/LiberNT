/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The USER handle table hands out, frees and sweeps every entry the low word of a handle can address
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 */
#include "subsystems/win/win32k/user/ntuser/object.c"
#include <hostrt.h>

#define HANDLE_COUNT 32744   /* low words 0x0020 to 0xffee, in steps of 2 */
#define LAST_LOW_WORD 0xffee
#define GUARD_SIZE 64

static SERVERINFO ServerInfo;
static PROCESSINFO Owner, Other;
static PROCMARKHEAD Objects[HANDLE_COUNT + 1];
static HANDLE Handles[HANDLE_COUNT];
static PUCHAR TableGuard;
static ULONG Destroyed, Freed, LastError;

PSERVERINFO gpsi = &ServerInfo;
PPROCESSINFO gppiList;
HANDLE GlobalUserHeap;

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    PUCHAR Block;
    PUSER_HANDLE_ENTRY Entries;
    ULONG EntryCount;
    ULONG Index;

    UNREFERENCED_PARAMETER(Heap);
    UNREFERENCED_PARAMETER(Flags);

    Block = malloc(Size + GUARD_SIZE);
    if (!Block)
        return NULL;
    memset(Block, 0xA5, Size + GUARD_SIZE);
    if (Size <= 4096)
        return Block;

    TableGuard = Block + Size;
    Entries = (PUSER_HANDLE_ENTRY)Block;
    EntryCount = (ULONG)(Size / sizeof(USER_HANDLE_ENTRY));
    for (Index = 0; Index < EntryCount; Index++)
    {
        Entries[Index].pi = &Owner;
        Entries[Index].type = TYPE_ACCELTABLE;
        Entries[Index].flags = 0;
    }
    return Block;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return NULL;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return NULL;
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    UNREFERENCED_PARAMETER(Heap);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Block);
    Freed++;
    return TRUE;
}

BOOL FASTCALL UserIsEnteredExclusive(VOID)
{
    return TRUE;
}

BOOL FASTCALL UserIsEnteredShared(VOID)
{
    return FALSE;
}

BOOLEAN FASTCALL UserDomainLockExclusive(USER_DOMAIN_LOCK_TYPE Type)
{
    UNREFERENCED_PARAMETER(Type);
    return TRUE;
}

VOID FASTCALL UserDomainUnlockExclusive(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Locked)
{
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Locked);
}

BOOLEAN FASTCALL UserDomainLockShared(USER_DOMAIN_LOCK_TYPE Type)
{
    UNREFERENCED_PARAMETER(Type);
    return TRUE;
}

VOID FASTCALL UserDomainUnlockShared(USER_DOMAIN_LOCK_TYPE Type, BOOLEAN Locked)
{
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Locked);
}

VOID FASTCALL SetLastNtError(NTSTATUS Status)
{
    LastError = Status;
}

/* The free routine of accelerator.c, which object.c calls when the last reference goes */
VOID UserFreeAccelTable(PVOID Object)
{
}

BOOLEAN UserDestroyAccelTable(PVOID Object)
{
    ULONG_PTR ObjectAddress = (ULONG_PTR)Object;
    ULONG_PTR ObjectsAddress = (ULONG_PTR)Objects;

    if (ObjectAddress < ObjectsAddress || ObjectAddress >= ObjectsAddress + sizeof(Objects))
        HostFail("the sweep reached an entry that was never used");
    Destroyed++;
    return UserDeleteObject(((PHEAD)Object)->h, TYPE_ACCELTABLE);
}

static HANDLE Create(ULONG Index, PPROCESSINFO Process)
{
    PPROCMARKHEAD Object = &Objects[Index];

    memset(Object, 0, sizeof(*Object));
    Object->ppi = NULL;
    ((PHEAD)Object)->h = UserAllocHandle(gHandleTable, Object, TYPE_ACCELTABLE, Process);
    return ((PHEAD)Object)->h;
}

static ULONG Low(HANDLE Handle)
{
    return LOWORD((ULONG_PTR)Handle);
}

static VOID CheckGuard(VOID)
{
    ULONG Index;
    ULONG Mismatches = 0;

    for (Index = 0; Index < GUARD_SIZE; Index++)
    {
        if (TableGuard[Index] != 0xA5)
            Mismatches++;
    }
    HOST_CHECK(Mismatches == 0);
}

static BOOLEAN TestFill(VOID)
{
    ULONG Index;
    ULONG Created = 0;
    ULONG Mismatches = 0;
    BOOL TableCreated = UserCreateHandleTable();

    HOST_CHECK(TableCreated == TRUE);
    for (Index = 0; TableCreated && Index < HANDLE_COUNT; Index++)
    {
        HANDLE Handle = Create(Index, (Index & 1) ? &Owner : &Other);
        if (!Handle)
            break;
        Handles[Index] = Handle;
        Created++;
    }
    HOST_CHECK_MSG(Created == HANDLE_COUNT, "created %lu handles", Created);
    if (Created < HANDLE_COUNT)
        return FALSE;

    for (Index = 0; Index < HANDLE_COUNT; Index++)
    {
        if (Low(Handles[Index]) != 0x20 + 2 * Index)
            Mismatches++;
        if (UserGetObjectNoErr(gHandleTable, Handles[Index], TYPE_ACCELTABLE) != &Objects[Index])
            Mismatches++;
    }
    HOST_CHECK_MSG(Mismatches == 0, "%lu handle/object mismatches", Mismatches);
    HOST_CHECK(Low(Handles[HANDLE_COUNT - 1]) == LAST_LOW_WORD);
    HOST_CHECK(gpsi->cHandleEntries == HANDLE_COUNT);
    CheckGuard();
    return TRUE;
}

static VOID TestFull(VOID)
{
    HOST_CHECK(Create(HANDLE_COUNT, &Other) == NULL);
    HOST_CHECK(UserGetObjectNoErr(gHandleTable, Handles[HANDLE_COUNT - 1], TYPE_ACCELTABLE) == &Objects[HANDLE_COUNT - 1]);
    CheckGuard();
}

static VOID TestReuseLast(VOID)
{
    HANDLE OldHandle = Handles[HANDLE_COUNT - 1];
    HANDLE NewHandle;

    HOST_CHECK(UserFreeHandle(gHandleTable, OldHandle) == TRUE);
    HOST_CHECK(UserGetObjectNoErr(gHandleTable, OldHandle, TYPE_ACCELTABLE) == NULL);
    NewHandle = Create(HANDLE_COUNT - 1, &Owner);
    Handles[HANDLE_COUNT - 1] = NewHandle;
    HOST_CHECK(NewHandle != NULL);
    HOST_CHECK(Low(NewHandle) == LAST_LOW_WORD);
    HOST_CHECK(NewHandle != OldHandle);
    HOST_CHECK(UserGetObjectNoErr(gHandleTable, NewHandle, TYPE_ACCELTABLE) == &Objects[HANDLE_COUNT - 1]);
    HOST_CHECK(UserGetObjectNoErr(gHandleTable, OldHandle, TYPE_ACCELTABLE) == NULL);
    HOST_CHECK(Create(HANDLE_COUNT, &Other) == NULL);
    CheckGuard();
}

static VOID TestSweep(VOID)
{
    ULONG Index;
    ULONG Mismatches = 0;

    Destroyed = 0;
    HOST_CHECK(UserDestroyObjectsForOwner(gHandleTable, &Owner) == TRUE);
    HOST_CHECK(Destroyed == HANDLE_COUNT / 2);
    for (Index = 0; Index < HANDLE_COUNT; Index++)
    {
        PVOID Object = UserGetObjectNoErr(gHandleTable, Handles[Index], TYPE_ACCELTABLE);
        if (Index & 1)
        {
            if (Object != NULL)
                Mismatches++;
        }
        else if (Object != &Objects[Index])
        {
            Mismatches++;
        }
    }
    HOST_CHECK_MSG(Mismatches == 0, "%lu sweep mismatches", Mismatches);
    HOST_CHECK(gpsi->cHandleEntries == HANDLE_COUNT / 2);
    CheckGuard();
}

static VOID TestUnusedEntries(VOID)
{
    ULONG Index;
    BOOL TableCreated = UserCreateHandleTable();

    HOST_CHECK(TableCreated == TRUE);
    if (!TableCreated)
        return;
    ServerInfo.cHandleEntries = 0;
    for (Index = 0; Index < 3; Index++)
        Handles[Index] = Create(Index, &Owner);
    Destroyed = 0;
    HOST_CHECK(UserDestroyObjectsForOwner(gHandleTable, &Owner) == TRUE);
    HOST_CHECK(Destroyed == 3);
    HOST_CHECK(gHandleTable->nb_handles == 3);
}

int main(void)
{
    if (!TestFill())
        return HOST_CHECK_DONE();
    TestFull();
    TestReuseLast();
    TestSweep();
    TestUnusedEntries();
    return HOST_CHECK_DONE();
}
