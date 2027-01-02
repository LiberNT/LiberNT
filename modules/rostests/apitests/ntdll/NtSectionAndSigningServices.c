/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     NtCreateSectionEx and the cached signing level services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct { ULONG64 Type; ULONG64 Value; } TEST_EXTENDED_PARAMETER;

typedef NTSTATUS (NTAPI *PCREATE_SECTION_EX)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PLARGE_INTEGER, ULONG, ULONG, HANDLE, TEST_EXTENDED_PARAMETER *, ULONG);
typedef NTSTATUS (NTAPI *PGET_LEVEL)(HANDLE, PULONG, PUCHAR, PUCHAR, PULONG, PULONG);
typedef NTSTATUS (NTAPI *PSET_LEVEL)(ULONG, UCHAR, PHANDLE, ULONG, HANDLE);

START_TEST(NtSectionAndSigningServices)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PCREATE_SECTION_EX pCreateSectionEx = (PCREATE_SECTION_EX)GetProcAddress(Ntdll, "NtCreateSectionEx");
    PGET_LEVEL pGetLevel = (PGET_LEVEL)GetProcAddress(Ntdll, "NtGetCachedSigningLevel");
    PSET_LEVEL pSetLevel = (PSET_LEVEL)GetProcAddress(Ntdll, "NtSetCachedSigningLevel");
    TEST_EXTENDED_PARAMETER Parameter;
    LARGE_INTEGER Size;
    WCHAR Path[MAX_PATH];
    HANDLE Section, File;
    NTSTATUS Status;

    if (pCreateSectionEx)
    {
        Size.QuadPart = 0x10000;

        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, NULL, 0);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status)) NtClose(Section);

        Section = (HANDLE)1;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, NULL, 1);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);

        Parameter.Type = 2;
        Parameter.Value = 0;
        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, &Parameter, 1);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status)) NtClose(Section);

        Parameter.Type = 0;
        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, &Parameter, 1);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
        if (NT_SUCCESS(Status)) NtClose(Section);

        Parameter.Type = 9;
        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, &Parameter, 1);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
        if (NT_SUCCESS(Status)) NtClose(Section);

        Parameter.Type = 2;
        Parameter.Value = 0x7F;
        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, &Parameter, 1);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
        if (NT_SUCCESS(Status)) NtClose(Section);

        Section = NULL;
        Status = pCreateSectionEx(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL, (TEST_EXTENDED_PARAMETER *)(ULONG_PTR)1, 1);
        ok_ntstatus(Status, STATUS_DATATYPE_MISALIGNMENT);
        if (NT_SUCCESS(Status)) NtClose(Section);
    }
    else
    {
        skip("NtCreateSectionEx missing\n");
    }

    if (!pGetLevel || !pSetLevel)
    {
        skip("cached signing level services missing\n");
        return;
    }

    /* TODO: a file that carries a cached level is not checked: only a code integrity module puts one there */
    GetTempPathW(MAX_PATH, Path);
    wcscat(Path, L"kmtsigning.tmp");
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no scratch file, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ULONG Flags = 0xA5A5A5A5, Written;
        UCHAR Level = 0xA5;

        WriteFile(File, "plain", 5, &Written, NULL);

        Status = pGetLevel(File, &Flags, &Level, NULL, NULL, NULL);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        ok(Flags == 0xA5A5A5A5, "flags 0x%lx\n", Flags);
        ok(Level == 0xA5, "level %u\n", Level);

        Status = pSetLevel(0, 12, &File, 0, File);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_4);
        Status = pSetLevel(2, 12, &File, 1, File);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_1);
        Status = pSetLevel(0, 0, &File, 1, File);
        ok_ntstatus(Status, STATUS_ACCESS_DENIED);
        Status = pSetLevel(0, 12, &File, 1, File);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_2);
        Status = pSetLevel(0, 4, &File, 1, NULL);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_2);

        Status = pSetLevel(0, 1, &File, 1, File);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_2);
        Status = pGetLevel(File, &Flags, &Level, NULL, NULL, NULL);
        ok_ntstatus(Status, STATUS_NOT_FOUND);
        ok(Flags == 0xA5A5A5A5 && Level == 0xA5, "failed writes changed the cache outputs\n");

        CloseHandle(File);
    }

    {
        ULONG Flags = 0xA5A5A5A5;
        UCHAR Level = 0xA5;
        HANDLE Bad = (HANDLE)(ULONG_PTR)0x7FFFFFF0;

        Status = pGetLevel(Bad, &Flags, &Level, NULL, NULL, NULL);
        ok_ntstatus(Status, STATUS_INVALID_HANDLE);
        ok(Flags == 0xA5A5A5A5, "flags 0x%lx\n", Flags);

        Status = pGetLevel(GetCurrentProcess(), &Flags, &Level, NULL, NULL, NULL);
        ok_ntstatus(Status, STATUS_OBJECT_TYPE_MISMATCH);

        Status = pSetLevel(0, 12, &Bad, 1, Bad);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_2);
    }
}
