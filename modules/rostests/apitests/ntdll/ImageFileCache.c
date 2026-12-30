/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which file data the pages of an image section show
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PAGE            0x1000u
#define HEADER_OFFSET   0x80u
#define DATA_RVA        PAGE
#define DATA_PAGES      2060u
#define RAW_TAIL        0x600u
#define RAW_BYTES       ((DATA_PAGES - 2) * PAGE + RAW_TAIL)
#define TAIL_PAGE       (DATA_PAGES - 2)
#define EXTRA_BYTES     (2 * PAGE)
#define WORDS           (PAGE / sizeof(ULONG))

#ifdef _WIN64
#define PREFERRED       0x180000000ULL
#else
#define PREFERRED       0x10000000UL
#endif

#ifdef _M_ARM64
#define TEST_MACHINE    IMAGE_FILE_MACHINE_ARM64
#elif defined(_M_AMD64)
#define TEST_MACHINE    IMAGE_FILE_MACHINE_AMD64
#elif defined(_M_ARM)
#define TEST_MACHINE    IMAGE_FILE_MACHINE_ARMNT
#else
#define TEST_MACHINE    IMAGE_FILE_MACHINE_I386
#endif

enum { FIRST = 1, WRITTEN, MAPPED };

typedef enum _WRITER
{
    OwnHandle,
    OtherHandle,
    AppendHandle,
    MappedView,
    SectionOnly,
    NoWriter,
    ReadOnlyView,
    ClosedWriter,
    WriterKinds
} WRITER;

static const char *const WriterNames[WriterKinds] =
{
    "own handle", "other handle", "append handle", "mapped view", "section", "no writer", "read-only view",
    "closed writer"
};

static
ULONG
Word(
    _In_ ULONG Version,
    _In_ ULONG Index)
{
    return (Version << 28) ^ (Index * 0x9E3779B1u >> 4);
}

static
VOID
Fill(
    _Out_writes_(Count) PULONG Words,
    _In_ ULONG Version,
    _In_ ULONG Index,
    _In_ ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        Words[i] = Word(Version, Index + i);
}

static
VOID
BuildImage(
    _Out_ PUCHAR File,
    _In_ ULONG RawOffset)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)File;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(File + HEADER_OFFSET);
    PIMAGE_SECTION_HEADER Section = (PIMAGE_SECTION_HEADER)(Nt + 1);

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = HEADER_OFFSET;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = TEST_MACHINE;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.SizeOfInitializedData = DATA_PAGES * PAGE;
    Nt->OptionalHeader.ImageBase = PREFERRED;
    Nt->OptionalHeader.SectionAlignment = PAGE;
    Nt->OptionalHeader.FileAlignment = 0x200;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 10;
    Nt->OptionalHeader.MajorSubsystemVersion = 10;
    Nt->OptionalHeader.SizeOfImage = DATA_RVA + DATA_PAGES * PAGE;
    Nt->OptionalHeader.SizeOfHeaders = 0x400;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_GUI;
    Nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE |
                                            IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    RtlCopyMemory(Section->Name, ".rdata", 6);
    Section->Misc.VirtualSize = DATA_PAGES * PAGE;
    Section->VirtualAddress = DATA_RVA;
    Section->SizeOfRawData = RAW_BYTES;
    Section->PointerToRawData = RawOffset;
    Section->Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;

    Fill((PULONG)(File + RawOffset), FIRST, 0, (RAW_BYTES + EXTRA_BYTES) / sizeof(ULONG));
}

static
VOID
WritePages(
    _In_ HANDLE File,
    _In_ ULONG RawOffset,
    _In_ ULONG Page,
    _In_ ULONG Count,
    _In_ ULONG Version)
{
    static ULONG Buffer[2 * WORDS];
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Fill(Buffer, Version, Page * WORDS, Count * WORDS);
    Offset.QuadPart = RawOffset + Page * PAGE;
    Status = NtWriteFile(File, NULL, NULL, NULL, &Iosb, Buffer, Count * PAGE, &Offset, NULL);
    ok(Status == STATUS_SUCCESS, "NtWriteFile returned 0x%lx\n", Status);
}

static
VOID
CheckWords(
    _In_ const UCHAR *Image,
    _In_ ULONG Page,
    _In_ ULONG First,
    _In_ ULONG Count,
    _In_ ULONG Version,
    _In_ PCSTR What)
{
    const ULONG *Words = (const ULONG *)(Image + DATA_RVA + Page * PAGE);
    ULONG i, Wrong = 0, Seen = 0;

    for (i = First; i < First + Count; i++)
    {
        ULONG Value = Words[i];

        if (Value != (Version ? Word(Version, Page * WORDS + i) : 0))
        {
            if (Wrong++ == 0)
                Seen = Value;
        }
    }
    ok(Wrong == 0, "%s: page %lu has %lu wrong words, the first is 0x%lx\n", What, Page, Wrong, Seen);
}

static
VOID
CheckPage(
    _In_ const UCHAR *Image,
    _In_ ULONG Page,
    _In_ ULONG Version,
    _In_ PCSTR What)
{
    CheckWords(Image, Page, 0, WORDS, Version, What);
}

static
PUCHAR
MapImage(
    _In_ HANDLE File,
    _Out_ PHANDLE Section)
{
    PVOID View = NULL;
    SIZE_T Bytes = 0;
    NTSTATUS Status;

    *Section = NULL;
    Status = NtCreateSection(Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_READONLY, SEC_IMAGE, File);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = NtMapViewOfSection(*Section, NtCurrentProcess(), &View, 0, 0, NULL, &Bytes, ViewShare, 0, PAGE_READONLY);
    ok(NT_SUCCESS(Status), "NtMapViewOfSection returned 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? View : NULL;
}

static
VOID
CloseImage(
    _In_opt_ PUCHAR View,
    _In_opt_ HANDLE Section)
{
    if (View != NULL)
        NtUnmapViewOfSection(NtCurrentProcess(), View);
    if (Section != NULL)
        NtClose(Section);
}

static
HANDLE
OpenImage(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK Access)
{
    HANDLE File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    return File;
}

static
VOID
CheckOpenRefused(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK Access)
{
    HANDLE File;

    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File == INVALID_HANDLE_VALUE, "access 0x%lx was granted while the image is mapped\n", Access);
    ok(GetLastError() == ERROR_SHARING_VIOLATION, "access 0x%lx: error %lu\n", Access, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static
VOID
CheckOpenGranted(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK Access)
{
    HANDLE File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);

    ok(File != INVALID_HANDLE_VALUE, "access 0x%lx was refused while the image is mapped, error %lu\n", Access, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static
VOID
CheckReplaceRefused(
    _In_ PCWSTR Path,
    _In_ ULONG Disposition,
    _In_ NTSTATUS Expected)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    HANDLE File = NULL;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL))
    {
        ok(FALSE, "No NT path for %S\n", Path);
        return;
    }
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&File, FILE_GENERIC_READ, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Disposition,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    ok(Status == Expected, "disposition %lu returned 0x%lx\n", Disposition, Status);
    if (NT_SUCCESS(Status))
        NtClose(File);
    RtlFreeUnicodeString(&Name);
}

static
BOOLEAN
WriteImage(
    _In_ PCWSTR Path,
    _In_ ULONG RawOffset)
{
    ULONG FileBytes = RawOffset + RAW_BYTES + EXTRA_BYTES;
    PUCHAR Buffer;
    DWORD Written = 0;
    HANDLE File;

    Buffer = VirtualAlloc(NULL, FileBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed\n");
    if (Buffer == NULL)
        return FALSE;
    BuildImage(Buffer, RawOffset);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    ok(WriteFile(File, Buffer, FileBytes, &Written, NULL) && Written == FileBytes, "WriteFile failed\n");
    CloseHandle(File);
    VirtualFree(Buffer, 0, MEM_RELEASE);
    return TRUE;
}

static
VOID
TestWriter(
    _In_ PCWSTR Path,
    _In_ WRITER Writer,
    _In_ ULONG RawOffset,
    _In_ BOOLEAN RawAccess)
{
    BOOLEAN Kept;
    HANDLE File, Other = INVALID_HANDLE_VALUE, Image = NULL, Again = NULL, Data = NULL, Change;
    PUCHAR View, Second, DataView = NULL;

    trace("%s, raw data at 0x%lx\n", WriterNames[Writer], RawOffset);
    if (!WriteImage(Path, RawOffset))
        return;

    if (Writer == AppendHandle)
        Other = OpenImage(Path, FILE_APPEND_DATA);
    else if (Writer != OwnHandle && Writer != NoWriter)
        Other = OpenImage(Path, GENERIC_READ | GENERIC_WRITE);
    if (Writer == MappedView || Writer == SectionOnly || Writer == ReadOnlyView)
    {
        Data = CreateFileMappingW(Other, NULL, Writer == ReadOnlyView ? PAGE_READONLY : PAGE_READWRITE, 0, 0, NULL);
        ok(Data != NULL, "CreateFileMappingW failed with %lu\n", GetLastError());
        if (Writer != SectionOnly)
        {
            DataView = MapViewOfFile(Data, Writer == ReadOnlyView ? FILE_MAP_READ : FILE_MAP_WRITE, 0, 0, 0);
            ok(DataView != NULL, "MapViewOfFile failed with %lu\n", GetLastError());
            CloseHandle(Data);
            Data = NULL;
        }
    }
    if (Writer == MappedView || Writer == SectionOnly || Writer == ReadOnlyView || Writer == ClosedWriter)
    {
        CloseHandle(Other);
        Other = INVALID_HANDLE_VALUE;
    }

    File = OpenImage(Path, GENERIC_READ | GENERIC_EXECUTE | (Writer == OwnHandle ? GENERIC_WRITE : 0));
    View = MapImage(File, &Image);
    if (View == NULL)
        goto Done;

    CheckOpenRefused(Path, GENERIC_WRITE);
    CheckOpenRefused(Path, FILE_WRITE_DATA);
    if (RawAccess)
        CheckOpenGranted(Path, MAXIMUM_ALLOWED);
    else
        CheckOpenRefused(Path, MAXIMUM_ALLOWED);
    CheckReplaceRefused(Path, FILE_SUPERSEDE, STATUS_USER_MAPPED_FILE);
    CheckReplaceRefused(Path, FILE_OVERWRITE, STATUS_SHARING_VIOLATION);
    CheckReplaceRefused(Path, FILE_OVERWRITE_IF, STATUS_SHARING_VIOLATION);
    CheckPage(View, 4, FIRST, "first read");
    Change = (Writer == OwnHandle) ? File : (Writer == OtherHandle) ? Other : NULL;
    if (Change != NULL)
    {
        WritePages(Change, RawOffset, 4, 1, WRITTEN);
        WritePages(Change, RawOffset, 60, 2, WRITTEN);
        CheckPage(View, 4, FIRST, "read, then written");
        CheckPage(View, 60, FIRST, "written, then read");
        CheckPage(View, 61, FIRST, "written, then read");
        WritePages(Change, RawOffset, 1800, 1, WRITTEN);
        ok(FlushFileBuffers(Change), "FlushFileBuffers failed with %lu\n", GetLastError());
        CheckPage(View, 1800, FIRST, "written and flushed, then read");
    }
    if (Writer == MappedView && DataView != NULL)
    {
        Fill((PULONG)(DataView + RawOffset + 60 * PAGE), MAPPED, 60 * WORDS, WORDS);
        CheckPage(View, 60, FIRST, "written through a view, then read");
    }

    CheckPage(View, 1000, FIRST, "never written");
    CheckPage(View, TAIL_PAGE - 1, FIRST, "before the last page");
    CheckWords(View, TAIL_PAGE, 0, RAW_TAIL / sizeof(ULONG), FIRST, "last bytes of the section");
    CheckWords(View, TAIL_PAGE, RAW_TAIL / sizeof(ULONG), WORDS - RAW_TAIL / sizeof(ULONG), 0, "past the raw data");
    CheckPage(View, TAIL_PAGE + 1, 0, "past the raw data");

    Second = MapImage(File, &Again);
    if (Second != NULL)
    {
        CheckPage(Second, 4, FIRST, "second section while the first is open");
        CheckPage(Second, 60, FIRST, "second section while the first is open");
        CheckPage(Second, 1800, FIRST, "second section while the first is open");
    }
    CloseImage(Second, Again);
    CloseImage(View, Image);
    Image = NULL;
    /* Windows keeps the detached pages of a file without write handles until the next open for writing. */
    Kept = (BOOLEAN)(Writer == MappedView || Writer == SectionOnly);

    View = MapImage(File, &Image);
    if (View != NULL)
    {
        CheckPage(View, 4, Change != NULL ? WRITTEN : FIRST, "new section");
        if (!Kept)
            CheckPage(View, 60, Change != NULL ? WRITTEN : FIRST, "new section");
        CheckPage(View, 1800, Change != NULL ? WRITTEN : FIRST, "new section");
        CheckPage(View, 1000, FIRST, "new section");
    }

Done:
    CloseImage(View, Image);
    if (DataView != NULL)
        UnmapViewOfFile(DataView);
    if (Data != NULL)
        CloseHandle(Data);
    if (Other != INVALID_HANDLE_VALUE)
        CloseHandle(Other);
    CloseHandle(File);
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
}

static
VOID
TestDelete(
    _In_ PCWSTR Path)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    IO_STATUS_BLOCK Io;
    HANDLE File, Image;
    NTSTATUS Status;
    PUCHAR View;

    trace("delete after the last use\n");
    if (!WriteImage(Path, PAGE))
        return;
    File = OpenImage(Path, GENERIC_READ | GENERIC_EXECUTE);
    View = MapImage(File, &Image);
    if (View != NULL)
        CheckPage(View, 4, FIRST, "before the delete");
    CloseImage(View, Image);
    CloseHandle(File);

    File = OpenImage(Path, DELETE);
    Status = NtSetInformationFile(File, &Io, &Disposition, sizeof(Disposition), FileDispositionInformation);
    ok(Status == STATUS_SUCCESS, "FileDispositionInformation returned 0x%lx\n", Status);
    CloseHandle(File);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
       "The file is still there, error %lu\n", GetLastError());
}

START_TEST(ImageFileCache)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH], Root[MAX_PATH], System[32];
    BOOLEAN RawAccess;
    WRITER Writer;

    GetTempPathW(ARRAYSIZE(Folder), Folder);
    if (!GetVolumePathNameW(Folder, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, System, ARRAYSIZE(System)))
    {
        skip("No file system name for %S, error %lu\n", Folder, GetLastError());
        return;
    }
    /* FAT and exFAT have no access rights, so they do not turn MAXIMUM_ALLOWED into write access */
    RawAccess = (BOOLEAN)(wcsncmp(System, L"FAT", 3) == 0 || wcscmp(System, L"exFAT") == 0);
    for (Writer = OwnHandle; Writer < WriterKinds; Writer++)
    {
        GetTempFileNameW(Folder, L"ifc", 0, Path);
        TestWriter(Path, Writer, PAGE, RawAccess);
        GetTempFileNameW(Folder, L"ifc", 0, Path);
        TestWriter(Path, Writer, 0x600, RawAccess);
    }
    GetTempFileNameW(Folder, L"ifc", 0, Path);
    TestDelete(Path);
}
