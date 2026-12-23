/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a driver finds the system service number and the service entry in the kernel's Zw routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#ifdef _M_AMD64

#define STUB_LINKAGE 15
#define STUB_NUMBER  21
#define STUB_ENTRY   26

typedef NTSTATUS (NTAPI *PQUERY_PROCESS)(HANDLE, ULONG, PVOID, ULONG, PULONG);

static
PUCHAR
FindRoutine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return (PUCHAR)MmGetSystemRoutineAddress(&String);
}

static
PUCHAR
RelativeTarget(
    _In_ PUCHAR Displacement)
{
    return Displacement + sizeof(LONG) + *(UNALIGNED LONG *)Displacement;
}

static
BOOLEAN
CheckStub(
    _In_ PCWSTR Name,
    _Inout_ PUCHAR *Linkage,
    _Inout_ PUCHAR *Entry,
    _Out_ PULONG Number)
{
    PUCHAR Stub = FindRoutine(Name);
    BOOLEAN Layout;

    *Number = 0;
    ok(Stub != NULL, "%ls is not exported\n", Name);
    if (Stub == NULL)
        return FALSE;

    ok(((ULONG_PTR)Stub & 31) == 0, "%ls is at %p\n", Name, Stub);
    Layout = Stub[12] == 0x48 && Stub[13] == 0x8D && Stub[14] == 0x05 && Stub[20] == 0xB8 && Stub[25] == 0xE9 && Stub[30] == 0xC3;
    ok(Layout, "%ls: %02x %02x %02x, %02x, %02x, %02x\n",
       Name, Stub[12], Stub[13], Stub[14], Stub[20], Stub[25], Stub[30]);
    if (!Layout)
        return FALSE;

    if (*Linkage == NULL)
    {
        *Linkage = RelativeTarget(Stub + STUB_LINKAGE);
        *Entry = RelativeTarget(Stub + STUB_ENTRY);
    }
    ok(RelativeTarget(Stub + STUB_LINKAGE) == *Linkage, "%ls: linkage %p, expected %p\n", Name, RelativeTarget(Stub + STUB_LINKAGE), *Linkage);
    ok(RelativeTarget(Stub + STUB_ENTRY) == *Entry, "%ls: entry %p, expected %p\n", Name, RelativeTarget(Stub + STUB_ENTRY), *Entry);
    *Number = *(UNALIGNED ULONG *)(Stub + STUB_NUMBER);
    return TRUE;
}

/* Enters a service with the frame the Zw routines build */
static
PVOID
BuildCall(
    _In_ PUCHAR Linkage,
    _In_ PUCHAR Entry,
    _In_ ULONG Number)
{
    static const UCHAR Head[] = { 0x48, 0x8B, 0xC4, 0xFA, 0x48, 0x83, 0xEC, 0x10, 0x50, 0x9C, 0x6A, 0x10, 0x48, 0xB8 };
    PUCHAR Code, Next;

    Code = ExAllocatePoolWithTag(NonPagedPoolExecute, 64, 'tSwZ');
    if (Code == NULL)
        return NULL;
    RtlCopyMemory(Code, Head, sizeof(Head));
    Next = Code + sizeof(Head);
    *(UNALIGNED PVOID *)Next = Linkage;
    Next += sizeof(PVOID);
    *Next++ = 0x50;
    *Next++ = 0xB8;
    *(UNALIGNED ULONG *)Next = Number;
    Next += sizeof(ULONG);
    *Next++ = 0x49;
    *Next++ = 0xBB;
    *(UNALIGNED PVOID *)Next = Entry;
    Next += sizeof(PVOID);
    *Next++ = 0x41;
    *Next++ = 0xFF;
    *Next++ = 0xE3;
    return Code;
}

static
VOID
TestCall(
    _In_ PUCHAR Linkage,
    _In_ PUCHAR Entry,
    _In_ ULONG Number)
{
    PROCESS_BASIC_INFORMATION Information;
    KPROCESSOR_MODE Mode = ExGetPreviousMode();
    PQUERY_PROCESS Query;
    ULONG Length = 0;
    NTSTATUS Status;

    ok(*Linkage == 0xC3, "The linkage starts with %02x\n", *Linkage);
    Query = (PQUERY_PROCESS)BuildCall(Linkage, Entry, Number);
    ok(Query != NULL, "Out of memory\n");
    if (Query == NULL)
        return;

    RtlZeroMemory(&Information, sizeof(Information));
    Status = Query(ZwCurrentProcess(), ProcessBasicInformation, &Information, sizeof(Information), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Length, (ULONG)sizeof(Information));
    ok_eq_ulongptr(Information.UniqueProcessId, (ULONG_PTR)PsGetCurrentProcessId());
    ok_eq_int(ExGetPreviousMode(), Mode);
    ok(__readeflags() & 0x200, "Interrupts are disabled\n");

    Length = 0;
    Status = Query(ZwCurrentProcess(), ProcessBasicInformation, &Information, 1, &Length);
    ok_eq_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ExFreePoolWithTag((PVOID)Query, 'tSwZ');

    Query = (PQUERY_PROCESS)BuildCall(Linkage, Entry, 0xFFF);
    ok(Query != NULL, "Out of memory\n");
    if (Query == NULL)
        return;
    Status = Query(NULL, 0, NULL, 0, NULL);
    ok_eq_hex(Status, STATUS_INVALID_SYSTEM_SERVICE);
    ok_eq_int(ExGetPreviousMode(), Mode);
    ok(__readeflags() & 0x200, "Interrupts are disabled\n");
    ExFreePoolWithTag((PVOID)Query, 'tSwZ');
}

#endif

START_TEST(ZwStubLayout)
{
#ifdef _M_AMD64
    static const PCWSTR Names[] = { L"ZwClose", L"ZwCreateFile", L"ZwOpenKey", L"ZwQueryValueKey", L"ZwTerminateProcess" };
    PUCHAR Linkage = NULL, Entry = NULL;
    ULONG Numbers[RTL_NUMBER_OF(Names)], Number, i, j;
    BOOLEAN Found;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        if (!CheckStub(Names[i], &Linkage, &Entry, &Numbers[i]))
            continue;
        for (j = 0; j < i; j++)
            ok(Numbers[j] != Numbers[i], "%ls and %ls have the number %lu\n", Names[j], Names[i], Numbers[i]);
    }

    Found = CheckStub(L"ZwQueryInformationProcess", &Linkage, &Entry, &Number);
    if (!skip(Found, "The service entry was not found\n"))
        TestCall(Linkage, Entry, Number);
#else
    skip(FALSE, "The layout is specific to amd64\n");
#endif
}
