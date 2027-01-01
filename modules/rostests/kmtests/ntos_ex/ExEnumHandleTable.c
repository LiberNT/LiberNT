/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the callback of ExEnumHandleTable gets, and the format of a handle table entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#ifdef _WIN64

/* _HANDLE_TABLE_ENTRY of the public symbols */
typedef union _ENTRY_FORMAT
{
    struct
    {
        volatile LONG64 LowValue;
        LONG64 HighValue;
    };
    struct
    {
        ULONG64 Unlocked : 1;
        ULONG64 RefCnt : 16;
        ULONG64 Attributes : 3;
        ULONG64 ObjectPointerBits : 44;
        ULONG GrantedAccessBits : 25;
        ULONG NoRightsUpgrade : 1;
        ULONG Spare1 : 6;
        ULONG Spare2;
    };
} ENTRY_FORMAT, *PENTRY_FORMAT;
C_ASSERT(sizeof(ENTRY_FORMAT) == 16);

typedef BOOLEAN (NTAPI *PENUM_CALLBACK)(PHANDLE_TABLE Table, PENTRY_FORMAT Entry, HANDLE Handle, PVOID Context);
typedef BOOLEAN (NTAPI *PENUM_HANDLES)(PHANDLE_TABLE Table, PENUM_CALLBACK Callback, PVOID Context, PHANDLE Handle);

VOID FASTCALL ExfUnblockPushLock(_Inout_ PEX_PUSH_LOCK PushLock, _Inout_opt_ PVOID WaitBlock);

#define EVENTS 3
#define HANDLE_PROTECTED 1

typedef struct _WALK
{
    PHANDLE_TABLE Table;
    HANDLE Stop;
    HANDLE Last;
    HANDLE Events[EVENTS];
    ENTRY_FORMAT Copies[EVENTS];
    ULONG Calls;
    ULONG Matches;
    BOOLEAN Wrong;
    BOOLEAN ApcsDisabled;
    KIRQL Irql;
} WALK, *PWALK;

static WALK Walk;

static
VOID
UnlockEntry(PHANDLE_TABLE Table, PENTRY_FORMAT Entry)
{
    InterlockedExchangeAdd64(&Entry->LowValue, 1);
    if (Table->HandleContentionEvent.Ptr != NULL)
        ExfUnblockPushLock(&Table->HandleContentionEvent, NULL);
}

static
BOOLEAN
NTAPI
EnumCallback(PHANDLE_TABLE Table, PENTRY_FORMAT Entry, HANDLE Handle, PVOID Context)
{
    BOOLEAN Stop;
    ULONG Index;

    ++Walk.Calls;
    if (Table != Walk.Table || Context != &Walk)
    {
        ok(Table == Walk.Table, "Table %p, expected %p\n", Table, Walk.Table);
        ok(Context == &Walk, "Context %p, expected %p\n", Context, &Walk);
        Walk.Wrong = TRUE;
        return TRUE;
    }

    if (Entry->Unlocked || Entry->ObjectPointerBits == 0)
        ok(FALSE, "Handle %p: entry %llx is not locked or empty\n", Handle, Entry->LowValue);
    ok((ULONG_PTR)Handle > (ULONG_PTR)Walk.Last && ((ULONG_PTR)Handle & 3) == 0, "Handle %p after %p\n", Handle, Walk.Last);
    Walk.Last = Handle;

    for (Index = 0; Index < EVENTS; ++Index)
    {
        if (Handle == Walk.Events[Index])
        {
            Walk.Copies[Index] = *Entry;
            ++Walk.Matches;
        }
    }

    Walk.ApcsDisabled &= KeAreApcsDisabled();
    Walk.Irql = max(Walk.Irql, KeGetCurrentIrql());
    Stop = (Handle == Walk.Stop);
    UnlockEntry(Table, Entry);
    return Stop;
}

typedef struct _WALK_REQUEST
{
    PENUM_HANDLES Enumerate;
    PHANDLE Handle;
    BOOLEAN Result;
} WALK_REQUEST, *PWALK_REQUEST;

static KSTART_ROUTINE WalkThread;

static
VOID
NTAPI
WalkThread(PVOID Context)
{
    PWALK_REQUEST Request = Context;

    ok_bool_false(KeAreApcsDisabled(), "APCs disabled before the walk");
    Request->Result = Request->Enumerate(Walk.Table, EnumCallback, &Walk, Request->Handle);
    ok_bool_false(KeAreApcsDisabled(), "APCs disabled after the walk");
}

/* The thread of the test runs inside a synchronous request with APCs disabled, so the walk gets its own */
static
BOOLEAN
RunWalk(PENUM_HANDLES Enumerate, HANDLE Stop, PHANDLE Handle)
{
    WALK_REQUEST Request = { Enumerate, Handle, 2 };

    Walk.Stop = Stop;
    Walk.Last = NULL;
    Walk.Calls = Walk.Matches = 0;
    Walk.ApcsDisabled = TRUE;
    Walk.Irql = PASSIVE_LEVEL;
    KmtFinishThread(KmtStartThread(WalkThread, &Request), NULL);
    return Request.Result;
}

START_TEST(ExEnumHandleTable)
{
    static const ACCESS_MASK Access[EVENTS] = { EVENT_ALL_ACCESS, SYNCHRONIZE, EVENT_MODIFY_STATE | SYNCHRONIZE };
    static const ULONG Attributes[EVENTS] = { 0, OBJ_INHERIT, OBJ_INHERIT | HANDLE_PROTECTED };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ExEnumHandleTable");
    PENUM_HANDLES Enumerate = (PENUM_HANDLES)MmGetSystemRoutineAddress(&Name);
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Flags;
    OBJECT_HANDLE_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG Index, Created = 0;
    HANDLE Found;
    PVOID Object;
    NTSTATUS Status;

    ok(Enumerate != NULL, "No ExEnumHandleTable\n");
    if (Enumerate == NULL)
        return;

    RtlZeroMemory(&Walk, sizeof(Walk));
    Walk.Table = PsGetCurrentProcess()->ObjectTable;
    for (Index = 0; Index < EVENTS; ++Index, ++Created)
    {
        InitializeObjectAttributes(&ObjectAttributes, NULL, Attributes[Index] & OBJ_INHERIT, NULL, NULL);
        Status = ZwCreateEvent(&Walk.Events[Index], Access[Index], &ObjectAttributes, NotificationEvent, FALSE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        Flags.Inherit = (Attributes[Index] & OBJ_INHERIT) != 0;
        Flags.ProtectFromClose = (Attributes[Index] & HANDLE_PROTECTED) != 0;
        Status = ZwSetInformationObject(Walk.Events[Index], ObjectHandleFlagInformation, &Flags, sizeof(Flags));
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    if (Created == EVENTS)
    {
        Found = (HANDLE)(ULONG_PTR)0x1234;
        ok_bool_true(RunWalk(Enumerate, Walk.Events[1], &Found), "Stopped walk");
        if (!Walk.Wrong)
        {
            ok_eq_pointer(Found, Walk.Events[1]);
            ok_eq_pointer(Walk.Last, Walk.Events[1]);

            Found = (HANDLE)(ULONG_PTR)0x1234;
            ok_bool_false(RunWalk(Enumerate, NULL, &Found), "Full walk");
            ok_eq_pointer(Found, (HANDLE)(ULONG_PTR)0x1234);
            ok_eq_ulong(Walk.Matches, EVENTS);
            ok_bool_true(Walk.ApcsDisabled, "APCs disabled while an entry is locked");
            ok_eq_uint(Walk.Irql, PASSIVE_LEVEL);
            Index = Walk.Calls;
            ok_bool_false(RunWalk(Enumerate, NULL, NULL), "Full walk without a handle");
            ok_eq_ulong(Walk.Calls, Index);

            for (Index = 0; Index < EVENTS; ++Index)
            {
                PENTRY_FORMAT Copy = &Walk.Copies[Index];

                trace("%lu: %llx %llx, attributes %lx\n", Index, Copy->LowValue, Copy->HighValue, (ULONG)Copy->Attributes);
                Status = ObReferenceObjectByHandle(Walk.Events[Index], 0, *ExEventObjectType, KernelMode, &Object, &Information);
                ok_eq_hex(Status, STATUS_SUCCESS);
                if (!NT_SUCCESS(Status))
                    continue;
                ok_eq_pointer((PVOID)(((ULONG_PTR)Copy->ObjectPointerBits << 4) | 0xFFFF000000000000ULL), OBJECT_TO_OBJECT_HEADER(Object));
                ObDereferenceObject(Object);
                ok_eq_hex(Information.HandleAttributes, Attributes[Index]);
                ok_eq_hex(Information.GrantedAccess, Access[Index]);
                ok_eq_hex(Copy->GrantedAccessBits, Access[Index]);
                ok_eq_hex((ULONG)Copy->Attributes, Attributes[Index]);
                ok_eq_ulong(Copy->NoRightsUpgrade, 0);
                ok_eq_ulong(Copy->Spare1, 0);
                ok_eq_ulong(Copy->Spare2, 0);
            }
        }
    }

    /* An entry that stayed locked would stop these for good */
    for (Index = 0; Index < Created; ++Index)
    {
        Flags.Inherit = Flags.ProtectFromClose = FALSE;
        Status = ZwSetInformationObject(Walk.Events[Index], ObjectHandleFlagInformation, &Flags, sizeof(Flags));
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = ZwClose(Walk.Events[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
}

#else

START_TEST(ExEnumHandleTable)
{
    skip(FALSE, "The entry format is pinned for 64-bit systems\n");
}

#endif
