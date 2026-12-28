/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for NtGetNlsSectionPtr and the order of the Zw system service stubs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PFN_NT_GET_NLS_SECTION_PTR)(ULONG, ULONG, PVOID, PVOID *, PSIZE_T);

typedef struct _ZW_EXPORT
{
    ULONG Rva;
    PCSTR Name;
} ZW_EXPORT, *PZW_EXPORT;

static PFN_NT_GET_NLS_SECTION_PTR pNtGetNlsSectionPtr;

static BOOLEAN
GetServiceNumber(
    _In_ const UCHAR *Code,
    _Out_ PULONG Number)
{
    ULONG Instruction;

    if (Code[0] == 0x4C && Code[1] == 0x8B && Code[2] == 0xD1 && Code[3] == 0xB8)
    {
        *Number = *(const ULONG UNALIGNED *)(Code + 4);
        return TRUE;
    }
    if (Code[0] == 0xB8)
    {
        *Number = *(const ULONG UNALIGNED *)(Code + 1);
        return TRUE;
    }
    Instruction = *(const ULONG UNALIGNED *)Code;
    if ((Instruction & 0xFFE0001F) == 0xD4000001)
    {
        *Number = (Instruction >> 5) & 0xFFFF;
        return TRUE;
    }
    return FALSE;
}

static int __cdecl
CompareExports(
    _In_ const void *Left,
    _In_ const void *Right)
{
    const ZW_EXPORT *A = Left;
    const ZW_EXPORT *B = Right;

    if (A->Rva < B->Rva)
        return -1;
    return A->Rva > B->Rva;
}

static void
TestZwStubOrder(void)
{
    PUCHAR Base = (PUCHAR)GetModuleHandleW(L"ntdll.dll");
    PIMAGE_NT_HEADERS NtHeaders;
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Functions, Names;
    PUSHORT Ordinals;
    PZW_EXPORT Table;
    ULONG Count = 0, Stubs = 0, Others = 0, Mismatches = 0;
    ULONG i, Number;
    BOOLEAN FoundNls = FALSE;

    NtHeaders = RtlImageNtHeader(Base);
    ok(NtHeaders != NULL, "ntdll has no NT headers\n");
    if (!NtHeaders)
        return;

    Exports = (PIMAGE_EXPORT_DIRECTORY)(Base + NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    Functions = (PULONG)(Base + Exports->AddressOfFunctions);
    Names = (PULONG)(Base + Exports->AddressOfNames);
    Ordinals = (PUSHORT)(Base + Exports->AddressOfNameOrdinals);

    Table = HeapAlloc(GetProcessHeap(), 0, Exports->NumberOfNames * sizeof(*Table));
    ok(Table != NULL, "Out of memory\n");
    if (!Table)
        return;

    for (i = 0; i < Exports->NumberOfNames; i++)
    {
        PCSTR Name = (PCSTR)(Base + Names[i]);

        if (Name[0] != 'Z' || Name[1] != 'w')
            continue;
        Table[Count].Rva = Functions[Ordinals[i]];
        Table[Count].Name = Name;
        Count++;
    }
    qsort(Table, Count, sizeof(*Table), CompareExports);

    for (i = 0; i < Count; i++)
    {
        if (!GetServiceNumber(Base + Table[i].Rva, &Number))
        {
            trace("%s is not a system service stub\n", Table[i].Name);
            Others++;
            continue;
        }
        if (!strcmp(Table[i].Name, "ZwGetNlsSectionPtr"))
            FoundNls = TRUE;
        if (Number != i)
            Mismatches++;
        ok(Number == i, "%s at rank %lu calls service 0x%lx\n", Table[i].Name, i, Number);
        Stubs++;
    }

    ok(Stubs != 0, "No Zw stub found\n");
    ok(Mismatches == 0, "%lu Zw stubs are out of service order\n", Mismatches);
    ok(FoundNls, "ZwGetNlsSectionPtr is not a system service stub\n");
    trace("%lu Zw exports, %lu stubs, %lu other\n", Count, Stubs, Others);
    HeapFree(GetProcessHeap(), 0, Table);
}

static void
CheckView(
    _In_ PCSTR Context,
    _In_ PVOID Base,
    _In_ SIZE_T Size)
{
    MEMORY_BASIC_INFORMATION Info;

    ok(Base != NULL, "%s: no view\n", Context);
    ok(Size != 0, "%s: empty view\n", Context);
    if (!Base)
        return;

    ok(VirtualQuery(Base, &Info, sizeof(Info)) == sizeof(Info), "%s: VirtualQuery failed\n", Context);
    ok(Info.AllocationBase == Base, "%s: AllocationBase %p, view %p\n", Context, Info.AllocationBase, Base);
    ok(Info.Type == MEM_MAPPED, "%s: Type 0x%lx\n", Context, Info.Type);
    ok(Info.Protect == PAGE_READONLY, "%s: Protect 0x%lx\n", Context, Info.Protect);
    ok(Info.AllocationProtect == PAGE_READONLY, "%s: AllocationProtect 0x%lx\n", Context, Info.AllocationProtect);
}

static void
TestSections(void)
{
    NTSTATUS Status;
    PVOID Base, Second;
    SIZE_T Size, SecondSize;

    Base = NULL;
    Size = 0;
    Status = pNtGetNlsSectionPtr(11, 1252, NULL, &Base, &Size);
    ok(Status == STATUS_SUCCESS, "Code page 1252: Status 0x%08lx\n", Status);
    CheckView("Code page 1252", Base, Size);
    if (NT_SUCCESS(Status))
    {
        ok(((PUSHORT)Base)[1] == 1252, "Code page 1252: header names %u\n", ((PUSHORT)Base)[1]);

        Second = NULL;
        SecondSize = 0;
        Status = pNtGetNlsSectionPtr(11, 1252, NULL, &Second, &SecondSize);
        ok(Status == STATUS_SUCCESS, "Code page 1252 again: Status 0x%08lx\n", Status);
        ok(Second != NULL && Second != Base, "Code page 1252 again: view %p, first %p\n", Second, Base);
        ok(SecondSize == Size, "Code page 1252 again: size %lu, first %lu\n", (ULONG)SecondSize, (ULONG)Size);
        if (Second)
            NtUnmapViewOfSection(NtCurrentProcess(), Second);
        NtUnmapViewOfSection(NtCurrentProcess(), Base);
    }

    Base = NULL;
    Status = pNtGetNlsSectionPtr(11, 437, NULL, &Base, NULL);
    ok(Status == STATUS_SUCCESS, "Code page 437 without size: Status 0x%08lx\n", Status);
    ok(Base != NULL, "Code page 437 without size: no view\n");
    if (Base)
        NtUnmapViewOfSection(NtCurrentProcess(), Base);

    Base = NULL;
    Size = 0;
    Status = pNtGetNlsSectionPtr(12, 1, NULL, &Base, &Size);
    ok(Status == STATUS_SUCCESS, "Normalization C: Status 0x%08lx\n", Status);
    CheckView("Normalization C", Base, Size);
    if (Base)
        NtUnmapViewOfSection(NtCurrentProcess(), Base);

    Base = NULL;
    Size = 0;
    Status = pNtGetNlsSectionPtr(12, 13, NULL, &Base, &Size);
    ok(Status == STATUS_SUCCESS, "Normalization IDNA: Status 0x%08lx\n", Status);
    CheckView("Normalization IDNA", Base, Size);
    if (Base)
        NtUnmapViewOfSection(NtCurrentProcess(), Base);

    Base = NULL;
    Size = 0;
    Status = pNtGetNlsSectionPtr(14, 0, NULL, &Base, &Size);
    ok(Status == STATUS_SUCCESS, "Casing: Status 0x%08lx\n", Status);
    CheckView("Casing", Base, Size);
    if (Base)
        NtUnmapViewOfSection(NtCurrentProcess(), Base);

    Base = (PVOID)0x1234;
    Size = 0x5678;
    Status = pNtGetNlsSectionPtr(12, 3, NULL, &Base, &Size);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Normalization 3: Status 0x%08lx\n", Status);
    ok(Base == (PVOID)0x1234, "Normalization 3: view %p\n", Base);
    ok(Size == 0x5678, "Normalization 3: size %lu\n", (ULONG)Size);

    Base = (PVOID)0x1234;
    Status = pNtGetNlsSectionPtr(11, 1, NULL, &Base, &Size);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Code page 1: Status 0x%08lx\n", Status);
    ok(Base == (PVOID)0x1234, "Code page 1: view %p\n", Base);
}

static void
TestParameters(void)
{
    static const ULONG Rejected[] = { 0, 9, 10, 13, 15, 0xFFFFFFFF };
    NTSTATUS Status;
    PVOID Base;
    SIZE_T Size;
    PVOID Context;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Rejected); i++)
    {
        Base = (PVOID)0x1234;
        Status = pNtGetNlsSectionPtr(Rejected[i], 0, NULL, &Base, &Size);
        ok(Status == STATUS_INVALID_PARAMETER_1, "Type %lu: Status 0x%08lx\n", Rejected[i], Status);
        ok(Base == (PVOID)0x1234, "Type %lu: view %p\n", Rejected[i], Base);
    }

    Status = pNtGetNlsSectionPtr(11, 1252, NULL, NULL, &Size);
    ok(Status == STATUS_INVALID_PARAMETER, "No view pointer: Status 0x%08lx\n", Status);

    Status = pNtGetNlsSectionPtr(99, 0, NULL, NULL, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "No view pointer, bad type: Status 0x%08lx\n", Status);

    Context = NULL;
    Base = (PVOID)0x1234;
    Status = pNtGetNlsSectionPtr(11, 1252, &Context, &Base, &Size);
    ok(Status == STATUS_INVALID_PARAMETER_3, "Section pointer from user mode: Status 0x%08lx\n", Status);
    ok(Base == (PVOID)0x1234, "Section pointer from user mode: view %p\n", Base);
    ok(Context == NULL, "Section pointer from user mode: section %p\n", Context);

    Status = pNtGetNlsSectionPtr(11, 1252, NULL, (PVOID *)(ULONG_PTR)0x10, &Size);
    ok(Status == STATUS_ACCESS_VIOLATION, "Bad view pointer: Status 0x%08lx\n", Status);

    Base = NULL;
    Status = pNtGetNlsSectionPtr(11, 1252, NULL, &Base, (PSIZE_T)(ULONG_PTR)0x10);
    ok(Status == STATUS_ACCESS_VIOLATION, "Bad size pointer: Status 0x%08lx\n", Status);
    ok(Base == NULL, "Bad size pointer: view %p\n", Base);
}

START_TEST(NtGetNlsSectionPtr)
{
    pNtGetNlsSectionPtr = (PFN_NT_GET_NLS_SECTION_PTR)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNlsSectionPtr");
    ok(pNtGetNlsSectionPtr != NULL, "NtGetNlsSectionPtr is missing\n");

    TestZwStubOrder();
    if (!pNtGetNlsSectionPtr)
        return;
    TestParameters();
    TestSections();
}
