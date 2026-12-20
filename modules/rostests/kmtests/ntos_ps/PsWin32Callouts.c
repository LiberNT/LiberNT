/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A second registration of the window manager's callouts leaves the first in place
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

typedef BOOLEAN (NTAPI *PFN_ESTABLISH_WIN32_CALLOUTS)(_In_ PVOID CalloutDispatch, _In_opt_ PVOID Context);
typedef NTSTATUS (NTAPI *PFN_NT_ADD_ATOM)(_In_ PWSTR AtomName, _In_ ULONG Length, _Out_ PUSHORT Atom);
typedef NTSTATUS (NTAPI *PFN_NT_DELETE_ATOM)(_In_ USHORT Atom);

static volatile LONG DispatchCount;

static
NTSTATUS
NTAPI
TestCalloutDispatch(
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Operation,
    _In_opt_ PVOID Parameters)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Operation);
    UNREFERENCED_PARAMETER(Parameters);
    InterlockedIncrement(&DispatchCount);
    return STATUS_SUCCESS;
}

static
PVOID
FindRoutine(
    _In_ PCWSTR RoutineName)
{
    UNICODE_STRING Name;
    PVOID Routine;

    RtlInitUnicodeString(&Name, RoutineName);
    Routine = MmGetSystemRoutineAddress(&Name);
    ok(Routine != NULL, "%ls is not exported\n", RoutineName);
    return Routine;
}

/* A global atom is kept by the window manager of the caller's session, which the kernel asks through its callout */
static
VOID
AddAndDeleteGlobalAtom(
    _In_ PFN_NT_ADD_ATOM AddAtom,
    _In_ PFN_NT_DELETE_ATOM DeleteAtom)
{
    static const WCHAR AtomName[] = L"LiberNTWin32CalloutsTest";
    PVOID Buffer = NULL;
    SIZE_T Size = PAGE_SIZE;
    PUSHORT Atom;
    NTSTATUS Status;

    Status = ZwAllocateVirtualMemory(ZwCurrentProcess(), &Buffer, 0, &Size, MEM_COMMIT, PAGE_READWRITE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    RtlCopyMemory(Buffer, AtomName, sizeof(AtomName));
    Atom = (PUSHORT)((PUCHAR)Buffer + sizeof(AtomName));
    *Atom = 0;

    Status = AddAtom((PWSTR)Buffer, sizeof(AtomName) - sizeof(WCHAR), Atom);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(*Atom != 0, "no atom was returned\n");
    if (NT_SUCCESS(Status))
    {
        Status = DeleteAtom(*Atom);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }

    Size = 0;
    Status = ZwFreeVirtualMemory(ZwCurrentProcess(), &Buffer, &Size, MEM_RELEASE);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

START_TEST(PsWin32Callouts)
{
    PFN_ESTABLISH_WIN32_CALLOUTS Establish;
    PFN_NT_ADD_ATOM AddAtom;
    PFN_NT_DELETE_ATOM DeleteAtom;
    BOOLEAN Established;

    Establish = (PFN_ESTABLISH_WIN32_CALLOUTS)FindRoutine(L"PsEstablishWin32Callouts");
    AddAtom = (PFN_NT_ADD_ATOM)FindRoutine(L"NtAddAtom");
    DeleteAtom = (PFN_NT_DELETE_ATOM)FindRoutine(L"NtDeleteAtom");
    if (Establish == NULL || AddAtom == NULL || DeleteAtom == NULL)
        return;

    Established = Establish((PVOID)TestCalloutDispatch, (PVOID)&DispatchCount);
    ok(Established == TRUE, "a second registration returned %u\n", Established);

    AddAndDeleteGlobalAtom(AddAtom, DeleteAtom);
    ok_eq_long(DispatchCount, 0L);
}
