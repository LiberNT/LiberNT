/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that an image section is relocated as a whole, also when its fixups touch
 *              more pages than the kernel pools can hold at once
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include "precomp.h"

#define IRP_PAGE            0x1000
#define IRP_FIXUP_OFFSET    0x100
#define IRP_STRADDLE_OFFSET (IRP_PAGE - 2)
#define IRP_SMALL_PAGES     600
#define IRP_LARGE_PAGES     0x8800

#if defined(_M_IX86)
#define IRP_MACHINE         IMAGE_FILE_MACHINE_I386
#define IRP_FIXUP_TYPE      IMAGE_REL_BASED_HIGHLOW
#define IRP_PREFERRED_BASE  0x10000000
#define IRP_FILE_FLAGS      IMAGE_FILE_32BIT_MACHINE
#elif defined(_M_AMD64)
#define IRP_MACHINE         IMAGE_FILE_MACHINE_AMD64
#define IRP_FIXUP_TYPE      IMAGE_REL_BASED_DIR64
#define IRP_PREFERRED_BASE  0x180000000ULL
#define IRP_FILE_FLAGS      IMAGE_FILE_LARGE_ADDRESS_AWARE
#elif defined(_M_ARM64)
#define IRP_MACHINE         IMAGE_FILE_MACHINE_ARM64
#define IRP_FIXUP_TYPE      IMAGE_REL_BASED_DIR64
#define IRP_PREFERRED_BASE  0x180000000ULL
#define IRP_FILE_FLAGS      IMAGE_FILE_LARGE_ADDRESS_AWARE
#endif

#ifdef IRP_MACHINE

typedef struct _IRP_CASE
{
    PCSTR Name;
    ULONG DataPages;
    BOOL Reverse;
    BOOL Straddle;
    BOOL BreakLast;
} IRP_CASE, *PIRP_CASE;

static
ULONG
IrpBuildRelocations(
    _In_ const IRP_CASE *Case,
    _Out_writes_bytes_opt_(Size) PUCHAR Out,
    _In_ ULONG Size)
{
    ULONG Bytes = 0;
    ULONG Index;

    for (Index = 0; Index < Case->DataPages; Index++)
    {
        ULONG Page = Case->Reverse ? Case->DataPages - 1 - Index : Index;
        USHORT Entries[4];
        ULONG Count = 0;
        IMAGE_BASE_RELOCATION Block;

        Entries[Count++] = (USHORT)((IRP_FIXUP_TYPE << 12) | IRP_FIXUP_OFFSET);
        if (Case->Straddle && Page == 1)
            Entries[Count++] = (USHORT)((IRP_FIXUP_TYPE << 12) | IRP_STRADDLE_OFFSET);
        while (Count & 1)
            Entries[Count++] = IMAGE_REL_BASED_ABSOLUTE << 12;

        Block.VirtualAddress = IRP_PAGE * (1 + Page);
        Block.SizeOfBlock = sizeof(Block) + Count * sizeof(USHORT);
        if (Out != NULL && Bytes + Block.SizeOfBlock <= Size)
        {
            memcpy(Out + Bytes, &Block, sizeof(Block));
            memcpy(Out + Bytes + sizeof(Block), Entries, Count * sizeof(USHORT));
        }
        Bytes += Block.SizeOfBlock;
    }

    if (Case->BreakLast)
    {
        IMAGE_BASE_RELOCATION Block;

        Block.VirtualAddress = IRP_PAGE;
        Block.SizeOfBlock = sizeof(USHORT);
        if (Out != NULL && Bytes + sizeof(Block) <= Size)
            memcpy(Out + Bytes, &Block, sizeof(Block));
        Bytes += sizeof(Block);
    }
    return Bytes;
}

static
BOOL
IrpWriteImage(
    _In_ HANDLE File,
    _In_ const IRP_CASE *Case)
{
    ULONG RelocBytes = IrpBuildRelocations(Case, NULL, 0);
    ULONG RelocRaw = (RelocBytes + IRP_PAGE - 1) & ~(IRP_PAGE - 1);
    ULONG RelocRva = IRP_PAGE * (1 + Case->DataPages);
    PUCHAR Header, Reloc;
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS Nt;
    PIMAGE_SECTION_HEADER Section;
    LARGE_INTEGER Offset;
    DWORD Written;
    BOOL Success = FALSE;

    Header = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, IRP_PAGE);
    Reloc = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, RelocRaw);
    if (Header == NULL || Reloc == NULL)
        goto Exit;
    IrpBuildRelocations(Case, Reloc, RelocRaw);

    Dos = (PIMAGE_DOS_HEADER)Header;
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(IMAGE_DOS_HEADER);
    Nt = (PIMAGE_NT_HEADERS)(Header + Dos->e_lfanew);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IRP_MACHINE;
    Nt->FileHeader.NumberOfSections = 2;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IRP_FILE_FLAGS;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.ImageBase = IRP_PREFERRED_BASE;
    Nt->OptionalHeader.SectionAlignment = IRP_PAGE;
    Nt->OptionalHeader.FileAlignment = IRP_PAGE;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 6;
    Nt->OptionalHeader.MajorSubsystemVersion = 6;
    Nt->OptionalHeader.SizeOfImage = RelocRva + RelocRaw;
    Nt->OptionalHeader.SizeOfHeaders = IRP_PAGE;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Nt->OptionalHeader.SizeOfStackReserve = 0x100000;
    Nt->OptionalHeader.SizeOfStackCommit = IRP_PAGE;
    Nt->OptionalHeader.SizeOfHeapReserve = 0x100000;
    Nt->OptionalHeader.SizeOfHeapCommit = IRP_PAGE;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = RelocRva;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = RelocBytes;

    Section = IMAGE_FIRST_SECTION(Nt);
    memcpy(Section[0].Name, ".data", 5);
    Section[0].Misc.VirtualSize = IRP_PAGE * Case->DataPages;
    Section[0].VirtualAddress = IRP_PAGE;
    Section[0].SizeOfRawData = IRP_PAGE * Case->DataPages;
    Section[0].PointerToRawData = IRP_PAGE;
    Section[0].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    memcpy(Section[1].Name, ".reloc", 6);
    Section[1].Misc.VirtualSize = RelocBytes;
    Section[1].VirtualAddress = RelocRva;
    Section[1].SizeOfRawData = RelocRaw;
    Section[1].PointerToRawData = RelocRva;
    Section[1].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_DISCARDABLE;

    if (!WriteFile(File, Header, IRP_PAGE, &Written, NULL) || Written != IRP_PAGE)
        goto Exit;
    /* The data pages between the headers and the table read back as zeros */
    Offset.QuadPart = RelocRva;
    if (!SetFilePointerEx(File, Offset, NULL, FILE_BEGIN))
        goto Exit;
    Success = WriteFile(File, Reloc, RelocRaw, &Written, NULL) && Written == RelocRaw;

Exit:
    if (Reloc != NULL)
        HeapFree(GetProcessHeap(), 0, Reloc);
    if (Header != NULL)
        HeapFree(GetProcessHeap(), 0, Header);
    return Success;
}

static
ULONG_PTR
IrpReadSlot(
    _In_ PUCHAR Base,
    _In_ ULONG Rva)
{
    ULONG_PTR Value;

    memcpy(&Value, Base + Rva, sizeof(Value));
    return Value;
}

static
VOID
IrpTestCase(
    _In_ const IRP_CASE *Case)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR FileName[MAX_PATH];
    HANDLE File, Section = NULL;
    LARGE_INTEGER SectionOffset;
    PVOID BaseAddress = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;
    ULONG_PTR First, Value;
    ULONG Page, Mismatches = 0;

    if (!GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath) ||
        !GetTempFileNameW(TempPath, L"irp", 0, FileName))
    {
        skip("%s: no temp file name, error %lu\n", Case->Name, GetLastError());
        return;
    }
    File = CreateFileW(FileName, GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("%s: cannot create %ls, error %lu\n", Case->Name, FileName, GetLastError());
        return;
    }
    if (!IrpWriteImage(File, Case))
    {
        skip("%s: cannot write the image, error %lu\n", Case->Name, GetLastError());
        goto Exit;
    }

    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_EXECUTE_READ, SEC_IMAGE, File);
    if (Case->BreakLast && !NT_SUCCESS(Status))
    {
        trace("%s: NtCreateSection rejected the image with 0x%lx\n", Case->Name, Status);
        Section = NULL;
        goto Exit;
    }
    ok(Status == STATUS_SUCCESS, "%s: NtCreateSection returned 0x%lx\n", Case->Name, Status);
    if (!NT_SUCCESS(Status))
    {
        Section = NULL;
        goto Exit;
    }

    SectionOffset.QuadPart = 0;
    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &BaseAddress, 0, 0, &SectionOffset,
                                &ViewSize, ViewShare, 0, PAGE_READONLY);
    ok(NT_SUCCESS(Status), "%s: NtMapViewOfSection returned 0x%lx\n", Case->Name, Status);
    if (!NT_SUCCESS(Status))
        goto Exit;

    First = IrpReadSlot(BaseAddress, IRP_PAGE + IRP_FIXUP_OFFSET);
    for (Page = 0; Page < Case->DataPages; Page++)
    {
        Value = IrpReadSlot(BaseAddress, IRP_PAGE * (1 + Page) + IRP_FIXUP_OFFSET);
        if (Value != First && Mismatches++ < 4)
            ok(FALSE, "%s: page %lu holds %p, page 0 holds %p\n", Case->Name, Page, (PVOID)Value, (PVOID)First);
    }
    ok(Mismatches == 0, "%s: %lu of %lu fixups differ from the first\n", Case->Name, Mismatches, Case->DataPages);
    if (Case->Straddle)
    {
        Value = IrpReadSlot(BaseAddress, 2 * IRP_PAGE + IRP_STRADDLE_OFFSET);
        ok(Value == First, "%s: the fixup across a page boundary holds %p, not %p\n", Case->Name, (PVOID)Value, (PVOID)First);
    }
    if (!Case->BreakLast)
    {
        if (First == 0)
            skip("%s: the image was mapped at its preferred base, nothing was relocated\n", Case->Name);
        if (Status == STATUS_SUCCESS)
        {
            ok(First == (ULONG_PTR)BaseAddress - (ULONG_PTR)IRP_PREFERRED_BASE,
               "%s: fixups hold %p for an image at %p\n", Case->Name, (PVOID)First, BaseAddress);
        }
    }
    NtUnmapViewOfSection(NtCurrentProcess(), BaseAddress);

Exit:
    if (Section != NULL)
        NtClose(Section);
    CloseHandle(File);
    DeleteFileW(FileName);
}

START_TEST(ImageRelocationPages)
{
    static const IRP_CASE Cases[] =
    {
        { "unsorted blocks", IRP_SMALL_PAGES, TRUE, TRUE, FALSE },
        { "malformed last block", IRP_SMALL_PAGES, FALSE, FALSE, TRUE },
        { "large image", IRP_LARGE_PAGES, FALSE, FALSE, FALSE },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
        IrpTestCase(&Cases[Index]);
}

#else

START_TEST(ImageRelocationPages)
{
    skip("No image layout for this architecture\n");
}

#endif
