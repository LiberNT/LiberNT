/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the working set watch records for a page fault
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    PROCESS_WS_WATCH_INFORMATION BasicInfo;
    ULONG_PTR FaultingThreadId;
    ULONG_PTR Flags;
} WATCH_RECORD, *PWATCH_RECORD;

#define MAX_RECORDS 16384
#define SOFT_FAULT 1

static PWATCH_RECORD Records;
static PUCHAR ImageStart, ImageEnd;

static
ULONG
Query(
    _In_ HANDLE Process)
{
    ULONG Length = 0;
    NTSTATUS Status = NtQueryInformationProcess(Process, ProcessWorkingSetWatchEx, Records, MAX_RECORDS * sizeof(*Records), &Length);

    ok(Status == STATUS_SUCCESS || Status == STATUS_NO_MORE_ENTRIES, "The query returned 0x%lx\n", Status);
    return Status == STATUS_SUCCESS ? Length / sizeof(*Records) - 1 : 0;
}

static
VOID
Check(
    _In_ PCSTR Name,
    _In_ HANDLE Process,
    _In_ PUCHAR Address,
    _In_ BOOLEAN Soft,
    _In_ BOOLEAN UserMode)
{
    ULONG_PTR Page = (ULONG_PTR)Address & ~(ULONG_PTR)(PAGE_SIZE - 1);
    ULONG_PTR Expected = ((ULONG_PTR)Address & ~(ULONG_PTR)SOFT_FAULT) | (Soft ? SOFT_FAULT : 0);
    ULONG Count = Query(Process), Found = 0, First = 0, i;
    PUCHAR Pc;

    for (i = 0; i < Count; i++)
    {
        if (((ULONG_PTR)Records[i].BasicInfo.FaultingVa & ~(ULONG_PTR)(PAGE_SIZE - 1)) == Page && !Found++)
            First = i;
    }

    ok(Found == 1, "%s: %lu records of the page\n", Name, Found);
    if (!Found)
        return;

    Pc = Records[First].BasicInfo.FaultingPc;
    ok((ULONG_PTR)Records[First].BasicInfo.FaultingVa == Expected, "%s: address %p, expected %p\n", Name, Records[First].BasicInfo.FaultingVa, (PVOID)Expected);
    if (UserMode)
        ok(Pc >= ImageStart && Pc < ImageEnd, "%s: counter %p is not in the program\n", Name, Pc);
    else if (sizeof(PVOID) == sizeof(ULONG64))
        ok((LONG_PTR)Pc < 0, "%s: counter %p is not in the kernel\n", Name, Pc);
    ok(Records[First].FaultingThreadId == GetCurrentThreadId(), "%s: thread %p, expected %lx\n", Name, (PVOID)Records[First].FaultingThreadId, GetCurrentThreadId());
    ok(Records[First].Flags == 0, "%s: flags %p\n", Name, (PVOID)Records[First].Flags);
    ok(Records[Count].BasicInfo.FaultingPc == NULL && Records[Count].BasicInfo.FaultingVa == NULL, "%s: the list ends with %p %p\n", Name,
       Records[Count].BasicInfo.FaultingPc, Records[Count].BasicInfo.FaultingVa);
}

static
VOID
CheckMappedFile(
    _In_ PUCHAR Buffer)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE File, Section;
    PUCHAR View;
    DWORD Written;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"wsw", 0, Path);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "No file, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Buffer, PAGE_SIZE, &Written, NULL), "Write failed, error %lu\n", GetLastError());

    Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    ok(Section != NULL, "No section, error %lu\n", GetLastError());
    View = Section ? MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0) : NULL;
    ok(View != NULL, "No view, error %lu\n", GetLastError());
    if (View)
    {
        Query(NtCurrentProcess());
        (void)((volatile UCHAR *)View)[41];
        Check("page read from the file", NtCurrentProcess(), View + 41, FALSE, TRUE);
        UnmapViewOfFile(View);
    }

    View = Section ? MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0) : NULL;
    ok(View != NULL, "No second view, error %lu\n", GetLastError());
    if (View)
    {
        Query(NtCurrentProcess());
        (void)((volatile UCHAR *)View)[48];
        Check("page still in memory", NtCurrentProcess(), View + 48, TRUE, TRUE);
        UnmapViewOfFile(View);
    }

    if (Section)
        CloseHandle(Section);
    CloseHandle(File);
}

START_TEST(WorkingSetWatchRecords)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child;
    WCHAR Command[] = L"cmd.exe";
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(GetModuleHandleW(NULL));
    PUCHAR Pages, Remote;
    SIZE_T Done;
    NTSTATUS Status;
    UCHAR Byte;
    ULONG i;

    ImageStart = (PUCHAR)GetModuleHandleW(NULL);
    ImageEnd = ImageStart + Headers->OptionalHeader.SizeOfImage;
    Records = VirtualAlloc(NULL, MAX_RECORDS * sizeof(*Records), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Pages = VirtualAlloc(NULL, 8 * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Records != NULL && Pages != NULL, "No memory\n");
    if (!Records || !Pages)
        return;
    for (i = 0; i < MAX_RECORDS; i++)
        Records[i].Flags = 1;

    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessWorkingSetWatch, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Query(NtCurrentProcess());
    ((volatile UCHAR *)Pages)[8] = 1;
    Check("write", NtCurrentProcess(), Pages + 8, TRUE, TRUE);
    (void)((volatile UCHAR *)Pages)[PAGE_SIZE + 25];
    Check("read", NtCurrentProcess(), Pages + PAGE_SIZE + 25, TRUE, TRUE);
    Status = NtReadVirtualMemory(NtCurrentProcess(), Records, Pages + 2 * PAGE_SIZE + 16, 8, &Done);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Check("write by the kernel", NtCurrentProcess(), Pages + 2 * PAGE_SIZE + 16, TRUE, FALSE);

    CheckMappedFile(Pages);

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup, &Child))
    {
        skip("No child, error %lu\n", GetLastError());
        return;
    }
    Remote = VirtualAllocEx(Child.hProcess, NULL, 2 * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Remote != NULL, "No memory in the child, error %lu\n", GetLastError());
    Status = NtSetInformationProcess(Child.hProcess, ProcessWorkingSetWatch, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(WriteProcessMemory(Child.hProcess, Remote + 40, "x", 1, &Done), "Write failed, error %lu\n", GetLastError());
    Check("write into another process", Child.hProcess, Remote + 40, TRUE, FALSE);
    ok(ReadProcessMemory(Child.hProcess, Remote + PAGE_SIZE + 48, &Byte, 1, &Done), "Read failed, error %lu\n", GetLastError());
    Check("read from another process", Child.hProcess, Remote + PAGE_SIZE + 48, TRUE, FALSE);
    TerminateProcess(Child.hProcess, 0);
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
}
