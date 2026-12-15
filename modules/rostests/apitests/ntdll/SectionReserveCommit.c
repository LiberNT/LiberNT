/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the protection given when committing pages of a reserved section view
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define DENIED 0

static const ULONG CommitProt[] = { PAGE_READONLY, PAGE_READWRITE, PAGE_WRITECOPY, PAGE_EXECUTE_READ,
                                    PAGE_EXECUTE_READWRITE, PAGE_NOACCESS };

static
VOID
TestView(ULONG SectionProt, ACCESS_MASK Access, ULONG ViewProt, const ULONG *Expected)
{
    LARGE_INTEGER Size;
    HANDLE Section, Limited;
    PVOID Base = NULL, Commit;
    SIZE_T ViewSize = 0, CommitSize;
    MEMORY_BASIC_INFORMATION Info;
    NTSTATUS Status;
    ULONG k;

    Size.QuadPart = 8 * PAGE_SIZE;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &Size, SectionProt, SEC_RESERVE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = NtDuplicateObject(NtCurrentProcess(), Section, NtCurrentProcess(), &Limited, Access, 0, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(Section);
    if (!NT_SUCCESS(Status))
        return;
    Status = NtMapViewOfSection(Limited, NtCurrentProcess(), &Base, 0, 0, NULL, &ViewSize, ViewUnmap, 0, ViewProt);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Limited);
        return;
    }

    for (k = 0; k < ARRAYSIZE(CommitProt); k++)
    {
        Commit = (PUCHAR)Base + k * PAGE_SIZE;
        CommitSize = PAGE_SIZE;
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Commit, 0, &CommitSize, MEM_COMMIT, CommitProt[k]);
        ok(VirtualQuery((PUCHAR)Base + k * PAGE_SIZE, &Info, sizeof(Info)) == sizeof(Info),
           "VirtualQuery failed with %lu\n", GetLastError());
        if (Expected[k] == DENIED)
        {
            ok(Status == STATUS_SECTION_PROTECTION,
               "Section 0x%lx, access 0x%lx, view 0x%lx: committing 0x%lx returned 0x%08lx\n",
               SectionProt, Access, ViewProt, CommitProt[k], Status);
            ok(Info.State == MEM_RESERVE,
               "Section 0x%lx, access 0x%lx, view 0x%lx: committing 0x%lx left state 0x%lx\n",
               SectionProt, Access, ViewProt, CommitProt[k], Info.State);
        }
        else
        {
            ok(Status == STATUS_SUCCESS,
               "Section 0x%lx, access 0x%lx, view 0x%lx: committing 0x%lx returned 0x%08lx\n",
               SectionProt, Access, ViewProt, CommitProt[k], Status);
            ok(Info.State == MEM_COMMIT && Info.Protect == Expected[k],
               "Section 0x%lx, access 0x%lx, view 0x%lx: committing 0x%lx gave state 0x%lx protection 0x%lx\n",
               SectionProt, Access, ViewProt, CommitProt[k], Info.State, Info.Protect);
        }
    }

    NtUnmapViewOfSection(NtCurrentProcess(), Base);
    NtClose(Limited);
}

START_TEST(SectionReserveCommit)
{
    static const ULONG ReadOnly[] = { PAGE_READONLY, DENIED, PAGE_WRITECOPY, DENIED, DENIED, PAGE_NOACCESS };
    static const ULONG ReadWrite[] = { PAGE_READONLY, PAGE_READWRITE, PAGE_WRITECOPY, DENIED, DENIED, PAGE_NOACCESS };
    static const ULONG ExecuteRead[] = { PAGE_READONLY, DENIED, PAGE_WRITECOPY, PAGE_EXECUTE_READ, DENIED,
                                         PAGE_NOACCESS };
    static const ULONG NoAccess[] = { DENIED, DENIED, DENIED, DENIED, DENIED, PAGE_NOACCESS };
    const ACCESS_MASK ReadAccess = SECTION_MAP_READ | SECTION_QUERY;

    TestView(PAGE_EXECUTE_READWRITE, SECTION_ALL_ACCESS, PAGE_READONLY, ReadOnly);
    TestView(PAGE_EXECUTE_READWRITE, SECTION_ALL_ACCESS, PAGE_READWRITE, ReadWrite);
    TestView(PAGE_EXECUTE_READWRITE, SECTION_ALL_ACCESS, PAGE_EXECUTE_READ, ExecuteRead);
    TestView(PAGE_EXECUTE_READWRITE, SECTION_ALL_ACCESS, PAGE_NOACCESS, NoAccess);
    TestView(PAGE_READWRITE, SECTION_ALL_ACCESS, PAGE_READONLY, ReadOnly);
    TestView(PAGE_READWRITE, ReadAccess, PAGE_READONLY, ReadOnly);
    TestView(PAGE_EXECUTE_READWRITE, ReadAccess, PAGE_READONLY, ReadOnly);
}
