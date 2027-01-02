/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory charged to a process for copy-on-write views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PAGE            0x1000
#define PAGES           256
#define HEADER_OFFSET   0x80

#ifdef _M_ARM64
#define TEST_MACHINE    IMAGE_FILE_MACHINE_ARM64
#elif defined(_M_AMD64)
#define TEST_MACHINE    IMAGE_FILE_MACHINE_AMD64
#elif defined(_M_ARM)
#define TEST_MACHINE    IMAGE_FILE_MACHINE_ARMNT
#else
#define TEST_MACHINE    IMAGE_FILE_MACHINE_I386
#endif

static WCHAR FilePath[MAX_PATH];
static PUCHAR View;
static LONG Last;

static
LONG
ChargedPages(VOID)
{
    VM_COUNTERS_EX Counters;
    NTSTATUS Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Counters, sizeof(Counters),
                                                NULL);

    ok(Status == STATUS_SUCCESS, "NtQueryInformationProcess returned 0x%lx\n", Status);
    return (LONG)(Counters.PrivateUsage / PAGE);
}

static
LONG
Change(VOID)
{
    LONG Now = ChargedPages(), Difference = Now - Last;

    Last = Now;
    return Difference;
}

static
NTSTATUS
Map(
    _In_ HANDLE Section,
    _In_ SIZE_T Pages,
    _In_ ULONG Type,
    _In_ ULONG Protection)
{
    SIZE_T Size = Pages * PAGE;

    View = NULL;
    Last = ChargedPages();
    return NtMapViewOfSection(Section, NtCurrentProcess(), (PVOID *)&View, 0, 0, NULL, &Size, ViewShare, Type,
                              Protection);
}

static
NTSTATUS
Protect(
    _In_ ULONG Page,
    _In_ ULONG Pages,
    _In_ ULONG Protection)
{
    PVOID Base = View + Page * PAGE;
    SIZE_T Size = Pages * PAGE;
    ULONG Old;

    return NtProtectVirtualMemory(NtCurrentProcess(), &Base, &Size, Protection, &Old);
}

static
VOID
Write(
    _In_ ULONG Page,
    _In_ ULONG Pages)
{
    for (; Pages != 0; Page++, Pages--)
        *(volatile UCHAR *)(View + Page * PAGE) = 1;
}

static
VOID
TestView(
    _In_ PCSTR Name,
    _In_ HANDLE Section,
    _In_ ULONG Type,
    _In_ ULONG Protection,
    _In_ LONG Expected)
{
    NTSTATUS Status = Map(Section, 0, Type, Protection);
    LONG Pages;

    ok(Status == STATUS_SUCCESS, "%s: NtMapViewOfSection returned 0x%lx\n", Name, Status);
    if (!NT_SUCCESS(Status))
        return;
    Pages = Change();
    ok(Pages == Expected, "%s: mapping charged %ld pages, expected %ld\n", Name, Pages, Expected);
    NtUnmapViewOfSection(NtCurrentProcess(), View);
    Pages = Change();
    ok(Pages == -Expected, "%s: unmapping changed the charge by %ld\n", Name, Pages);
}

static
VOID
TestProtection(
    _In_ PCSTR Name,
    _In_ ULONG First)
{
    static const struct
    {
        ULONG Page;
        ULONG Pages;
        ULONG Protection;
        LONG Change;
    } Steps[] =
    {
        { 0, 32, PAGE_READONLY, -16 },
        { 0, 32, PAGE_WRITECOPY, 16 },
        { 0, 32, PAGE_NOACCESS, -16 },
        { 0, 32, PAGE_WRITECOPY, 16 },
        { 64, 64, PAGE_READONLY, -64 },
        { 64, 64, PAGE_READONLY, 0 },
        { 64, 64, PAGE_WRITECOPY, 64 },
        { 64, 64, PAGE_WRITECOPY | PAGE_GUARD, 0 },
        { 64, 64, PAGE_READONLY | PAGE_GUARD, -64 },
        { 64, 64, PAGE_WRITECOPY, 64 },
    };
    NTSTATUS Status;
    ULONG Index;
    LONG Pages;

    Last = ChargedPages();
    Write(First, 16);
    Pages = Change();
    ok(Pages == 0, "%s: writing 16 pages charged %ld\n", Name, Pages);
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); Index++)
    {
        Status = Protect(First + Steps[Index].Page, Steps[Index].Pages, Steps[Index].Protection);
        ok(Status == STATUS_SUCCESS, "%s: step %lu returned 0x%lx\n", Name, Index, Status);
        Pages = Change();
        ok(Pages == Steps[Index].Change, "%s: step %lu changed the charge by %ld, expected %ld\n", Name, Index, Pages,
           Steps[Index].Change);
    }
    Write(First, PAGES);
    Pages = Change();
    ok(Pages == 0, "%s: writing every page charged %ld\n", Name, Pages);
    Status = Protect(First, PAGES, PAGE_READONLY);
    ok(Status == STATUS_SUCCESS, "%s: NtProtectVirtualMemory returned 0x%lx\n", Name, Status);
    Pages = Change();
    ok(Pages == 0, "%s: protecting written pages changed the charge by %ld\n", Name, Pages);
}

static
HANDLE
WriteAndOpen(
    _In_reads_bytes_(Bytes) const UCHAR *Data,
    _In_ ULONG Bytes)
{
    HANDLE File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    ok(WriteFile(File, Data, Bytes, &Written, NULL) && Written == Bytes, "wrote %lu bytes\n", Written);
    CloseHandle(File);
    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    return File;
}

static
VOID
TestImage(
    _Inout_updates_bytes_((PAGES + 1) * PAGE) PUCHAR Data,
    _In_ ULONG Characteristics,
    _In_ LONG Expected)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Data;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Data + HEADER_OFFSET);
    PIMAGE_SECTION_HEADER Header = (PIMAGE_SECTION_HEADER)(Nt + 1);
    HANDLE File, Section;
    NTSTATUS Status;
    LONG Pages;

    RtlZeroMemory(Data, (PAGES + 1) * PAGE);
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = HEADER_OFFSET;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = TEST_MACHINE;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.ImageBase = 0x10000000;
    Nt->OptionalHeader.SectionAlignment = PAGE;
    Nt->OptionalHeader.FileAlignment = PAGE;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 10;
    Nt->OptionalHeader.MajorSubsystemVersion = 10;
    Nt->OptionalHeader.SizeOfImage = (PAGES + 1) * PAGE;
    Nt->OptionalHeader.SizeOfHeaders = PAGE;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_GUI;
    Nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE |
                                            IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    RtlCopyMemory(Header->Name, ".data", 5);
    Header->Misc.VirtualSize = PAGES * PAGE;
    Header->VirtualAddress = PAGE;
    Header->SizeOfRawData = PAGES * PAGE;
    Header->PointerToRawData = PAGE;
    Header->Characteristics = Characteristics;

    File = WriteAndOpen(Data, (PAGES + 1) * PAGE);
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_READONLY, SEC_IMAGE, File);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = Map(Section, 0, 0, PAGE_READONLY);
        ok(NT_SUCCESS(Status), "NtMapViewOfSection returned 0x%lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            Pages = Change();
            ok(Pages == Expected || Pages == Expected + 1, "image %lx: mapping charged %ld pages, expected %ld\n",
               Characteristics, Pages, Expected);
            if (Expected == 0)
            {
                Status = Protect(1, PAGES, PAGE_WRITECOPY);
                ok(Status == STATUS_SUCCESS, "NtProtectVirtualMemory returned 0x%lx\n", Status);
                Pages = Change();
                ok(Pages == PAGES, "image %lx: copy-on-write charged %ld pages\n", Characteristics, Pages);
            }
            TestProtection("image", 1);
            NtUnmapViewOfSection(NtCurrentProcess(), View);
        }
        NtClose(Section);
    }
    CloseHandle(File);
}

static
VOID
TestLimit(
    _In_ HANDLE Section)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limit = { { { { 0 } } } };
    HANDLE Job = CreateJobObjectW(NULL, NULL);
    NTSTATUS Status;
    LONG Pages;

    ok(Job != NULL, "CreateJobObjectW failed with %lu\n", GetLastError());
    Limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    Limit.ProcessMemoryLimit = (SIZE_T)(ChargedPages() + PAGES / 2) * PAGE;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limit, sizeof(Limit)),
       "SetInformationJobObject failed with %lu\n", GetLastError());
    ok(AssignProcessToJobObject(Job, GetCurrentProcess()), "AssignProcessToJobObject failed with %lu\n",
       GetLastError());

    Status = Map(Section, 0, 0, PAGE_WRITECOPY);
    ok(Status == STATUS_COMMITMENT_LIMIT, "mapping over the limit returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        NtUnmapViewOfSection(NtCurrentProcess(), View);
    Status = Map(Section, 0, 0, PAGE_READONLY);
    ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = Protect(0, PAGES, PAGE_WRITECOPY);
        ok(Status == STATUS_COMMITMENT_LIMIT, "copy-on-write over the limit returned 0x%lx\n", Status);
        Pages = Change();
        ok(Pages == 0, "the refused change charged %ld pages\n", Pages);
        NtUnmapViewOfSection(NtCurrentProcess(), View);
    }

    Limit.BasicLimitInformation.LimitFlags = 0;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limit, sizeof(Limit)),
       "SetInformationJobObject failed with %lu\n", GetLastError());
    CloseHandle(Job);
}

START_TEST(ViewCommitCharge)
{
    PUCHAR Data = VirtualAlloc(NULL, (PAGES + 1) * PAGE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    LARGE_INTEGER Size;
    WCHAR Directory[MAX_PATH];
    HANDLE File, Section;
    NTSTATUS Status;
    LONG Pages;

    ok(Data != NULL, "no memory\n");
    if (Data == NULL)
        return;
    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed\n");
    ok(GetTempFileNameW(Directory, L"vcc", 0, FilePath) != 0, "GetTempFileNameW failed\n");
    ChargedPages();

    File = WriteAndOpen(Data, PAGES * PAGE);
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_EXECUTE_READWRITE, SEC_COMMIT, File);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    Status = Map(Section, 0, 0, PAGE_WRITECOPY);
    ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%lx\n", Status);
    Write(0, PAGES);
    Status = Protect(0, PAGES, PAGE_READONLY);
    ok(Status == STATUS_SUCCESS, "NtProtectVirtualMemory returned 0x%lx\n", Status);
    NtUnmapViewOfSection(NtCurrentProcess(), View);
    TestView("read", Section, 0, PAGE_READONLY, 0);
    TestView("write", Section, 0, PAGE_READWRITE, 0);
    TestView("copy", Section, 0, PAGE_WRITECOPY, PAGES);
    TestView("execute copy", Section, 0, PAGE_EXECUTE_WRITECOPY, PAGES);
    Status = Map(Section, 0, 0, PAGE_WRITECOPY);
    ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%lx\n", Status);
    TestProtection("file", 0);
    NtUnmapViewOfSection(NtCurrentProcess(), View);
    NtClose(Section);
    CloseHandle(File);

    TestImage(Data, IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE, PAGES);
    TestImage(Data, IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ, 0);

    Size.QuadPart = PAGES * PAGE;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_RESERVE, NULL);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    TestView("reserved copy", Section, 0, PAGE_WRITECOPY, PAGES);
    NtClose(Section);
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    TestView("paging file copy", Section, 0, PAGE_WRITECOPY, PAGES);
    Status = Map(Section, 0, 0, PAGE_READWRITE);
    ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%lx\n", Status);
    Status = Protect(0, 8, PAGE_WRITECOPY);
    ok(Status == STATUS_SUCCESS, "NtProtectVirtualMemory returned 0x%lx\n", Status);
    Write(0, 1);
    Pages = Change();
    ok(Pages == 8, "8 copy-on-write pages charged %ld\n", Pages);
    Status = Protect(0, 8, PAGE_READWRITE);
    ok(Status == STATUS_SUCCESS, "NtProtectVirtualMemory returned 0x%lx\n", Status);
    Pages = Change();
    ok(Pages == -7, "sharing 8 pages again changed the charge by %ld\n", Pages);
    NtUnmapViewOfSection(NtCurrentProcess(), View);
    Pages = Change();
    ok(Pages == -1, "unmapping changed the charge by %ld\n", Pages);
    TestLimit(Section);
    NtClose(Section);

    DeleteFileW(FilePath);
    VirtualFree(Data, 0, MEM_RELEASE);
}
