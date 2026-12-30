/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System service tables behind the amd64 system call entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#ifdef _M_AMD64

#define SYSTEM_CALL_TARGET_MSR 0xC0000082
#define ENTRY_SIZE 0x400
#define SERVICE_NUMBER_OFFSET 20
#define RELATIVE_TARGET(Code, Length) ((PVOID)((Code) + (Length) + *(LONG UNALIGNED *)((Code) + (Length) - sizeof(LONG))))

typedef struct _SERVICE_TABLE
{
    PLONG Base;
    PULONG Count;
    ULONG Limit;
    PUCHAR Arguments;
} SERVICE_TABLE, *PSERVICE_TABLE;

static const struct
{
    PCWSTR Name;
    LONG StackArguments;
} Services[] =
{
    { L"Close", 0 },
    { L"OpenProcess", 0 },
    { L"QueryInformationProcess", 1 },
    { L"AllocateVirtualMemory", 2 },
    { L"ReadFile", 5 },
    { L"DeviceIoControlFile", 6 },
    { L"CreateFile", 7 },
};

NTSYSAPI PVOID NTAPI RtlPcToFileHeader(_In_ PVOID PcValue, _Out_ PVOID *BaseOfImage);

static
PUCHAR
FindRoutine(PCWSTR Prefix, PCWSTR Name)
{
    WCHAR Buffer[64];
    UNICODE_STRING String;

    RtlInitEmptyUnicodeString(&String, Buffer, sizeof(Buffer));
    RtlAppendUnicodeToString(&String, Prefix);
    RtlAppendUnicodeToString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
CheckTable(PSERVICE_TABLE Table)
{
    PVOID Kernel, Image;
    ULONG I, Outside = 0;

    RtlPcToFileHeader((PVOID)(ULONG_PTR)__readmsr(SYSTEM_CALL_TARGET_MSR), &Kernel);
    ok(Table->Limit > 0x100 && Table->Limit < 0x1000, "Limit = %lx\n", Table->Limit);
    if (Table->Limit >= 0x1000)
        return;

    for (I = 0; I < Table->Limit; ++I)
    {
        RtlPcToFileHeader((PUCHAR)Table->Base + (Table->Base[I] >> 4), &Image);
        Outside += Image == NULL || Image != Kernel;
    }
    ok(Outside == 0, "%lu of %lu services outside the kernel\n", Outside, Table->Limit);

    for (I = 0; I < RTL_NUMBER_OF(Services); ++I)
    {
        PUCHAR Stub = FindRoutine(L"Zw", Services[I].Name);
        PUCHAR Routine = FindRoutine(L"Nt", Services[I].Name);
        ULONG Number;

        ok(Stub != NULL && Routine != NULL, "No %ls\n", Services[I].Name);
        if (Stub == NULL || Routine == NULL)
            continue;
        ok_eq_hex(Stub[SERVICE_NUMBER_OFFSET], 0xB8);
        Number = *(ULONG UNALIGNED *)&Stub[SERVICE_NUMBER_OFFSET + 1];
        ok(Number < Table->Limit, "%ls is service %lx\n", Services[I].Name, Number);
        if (Number >= Table->Limit)
            continue;
        ok((PUCHAR)Table->Base + (Table->Base[Number] >> 4) == Routine, "%ls: wrong routine\n", Services[I].Name);
        ok_eq_long(Table->Base[Number] & 0xF, Services[I].StackArguments);
    }
}

#endif

START_TEST(KeServiceTable)
{
#ifdef _M_AMD64
    PUCHAR Entry = (PUCHAR)(ULONG_PTR)__readmsr(SYSTEM_CALL_TARGET_MSR);
    PSERVICE_TABLE Table, Shadow;
    ULONG I;

    for (I = 0; I < ENTRY_SIZE; ++I)
    {
        if (RtlEqualMemory(&Entry[I], "\x4C\x8D\x15", 3) && RtlEqualMemory(&Entry[I + 7], "\x4C\x8D\x1D", 3))
            break;
    }
    ok(I < ENTRY_SIZE, "The system call entry does not name its tables\n");
    if (skip(I < ENTRY_SIZE, "No service tables\n"))
        return;

    Table = RELATIVE_TARGET(&Entry[I], 7);
    Shadow = RELATIVE_TARGET(&Entry[I + 7], 7);
    ok(MmIsAddressValid(Table) && MmIsAddressValid(Shadow), "Tables at %p and %p\n", Table, Shadow);
    ok_eq_pointer(Shadow[0].Base, Table[0].Base);
    ok_eq_ulong(Shadow[0].Limit, Table[0].Limit);
    ok_eq_pointer(Table[1].Base, NULL);
    ok_eq_ulong(Table[1].Limit, 0UL);
    ok(Shadow[1].Base != NULL && Shadow[1].Limit != 0, "No window manager services\n");
    ok(MmIsAddressValid(Table[0].Base), "Services at %p\n", Table[0].Base);
    CheckTable(Table);
#else
    skip(FALSE, "amd64 only\n");
#endif
}
