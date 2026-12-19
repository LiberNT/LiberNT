/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the base relocations of image sections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PAGE            0x1000u
#define HEADER_OFFSET   0x80u
#define DATA_RVA        PAGE
#define DATA_PAGES      12u
#define RAW_PAGES       10u
#define ZERO_RVA        (DATA_RVA + RAW_PAGES * PAGE)
#define RELOC_RVA       (DATA_RVA + DATA_PAGES * PAGE)
#define SMALL_RELOC     PAGE
#define IMAGE_BYTES     (RELOC_RVA + SMALL_RELOC)
#define SMALL_FILE      (PAGE + RAW_PAGES * PAGE + SMALL_RELOC)
#define LARGE_PAGES     (32u * 256u)
#define POINTERS        64u
#define LARGE_BLOCK     (sizeof(IMAGE_BASE_RELOCATION) + POINTERS * sizeof(USHORT))

#ifdef _WIN64
#define PREFERRED       0x180000000ULL
#define POINTER_FIXUP   IMAGE_REL_BASED_DIR64
#else
#define PREFERRED       0x10000000UL
#define POINTER_FIXUP   IMAGE_REL_BASED_HIGHLOW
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

#if defined(_M_ARM64) || defined(_M_ARM)
#define STATUS_BAD_TABLE    STATUS_INVALID_IMAGE_FORMAT
#define STATUS_FIXUP_PAST   STATUS_ACCESS_VIOLATION
#else
#define STATUS_BAD_TABLE    STATUS_SUCCESS
#define STATUS_FIXUP_PAST   STATUS_SUCCESS
#endif

typedef struct _FIXUP
{
    ULONG Block;
    USHORT Type;
    ULONG Rva;
} FIXUP;

static WCHAR FilePath[MAX_PATH];
static LONG CommitBefore;

static
VOID
BuildHeaders(
    _Out_ PUCHAR File,
    _In_ ULONG DataBytes,
    _In_ ULONG RawBytes,
    _In_ ULONG RelocBytes,
    _In_ ULONG DirectoryBytes)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)File;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(File + HEADER_OFFSET);
    PIMAGE_SECTION_HEADER Section = (PIMAGE_SECTION_HEADER)(Nt + 1);

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = HEADER_OFFSET;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = TEST_MACHINE;
    Nt->FileHeader.NumberOfSections = 2;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.SizeOfInitializedData = DataBytes;
    Nt->OptionalHeader.ImageBase = PREFERRED;
    Nt->OptionalHeader.SectionAlignment = PAGE;
    Nt->OptionalHeader.FileAlignment = PAGE;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 10;
    Nt->OptionalHeader.MajorSubsystemVersion = 10;
    Nt->OptionalHeader.SizeOfImage = DATA_RVA + DataBytes + RelocBytes;
    Nt->OptionalHeader.SizeOfHeaders = PAGE;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_GUI;
    Nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE |
                                            IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = DATA_RVA + DataBytes;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = DirectoryBytes;

    RtlCopyMemory(Section[0].Name, ".data", 5);
    Section[0].Misc.VirtualSize = DataBytes;
    Section[0].VirtualAddress = DATA_RVA;
    Section[0].SizeOfRawData = RawBytes;
    Section[0].PointerToRawData = PAGE;
    Section[0].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    RtlCopyMemory(Section[1].Name, ".reloc", 6);
    Section[1].Misc.VirtualSize = RelocBytes;
    Section[1].VirtualAddress = DATA_RVA + DataBytes;
    Section[1].SizeOfRawData = RelocBytes;
    Section[1].PointerToRawData = PAGE + RawBytes;
    Section[1].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_DISCARDABLE;
}

static
LONG
CommittedPages(VOID)
{
    union
    {
        SYSTEM_PERFORMANCE_INFORMATION Information;
        UCHAR Room[1024];
    } Buffer;
    NTSTATUS Status = NtQuerySystemInformation(SystemPerformanceInformation, &Buffer, sizeof(Buffer.Room), NULL);

    ok(Status == STATUS_SUCCESS, "NtQuerySystemInformation returned 0x%lx\n", Status);
    return (LONG)Buffer.Information.CommittedPages;
}

static
NTSTATUS
CreateImage(
    _In_reads_bytes_(Bytes) const UCHAR *File,
    _In_ ULONG Bytes,
    _Out_ PHANDLE Section)
{
    HANDLE Handle;
    NTSTATUS Status;
    DWORD Written = 0;

    *Section = NULL;
    Handle = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    ok(WriteFile(Handle, File, Bytes, &Written, NULL) && Written == Bytes, "wrote %lu bytes\n", Written);
    ok(FlushFileBuffers(Handle), "FlushFileBuffers failed with %lu\n", GetLastError());
    CloseHandle(Handle);

    Handle = CreateFileW(FilePath, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    CommitBefore = CommittedPages();
    Status = NtCreateSection(Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_READONLY, SEC_IMAGE, Handle);
    CloseHandle(Handle);
    return Status;
}

static
NTSTATUS
MapImage(
    _In_ HANDLE Section,
    _Out_ PUCHAR *View)
{
    SIZE_T Size = 0;

    *View = NULL;
    return NtMapViewOfSection(Section, NtCurrentProcess(), (PVOID *)View, 0, 0, NULL, &Size, ViewShare, 0,
                              PAGE_READONLY);
}

static
VOID
FillData(
    _Out_writes_bytes_(SMALL_FILE) PUCHAR File)
{
    ULONG Index;

    for (Index = 0; Index < RAW_PAGES * PAGE; Index++)
        File[PAGE + Index] = (UCHAR)(0xFF - Index % 251 - Index / PAGE);
}

static
ULONG
AppendFixups(
    _Inout_updates_bytes_(SMALL_RELOC) PUCHAR Table,
    _In_reads_(Count) const FIXUP *Fixups,
    _In_ ULONG Count)
{
    ULONG Used = 0, Index, Number;

    for (Index = 0; Index < Count; Index += Number)
    {
        PIMAGE_BASE_RELOCATION Block = (PIMAGE_BASE_RELOCATION)(Table + Used);
        PUSHORT Entries = (PUSHORT)(Block + 1);
        ULONG Slots;

        for (Number = 0; Index + Number < Count && Fixups[Index + Number].Block == Fixups[Index].Block; Number++)
            Entries[Number] = (USHORT)((Fixups[Index + Number].Type << 12) |
                                       (Fixups[Index + Number].Rva - Fixups[Index].Block));
        Slots = (Number + 1) & ~1u;
        Block->VirtualAddress = Fixups[Index].Block;
        Block->SizeOfBlock = sizeof(*Block) + Slots * sizeof(USHORT);
        Used += Block->SizeOfBlock;
    }
    return Used;
}

static
ULONG
ThumbImmediate(
    _In_reads_bytes_(4) const UCHAR *Code)
{
    USHORT Half[2];

    RtlCopyMemory(Half, Code, sizeof(Half));
    return ((Half[0] & 0xF) << 12) | ((Half[0] >> 10 & 1) << 11) | ((Half[1] >> 12 & 7) << 8) | (Half[1] & 0xFF);
}

static
VOID
SetThumbImmediate(
    _Inout_updates_bytes_(4) PUCHAR Code,
    _In_ ULONG Immediate)
{
    USHORT Half[2];

    RtlCopyMemory(Half, Code, sizeof(Half));
    Half[0] = (USHORT)((Half[0] & 0xFBF0) | (Immediate >> 12) | ((Immediate >> 11 & 1) << 10));
    Half[1] = (USHORT)((Half[1] & 0x8F00) | ((Immediate >> 8 & 7) << 12) | (Immediate & 0xFF));
    RtlCopyMemory(Code, Half, sizeof(Half));
}

static
BOOLEAN
Crosses(
    _In_ const FIXUP *Fixup)
{
    ULONG Bytes = (Fixup->Type == IMAGE_REL_BASED_DIR64 || Fixup->Type == IMAGE_REL_BASED_THUMB_MOV32) ? 8 : 4;

    return (BOOLEAN)(Fixup->Type != IMAGE_REL_BASED_ABSOLUTE && Fixup->Rva % PAGE + Bytes > PAGE);
}

static
VOID
ApplyExpected(
    _Inout_updates_bytes_(IMAGE_BYTES) PUCHAR Image,
    _In_reads_bytes_(IMAGE_BYTES) const UCHAR *Original,
    _In_ const FIXUP *Fixup,
    _In_ ULONG_PTR Delta)
{
    ULONGLONG Value = 0, Addend = Delta;
    ULONG Bytes = (Fixup->Type == IMAGE_REL_BASED_DIR64) ? sizeof(ULONGLONG) : sizeof(ULONG);

    if (Fixup->Type == IMAGE_REL_BASED_ABSOLUTE)
        return;
    if (Fixup->Type == IMAGE_REL_BASED_THUMB_MOV32)
    {
        ULONG Immediate = ThumbImmediate(Image + Fixup->Rva) | ThumbImmediate(Image + Fixup->Rva + 4) << 16;

        Immediate += (ULONG)Delta;
        SetThumbImmediate(Image + Fixup->Rva, Immediate & 0xFFFF);
        SetThumbImmediate(Image + Fixup->Rva + 4, Immediate >> 16);
        return;
    }
    RtlCopyMemory(&Value, (Crosses(Fixup) ? Original : Image) + Fixup->Rva, Bytes);
    Value += Addend;
    RtlCopyMemory(Image + Fixup->Rva, &Value, Bytes);
}

static
ULONG
FirstDifference(
    _In_ const UCHAR *Left,
    _In_ const UCHAR *Right)
{
    return (ULONG)RtlCompareMemory(Left, Right, PAGE);
}

static
VOID
TestContents(
    _In_ PCSTR Name,
    _In_reads_(Count) const FIXUP *Fixups,
    _In_ ULONG Count)
{
    PUCHAR File, Expected, Original, View, Second;
    HANDLE Section;
    ULONG_PTR Delta;
    NTSTATUS Status;
    ULONG Index, Page;

    File = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SMALL_FILE);
    Expected = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, IMAGE_BYTES);
    Original = HeapAlloc(GetProcessHeap(), 0, IMAGE_BYTES);
    ok(File != NULL && Expected != NULL && Original != NULL, "no memory\n");
    if (File == NULL || Expected == NULL || Original == NULL)
        return;
    FillData(File);
    Index = AppendFixups(File + PAGE + RAW_PAGES * PAGE, Fixups, Count);
    BuildHeaders(File, DATA_PAGES * PAGE, RAW_PAGES * PAGE, SMALL_RELOC, Index);

    Status = CreateImage(File, SMALL_FILE, &Section);
    ok(Status == STATUS_SUCCESS, "%s: NtCreateSection returned 0x%lx\n", Name, Status);
    if (NT_SUCCESS(Status))
    {
        Status = MapImage(Section, &View);
        ok(Status == STATUS_SUCCESS, "%s: NtMapViewOfSection returned 0x%lx\n", Name, Status);
        if (NT_SUCCESS(Status))
        {
            Delta = (ULONG_PTR)View - PREFERRED;
            ok(Delta != 0, "%s: the image was not moved\n", Name);
            RtlCopyMemory(Expected, File, PAGE);
            RtlCopyMemory(Expected + DATA_RVA, File + PAGE, RAW_PAGES * PAGE);
            RtlCopyMemory(Expected + RELOC_RVA, File + PAGE + RAW_PAGES * PAGE, SMALL_RELOC);
            RtlCopyMemory(Original, Expected, IMAGE_BYTES);
            for (Index = 0; Index < Count; Index++)
                if (!Crosses(&Fixups[Index]))
                    ApplyExpected(Expected, Original, &Fixups[Index], Delta);
            for (Index = 0; Index < Count; Index++)
                if (Crosses(&Fixups[Index]))
                    ApplyExpected(Expected, Original, &Fixups[Index], Delta);
            RtlZeroMemory(Expected + ZERO_RVA, (DATA_PAGES - RAW_PAGES) * PAGE);
            ((PIMAGE_NT_HEADERS)(Expected + HEADER_OFFSET))->OptionalHeader.ImageBase = (ULONG_PTR)View;

            for (Page = IMAGE_BYTES / PAGE; Page-- != 0;)
            {
                Index = FirstDifference(View + Page * PAGE, Expected + Page * PAGE);
                ok(Index == PAGE, "%s: page %lu differs at 0x%lx: 0x%02x, expected 0x%02x\n", Name, Page, Index,
                   View[Page * PAGE + Index % PAGE], Expected[Page * PAGE + Index % PAGE]);
            }

            Status = MapImage(Section, &Second);
            ok(Status == STATUS_IMAGE_NOT_AT_BASE, "%s: the second view returned 0x%lx\n", Name, Status);
            if (NT_SUCCESS(Status))
            {
                for (Page = 0; Page < IMAGE_BYTES / PAGE; Page++)
                {
                    Index = FirstDifference(Second + Page * PAGE, Expected + Page * PAGE);
                    ok(Index == PAGE, "%s: page %lu of the second view differs at 0x%lx\n", Name, Page, Index);
                }
                NtUnmapViewOfSection(NtCurrentProcess(), Second);
            }
            NtUnmapViewOfSection(NtCurrentProcess(), View);
        }
        NtClose(Section);
    }
    DeleteFileW(FilePath);
    HeapFree(GetProcessHeap(), 0, Original);
    HeapFree(GetProcessHeap(), 0, Expected);
    HeapFree(GetProcessHeap(), 0, File);
}

static
VOID
TestTable(
    _In_ PCSTR Name,
    _In_reads_(Words) const USHORT *Table,
    _In_ ULONG Words,
    _In_ ULONG Directory,
    _In_ NTSTATUS Expected,
    _In_ BOOLEAN Moved)
{
    PUCHAR File = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SMALL_FILE), View;
    SECTION_IMAGE_INFORMATION Information;
    HANDLE Section;
    NTSTATUS Status;
    ULONG Page, Index;

    ok(File != NULL, "no memory\n");
    if (File == NULL)
        return;
    FillData(File);
    RtlCopyMemory(File + PAGE + RAW_PAGES * PAGE, Table, Words * sizeof(USHORT));
    BuildHeaders(File, DATA_PAGES * PAGE, RAW_PAGES * PAGE, SMALL_RELOC, Directory);
    Status = CreateImage(File, SMALL_FILE, &Section);
    ok(Status == Expected, "%s: NtCreateSection returned 0x%lx, expected 0x%lx\n", Name, Status, Expected);
    if (NT_SUCCESS(Status))
    {
        Status = NtQuerySection(Section, SectionImageInformation, &Information, sizeof(Information), NULL);
        ok(Status == STATUS_SUCCESS, "%s: NtQuerySection returned 0x%lx\n", Name, Status);
        ok(Information.ImageDynamicallyRelocated == Moved, "%s: ImageDynamicallyRelocated is %u\n", Name,
           Information.ImageDynamicallyRelocated);
        if (!Moved)
        {
            Status = MapImage(Section, &View);
            ok(Status == STATUS_SUCCESS, "%s: NtMapViewOfSection returned 0x%lx\n", Name, Status);
            if (NT_SUCCESS(Status))
            {
                ok((ULONG_PTR)View == PREFERRED, "%s: the image is at %p\n", Name, View);
                for (Page = 0; Page <= RAW_PAGES; Page++)
                {
                    Index = FirstDifference(View + Page * PAGE, File + Page * PAGE);
                    ok(Index == PAGE, "%s: page %lu differs at 0x%lx\n", Name, Page, Index);
                }
                NtUnmapViewOfSection(NtCurrentProcess(), View);
            }
        }
        NtClose(Section);
    }
    DeleteFileW(FilePath);
    HeapFree(GetProcessHeap(), 0, File);
}

static
VOID
TestLargeImage(
    _In_ BOOLEAN Writable)
{
    ULONG DataBytes = LARGE_PAGES * PAGE, RelocBytes = ROUND_TO_PAGES(LARGE_PAGES * LARGE_BLOCK);
    ULONG FileBytes = PAGE + DataBytes + RelocBytes, Page, Index, Wrong = 0;
    PUCHAR File = VirtualAlloc(NULL, FileBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE Section;
    PUCHAR View;
    NTSTATUS Status;
    LONG Charged;

    ok(File != NULL, "no memory\n");
    if (File == NULL)
        return;
    BuildHeaders(File, DataBytes, DataBytes, RelocBytes, LARGE_PAGES * LARGE_BLOCK);
    if (!Writable)
        IMAGE_FIRST_SECTION((PIMAGE_NT_HEADERS)(File + HEADER_OFFSET))->Characteristics &= ~IMAGE_SCN_MEM_WRITE;
    for (Page = 0; Page < LARGE_PAGES; Page++)
    {
        PIMAGE_BASE_RELOCATION Block = (PIMAGE_BASE_RELOCATION)(File + PAGE + DataBytes + Page * LARGE_BLOCK);

        Block->VirtualAddress = DATA_RVA + Page * PAGE;
        Block->SizeOfBlock = LARGE_BLOCK;
        for (Index = 0; Index < POINTERS; Index++)
        {
            ((PUSHORT)(Block + 1))[Index] = (USHORT)((POINTER_FIXUP << 12) | (Index * (PAGE / POINTERS)));
            *(PULONG_PTR)(File + PAGE + Page * PAGE + Index * (PAGE / POINTERS)) = PREFERRED + Page * 100 + Index;
        }
    }

    Status = CreateImage(File, FileBytes, &Section);
    ok(Status == STATUS_SUCCESS, "NtCreateSection returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = MapImage(Section, &View);
        ok(Status == STATUS_SUCCESS, "NtMapViewOfSection returned 0x%lx\n", Status);
        Charged = CommittedPages() - CommitBefore;
        trace("writable %u: mapping %u pages charged %ld pages\n", Writable, LARGE_PAGES, Charged);
        ok((Charged >= (LONG)LARGE_PAGES) == Writable, "writable %u: mapping %u pages charged %ld pages\n", Writable,
           LARGE_PAGES, Charged);
        if (NT_SUCCESS(Status))
        {
            for (Page = 0; Page < LARGE_PAGES; Page++)
                for (Index = 0; Index < POINTERS; Index++)
                    Wrong += (*(PULONG_PTR)(View + DATA_RVA + Page * PAGE + Index * (PAGE / POINTERS)) !=
                              (ULONG_PTR)View + Page * 100 + Index);
            ok(Wrong == 0, "%lu pointers are wrong\n", Wrong);
            Charged = CommittedPages() - CommitBefore;
            trace("writable %u: reading %u pages charged %ld pages\n", Writable, LARGE_PAGES, Charged);
            ok((Charged >= (LONG)LARGE_PAGES) == Writable, "writable %u: reading %u pages charged %ld pages\n", Writable,
               LARGE_PAGES, Charged);
            NtUnmapViewOfSection(NtCurrentProcess(), View);
        }
        NtClose(Section);
    }
    DeleteFileW(FilePath);
    VirtualFree(File, 0, MEM_RELEASE);
}

#define BLOCK(Rva, Size) (USHORT)(Rva), (USHORT)((Rva) >> 16), (USHORT)(Size), 0
#define ENTRY(Type, Offset) (USHORT)(((Type) << 12) | (Offset))
#define POINTER(Offset) ENTRY(POINTER_FIXUP, Offset)
#define LAST_RVA (IMAGE_BYTES - PAGE)

static
VOID
TestTables(VOID)
{
    static const struct
    {
        PCSTR Name;
        NTSTATUS Status;
        BOOLEAN Moved;
        ULONG Directory;
        USHORT Table[12];
    } Tables[] =
    {
        { "one block", STATUS_SUCCESS, TRUE, 12, { BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "odd entry count", STATUS_SUCCESS, TRUE, 10, { BLOCK(0x1000, 10), POINTER(0x10) } },
        { "absolute only", STATUS_SUCCESS, TRUE, 12, { BLOCK(0x1000, 12), 0, 0 } },
        { "header only", STATUS_SUCCESS, TRUE, 8, { BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "trailing 8 bytes", STATUS_SUCCESS, TRUE, 18,
          { BLOCK(0x1000, 10), POINTER(0x10), 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
        { "absolute in the headers", STATUS_SUCCESS, TRUE, 12, { BLOCK(0, 12), 0, 0 } },
        { "last pointer", STATUS_SUCCESS, TRUE, 12, { BLOCK(LAST_RVA, 12), POINTER(PAGE - sizeof(PVOID)), 0 } },
        { "fixup in the headers", STATUS_SUCCESS, FALSE, 12, { BLOCK(0, 12), POINTER(0x800), 0 } },
        { "high", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), ENTRY(IMAGE_REL_BASED_HIGH, 0x10), 0 } },
        { "low", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), ENTRY(IMAGE_REL_BASED_LOW, 0x10), 0 } },
        { "high adjusted", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), ENTRY(IMAGE_REL_BASED_HIGHADJ, 0x10), 0 } },
        { "type 5", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), ENTRY(5, 0x10), 0 } },
        { "type 6", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), ENTRY(6, 0x10), 0 } },
        { "type 11 after a pointer", STATUS_SUCCESS, FALSE, 12, { BLOCK(0x1000, 12), POINTER(0x10), ENTRY(11, 0x20) } },
        { "type 6 before a bad block", STATUS_SUCCESS, FALSE, 24,
          { BLOCK(0x1000, 12), ENTRY(6, 0x10), 0, BLOCK(0x1000, 12), 0, 0 } },
        { "descending blocks", STATUS_BAD_TABLE, FALSE, 24,
          { BLOCK(0x3000, 12), POINTER(0x10), 0, BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "repeated block", STATUS_BAD_TABLE, FALSE, 24,
          { BLOCK(0x1000, 12), POINTER(0x10), 0, BLOCK(0x1000, 12), POINTER(0x20), 0 } },
        { "unaligned block", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x2800, 12), POINTER(0x10), 0 } },
        { "empty block", STATUS_BAD_TABLE, FALSE, 18, { BLOCK(0x1000, 8), BLOCK(0x2000, 10), POINTER(0x10) } },
        { "size 0", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x1000, 0), POINTER(0x10), 0 } },
        { "size 4", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x1000, 4), POINTER(0x10), 0 } },
        { "size 11", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x1000, 11), POINTER(0x10), 0 } },
        { "size past the end", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x1000, 16), POINTER(0x10), 0 } },
        { "trailing 2 bytes", STATUS_BAD_TABLE, FALSE, 14, { BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "short directory", STATUS_BAD_TABLE, FALSE, 4, { BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "long directory", STATUS_BAD_TABLE, FALSE, IMAGE_BYTES, { BLOCK(0x1000, 12), POINTER(0x10), 0 } },
        { "block past the image", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(IMAGE_BYTES, 12), 0, 0 } },
        { "two crossings", STATUS_BAD_TABLE, FALSE, 12, { BLOCK(0x1000, 12), POINTER(0xFFD), POINTER(0xFFE) } },
        { "overlap after a crossing", STATUS_BAD_TABLE, FALSE, 24,
          { BLOCK(0x1000, 12), POINTER(0xFFD), 0, BLOCK(0x2000, 12), POINTER(0), 0 } },
        { "fixup past the image", STATUS_FIXUP_PAST, FALSE, 12, { BLOCK(LAST_RVA, 12), POINTER(0xFFD), 0 } },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Tables); Index++)
        TestTable(Tables[Index].Name, Tables[Index].Table, RTL_NUMBER_OF(Tables[Index].Table),
                  Tables[Index].Directory, Tables[Index].Status, Tables[Index].Moved);
}

START_TEST(ImageRelocation)
{
    static const FIXUP Plain[] =
    {
        { 0x1000, POINTER_FIXUP, 0x1021 }, { 0x1000, IMAGE_REL_BASED_ABSOLUTE, 0x1000 },
        { 0x1000, POINTER_FIXUP, 0x1010 }, { 0x4000, POINTER_FIXUP, 0x4000 }, { 0x4000, POINTER_FIXUP, 0x4FF8 },
        { 0xD000, POINTER_FIXUP, 0xD800 },
    };
    static const FIXUP Crossing[] =
    {
        { 0x1000, POINTER_FIXUP, 0x1FFD }, { 0x2000, POINTER_FIXUP, 0x2FFE }, { 0x3000, POINTER_FIXUP, 0x3FFF },
        { 0x6000, IMAGE_REL_BASED_HIGHLOW, 0x6FFD }, { 0x8000, IMAGE_REL_BASED_THUMB_MOV32, 0x8FFE },
        { 0xA000, POINTER_FIXUP, 0xAFFD },
    };
    static const FIXUP Overlapping[] =
    {
        { 0x1000, POINTER_FIXUP, 0x1040 }, { 0x1000, POINTER_FIXUP, 0x1040 }, { 0x1000, POINTER_FIXUP, 0x1042 },
    };
    static const FIXUP BeforeCrossing[] =
    {
        { 0x1000, POINTER_FIXUP, 0x1FF8 }, { 0x1000, POINTER_FIXUP, 0x1FFD }, { 0x3000, POINTER_FIXUP, 0x3FFD },
        { 0x3000, POINTER_FIXUP, 0x3FF8 },
    };
    static const FIXUP ZeroPages[] = { { 0xB000, POINTER_FIXUP, 0xB080 }, { 0xC000, POINTER_FIXUP, 0xCFFD } };
    static const FIXUP Types[] =
    {
        { 0x1000, IMAGE_REL_BASED_HIGHLOW, 0x1010 }, { 0x1000, IMAGE_REL_BASED_THUMB_MOV32, 0x1020 },
        { 0x5000, IMAGE_REL_BASED_THUMB_MOV32, 0x5002 }, { 0x5000, IMAGE_REL_BASED_HIGHLOW, 0x5FFC },
    };
    WCHAR Directory[MAX_PATH];

    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed\n");
    ok(GetTempFileNameW(Directory, L"rel", 0, FilePath) != 0, "GetTempFileNameW failed\n");

    TestContents("plain", Plain, RTL_NUMBER_OF(Plain));
    TestContents("crossing", Crossing, RTL_NUMBER_OF(Crossing));
    TestContents("overlapping", Overlapping, RTL_NUMBER_OF(Overlapping));
    TestContents("before a crossing", BeforeCrossing, RTL_NUMBER_OF(BeforeCrossing));
    TestContents("zero pages", ZeroPages, RTL_NUMBER_OF(ZeroPages));
    TestContents("types", Types, RTL_NUMBER_OF(Types));
    TestTables();
    TestLargeImage(FALSE);
    TestLargeImage(TRUE);
}
