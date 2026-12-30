/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the virtual size of a process while ranges come and go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define RANGE_SIZE 0x400000
#define PART_SIZE  0x100000

static HANDLE Target;
static SIZE_T Peak;

static
SIZE_T
VirtualSize(VOID)
{
    VM_COUNTERS Counters;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(Target, ProcessVmCounters, &Counters, sizeof(Counters), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Peak = Counters.PeakVirtualSize;
    ok(Peak >= Counters.VirtualSize, "peak %p below %p\n", (PVOID)Peak, (PVOID)Counters.VirtualSize);
    return Counters.VirtualSize;
}

#define ok_grown(Before, Bytes) do { \
    SIZE_T Now_ = VirtualSize(); \
    ok(Now_ == (Before) + (Bytes), "virtual size changed by %I64d, expected %I64d\n", \
       (LONG64)Now_ - (LONG64)(Before), (LONG64)(Bytes)); \
} while (0)

static
VOID
TestPrivate(VOID)
{
    SIZE_T Before = VirtualSize(), Size = RANGE_SIZE;
    PVOID Base = NULL, Part;
    NTSTATUS Status;

    Status = NtAllocateVirtualMemory(Target, &Base, 0, &Size, MEM_RESERVE, PAGE_READWRITE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, RANGE_SIZE);

    Part = Base;
    Size = PART_SIZE;
    Status = NtAllocateVirtualMemory(Target, &Part, 0, &Size, MEM_COMMIT, PAGE_READWRITE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, RANGE_SIZE);

    Status = NtFreeVirtualMemory(Target, &Part, &Size, MEM_DECOMMIT);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, RANGE_SIZE);

    Part = (PUCHAR)Base + PART_SIZE;
    Size = PART_SIZE;
    Status = NtFreeVirtualMemory(Target, &Part, &Size, MEM_RELEASE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, RANGE_SIZE - PART_SIZE);

    Part = Base;
    Size = 0;
    Status = NtFreeVirtualMemory(Target, &Part, &Size, MEM_RELEASE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, RANGE_SIZE - 2 * PART_SIZE);

    Part = (PUCHAR)Base + 2 * PART_SIZE;
    Size = 0;
    Status = NtFreeVirtualMemory(Target, &Part, &Size, MEM_RELEASE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_grown(Before, 0);
}

static
VOID
TestViews(
    _In_ HANDLE Section,
    _In_ ULONG Protect,
    _In_ NTSTATUS Expected)
{
    SIZE_T Before = VirtualSize(), Size, PeakBefore = 0;
    NTSTATUS Status;
    PVOID Base;
    ULONG i;

    for (i = 0; i < 64; i++)
    {
        Base = NULL;
        Size = 0;
        Status = NtMapViewOfSection(Section, Target, &Base, 0, 0, NULL, &Size, ViewUnmap, 0, Protect);
        ok(Status == Expected, "%lu: status 0x%08lx, expected 0x%08lx\n", i, Status, Expected);
        if (!NT_SUCCESS(Status))
            return;
        if (i == 0)
            ok_grown(Before, Size);
        Status = NtUnmapViewOfSection(Target, Base);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (i == 0)
        {
            ok_grown(Before, 0);
            PeakBefore = Peak;
        }
    }
    ok_grown(Before, 0);
    ok(Peak == PeakBefore, "peak %p, expected %p\n", (PVOID)Peak, (PVOID)PeakBefore);
}

static
VOID
TestPlaceholder(VOID)
{
    PVOID (WINAPI *pVirtualAlloc2)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, PVOID, ULONG);
    SIZE_T Before;
    PVOID Base, Private;

    pVirtualAlloc2 = (PVOID)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "VirtualAlloc2");
    if (!pVirtualAlloc2)
    {
        skip("no VirtualAlloc2\n");
        return;
    }
    Before = VirtualSize();
    Base = pVirtualAlloc2(Target, NULL, RANGE_SIZE, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
    ok(Base != NULL, "VirtualAlloc2 failed: %lu\n", GetLastError());
    if (!Base)
        return;
    ok_grown(Before, RANGE_SIZE);

    ok(VirtualFreeEx(Target, Base, PART_SIZE, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER), "split: %lu\n", GetLastError());
    ok_grown(Before, RANGE_SIZE);

    Private = pVirtualAlloc2(Target, Base, PART_SIZE, MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER,
                             PAGE_READWRITE, NULL, 0);
    ok(Private == Base, "got %p, expected %p, error %lu\n", Private, Base, GetLastError());
    ok_grown(Before, RANGE_SIZE);

    ok(VirtualFreeEx(Target, Base, 0, MEM_RELEASE), "release: %lu\n", GetLastError());
    ok_grown(Before, RANGE_SIZE - PART_SIZE);
    ok(VirtualFreeEx(Target, (PUCHAR)Base + PART_SIZE, 0, MEM_RELEASE), "release: %lu\n", GetLastError());
    ok_grown(Before, 0);
}

START_TEST(ProcessVirtualSize)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH];
    LARGE_INTEGER Size;
    HANDLE Section, File;
    NTSTATUS Status;

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
        return;
    }
    Target = Process.hProcess;

    TestPrivate();

    Size.QuadPart = RANGE_SIZE;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    TestViews(Section, PAGE_READWRITE, STATUS_SUCCESS);
    NtClose(Section);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot open the test: %lu\n", GetLastError());
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_EXECUTE_READ, SEC_IMAGE, File);
    ok_ntstatus(Status, STATUS_SUCCESS);
    TestViews(Section, PAGE_EXECUTE_READ, STATUS_IMAGE_NOT_AT_BASE);
    NtClose(Section);
    NtClose(File);

    TestPlaceholder();

    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
