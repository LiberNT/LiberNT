/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test PrefetchVirtualMemory ranges, access rights and working set effect
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/mmfuncs.h>
#include <ndk/psfuncs.h>
#include <psapi.h>

#define TEST_PAGES 64

static
ULONG
CountValid(HANDLE Process, PUCHAR Base, ULONG Pages)
{
    PSAPI_WORKING_SET_EX_INFORMATION Info[TEST_PAGES];
    ULONG Valid = 0;
    ULONG i;

    for (i = 0; i < Pages; i++)
        Info[i].VirtualAddress = Base + i * PAGE_SIZE;
    if (!K32QueryWorkingSetEx(Process, Info, Pages * sizeof(Info[0])))
        return MAXULONG;
    for (i = 0; i < Pages; i++)
        Valid += (ULONG)Info[i].VirtualAttributes.Valid;
    return Valid;
}

static
VOID
CheckRange(PCSTR Name, HANDLE Process, PVOID Va, SIZE_T Size, ULONG Flags, BOOL ExpectOk, DWORD ExpectError,
           NTSTATUS ExpectStatus)
{
    WIN32_MEMORY_RANGE_ENTRY Range = { Va, Size };
    MEMORY_RANGE_ENTRY NtRange = { Va, Size };
    NTSTATUS Status;
    BOOL Ok;

    SetLastError(0xdeadbeef);
    Ok = PrefetchVirtualMemory(Process, 1, &Range, Flags);
    ok(Ok == ExpectOk, "%s: PrefetchVirtualMemory returned %d, expected %d\n", Name, Ok, ExpectOk);
    if (!ExpectOk)
        ok(GetLastError() == ExpectError, "%s: error %lu, expected %lu\n", Name, GetLastError(), ExpectError);

    Status = NtSetInformationVirtualMemory(Process, VmPrefetchInformation, 1, &NtRange, &Flags, sizeof(Flags));
    ok(Status == ExpectStatus, "%s: NtSetInformationVirtualMemory returned 0x%08lx, expected 0x%08lx\n", Name,
       Status, ExpectStatus);
}

static
VOID
CreateTestFile(PWSTR Path, PHANDLE File)
{
    WCHAR Directory[MAX_PATH];
    UCHAR Buffer[PAGE_SIZE];
    DWORD Written;
    ULONG i;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"pvm", 0, Path);
    *File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    ok(*File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (*File == INVALID_HANDLE_VALUE)
        return;
    for (i = 0; i < TEST_PAGES; i++)
    {
        memset(Buffer, (UCHAR)(i + 1), sizeof(Buffer));
        ok(WriteFile(*File, Buffer, sizeof(Buffer), &Written, NULL) && Written == sizeof(Buffer),
           "WriteFile failed, error %lu\n", GetLastError());
    }
}

static
VOID
TestOtherProcess(HANDLE Section)
{
    WCHAR Image[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    LARGE_INTEGER Offset = { { 0 } };
    PVOID Base = NULL;
    SIZE_T ViewSize = 0;
    UCHAR Byte;
    SIZE_T Read;
    NTSTATUS Status;
    ULONG Bad = 0;
    ULONG i;

    GetModuleFileNameW(NULL, Image, RTL_NUMBER_OF(Image));
    if (!CreateProcessW(Image, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info))
    {
        ok(0, "CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }

    Status = NtMapViewOfSection(Section, Info.hProcess, &Base, 0, 0, &Offset, &ViewSize, ViewUnmap, 0,
                                PAGE_READONLY);
    ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(CountValid(Info.hProcess, Base, TEST_PAGES) == 0, "child view is in the working set before prefetch\n");
        CheckRange("child_view", Info.hProcess, Base, TEST_PAGES * PAGE_SIZE, 0, TRUE, 0, STATUS_SUCCESS);
        ok(CountValid(Info.hProcess, Base, TEST_PAGES) == 0, "prefetch added child pages to its working set\n");
        for (i = 0; i < TEST_PAGES; i++)
        {
            Byte = 0;
            if (!ReadProcessMemory(Info.hProcess, (PUCHAR)Base + i * PAGE_SIZE + 9, &Byte, 1, &Read) ||
                Byte != (UCHAR)(i + 1))
            {
                Bad++;
            }
        }
        ok(Bad == 0, "%lu child pages read back wrong data\n", Bad);
        NtUnmapViewOfSection(Info.hProcess, Base);
    }
    CheckRange("child_free", Info.hProcess, (PVOID)(ULONG_PTR)0x10000000, 0x10000, 0, TRUE, 0, STATUS_SUCCESS);

    ok(TerminateProcess(Info.hProcess, 0), "TerminateProcess failed, error %lu\n", GetLastError());
    ok(WaitForSingleObject(Info.hProcess, 10000) == WAIT_OBJECT_0, "the terminated child did not exit\n");
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(PrefetchVirtualMemory)
{
    static const struct
    {
        PCSTR Name;
        DWORD Access;
        BOOL Allowed;
    } Rights[] =
    {
        { "PROCESS_VM_OPERATION", PROCESS_VM_OPERATION, TRUE },
        { "PROCESS_VM_READ", PROCESS_VM_READ, FALSE },
        { "PROCESS_VM_WRITE", PROCESS_VM_WRITE, FALSE },
        { "PROCESS_SET_QUOTA", PROCESS_SET_QUOTA, FALSE },
        { "PROCESS_QUERY_INFORMATION", PROCESS_QUERY_INFORMATION, FALSE },
        { "PROCESS_SET_INFORMATION", PROCESS_SET_INFORMATION, FALSE },
        { "PROCESS_QUERY_LIMITED_INFORMATION", PROCESS_QUERY_LIMITED_INFORMATION, FALSE },
    };
    WCHAR Path[MAX_PATH];
    WIN32_MEMORY_RANGE_ENTRY Two[2];
    SYSTEM_INFO System;
    HANDLE File, Map, Anonymous, Process;
    PUCHAR View, Private, Reserved, AnonymousView, Highest;
    ULONG Flags = 0;
    ULONG Bad = 0;
    NTSTATUS Status;
    ULONG i;

    CreateTestFile(Path, &File);
    if (File == INVALID_HANDLE_VALUE)
        return;
    Map = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    ok(Map != NULL, "CreateFileMappingW failed, error %lu\n", GetLastError());
    View = Map ? MapViewOfFile(Map, FILE_MAP_READ, 0, 0, 0) : NULL;
    ok(View != NULL, "MapViewOfFile failed, error %lu\n", GetLastError());
    Private = VirtualAlloc(NULL, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Reserved = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    Anonymous = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0x10000, NULL);
    AnonymousView = Anonymous ? MapViewOfFile(Anonymous, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(Private && Reserved && AnonymousView, "allocation failed, error %lu\n", GetLastError());
    if (!View || !Private || !Reserved || !AnonymousView)
        goto Cleanup;

    GetSystemInfo(&System);
    Highest = (PUCHAR)((ULONG_PTR)System.lpMaximumApplicationAddress & ~(ULONG_PTR)(PAGE_SIZE - 1));

    ok(CountValid(GetCurrentProcess(), View, TEST_PAGES) == 0, "view is in the working set before prefetch\n");
    CheckRange("file_view", GetCurrentProcess(), View, TEST_PAGES * PAGE_SIZE, 0, TRUE, 0, STATUS_SUCCESS);
    ok(CountValid(GetCurrentProcess(), View, TEST_PAGES) == 0, "prefetch added pages to the working set\n");
    CheckRange("file_unaligned", GetCurrentProcess(), View + 0x123, 0x2345, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("file_past_view_end", GetCurrentProcess(), View + 60 * PAGE_SIZE, 0x100000, 0, TRUE, 0,
               STATUS_SUCCESS);
    CheckRange("private_committed", GetCurrentProcess(), Private, 0x10000, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("reserved", GetCurrentProcess(), Reserved, 0x10000, 0, TRUE, 0, STATUS_SUCCESS);
    VirtualFree(Reserved, 0, MEM_RELEASE);
    CheckRange("free", GetCurrentProcess(), Reserved, 0x10000, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("pagefile_view", GetCurrentProcess(), AnonymousView, 0x10000, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("image", GetCurrentProcess(), GetModuleHandleW(NULL), PAGE_SIZE, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("null_page", GetCurrentProcess(), NULL, PAGE_SIZE, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("flags_1", GetCurrentProcess(), View, PAGE_SIZE, 1, TRUE, 0, STATUS_SUCCESS);
    CheckRange("highest_user_page", GetCurrentProcess(), Highest, PAGE_SIZE, 0, TRUE, 0, STATUS_SUCCESS);
    CheckRange("past_highest_user", GetCurrentProcess(), Highest, PAGE_SIZE + 1, 0, FALSE, ERROR_INVALID_PARAMETER,
               STATUS_INVALID_PARAMETER_4);
    CheckRange("kernel_va", GetCurrentProcess(), (PVOID)~(ULONG_PTR)0xFFFF, PAGE_SIZE, 0, FALSE,
               ERROR_INVALID_PARAMETER, STATUS_INVALID_PARAMETER_4);
    CheckRange("wrap", GetCurrentProcess(), View, ~(SIZE_T)0 - (ULONG_PTR)View + 2, 0, FALSE,
               ERROR_INVALID_PARAMETER, STATUS_INVALID_PARAMETER_4);
    CheckRange("size_zero", GetCurrentProcess(), View, 0, 0, FALSE, ERROR_INVALID_PARAMETER,
               STATUS_INVALID_PARAMETER_4);

    Two[0].VirtualAddress = View;
    Two[0].NumberOfBytes = PAGE_SIZE;
    Status = NtSetInformationVirtualMemory(GetCurrentProcess(), VmPrefetchInformation, 1,
                                           (PMEMORY_RANGE_ENTRY)Two, &Flags, sizeof(Flags) * 2);
    ok(Status == STATUS_INVALID_PARAMETER_6, "length 8 returned 0x%08lx\n", Status);
    Status = NtSetInformationVirtualMemory(GetCurrentProcess(), VmPrefetchInformation, 1,
                                           (PMEMORY_RANGE_ENTRY)Two, &Flags, 0);
    ok(Status == STATUS_INVALID_PARAMETER_6, "length 0 returned 0x%08lx\n", Status);

    Two[0].VirtualAddress = Reserved;
    Two[0].NumberOfBytes = PAGE_SIZE;
    Two[1].VirtualAddress = View;
    Two[1].NumberOfBytes = PAGE_SIZE;
    ok(PrefetchVirtualMemory(GetCurrentProcess(), 2, Two, 0), "free then view failed, error %lu\n",
       GetLastError());
    Two[0].NumberOfBytes = 0;
    SetLastError(0xdeadbeef);
    ok(!PrefetchVirtualMemory(GetCurrentProcess(), 2, Two, 0), "zero size then view succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "zero size then view: error %lu\n", GetLastError());
    Two[0].NumberOfBytes = PAGE_SIZE;
    Two[1].VirtualAddress = (PVOID)~(ULONG_PTR)0xFFFF;
    SetLastError(0xdeadbeef);
    ok(!PrefetchVirtualMemory(GetCurrentProcess(), 2, Two, 0), "free then kernel range succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "free then kernel range: error %lu\n", GetLastError());

    for (i = 0; i < RTL_NUMBER_OF(Rights); i++)
    {
        Process = OpenProcess(Rights[i].Access, FALSE, GetCurrentProcessId());
        ok(Process != NULL, "OpenProcess(%s) failed, error %lu\n", Rights[i].Name, GetLastError());
        if (!Process)
            continue;
        CheckRange(Rights[i].Name, Process, View, PAGE_SIZE, 0, Rights[i].Allowed, ERROR_ACCESS_DENIED,
                   Rights[i].Allowed ? STATUS_SUCCESS : STATUS_ACCESS_DENIED);
        CloseHandle(Process);
    }

    TestOtherProcess(Map);

    for (i = 0; i < TEST_PAGES; i++)
        Bad += View[i * PAGE_SIZE + 7] != (UCHAR)(i + 1);
    ok(Bad == 0, "%lu pages read back wrong data\n", Bad);
    ok(CountValid(GetCurrentProcess(), View, TEST_PAGES) == TEST_PAGES, "touched pages are not in the working set\n");

Cleanup:
    if (AnonymousView)
        UnmapViewOfFile(AnonymousView);
    if (Anonymous)
        CloseHandle(Anonymous);
    if (Private)
        VirtualFree(Private, 0, MEM_RELEASE);
    if (View)
        UnmapViewOfFile(View);
    if (Map)
        CloseHandle(Map);
    CloseHandle(File);
    DeleteFileW(Path);
}
