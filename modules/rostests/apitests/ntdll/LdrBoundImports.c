/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the loader resolves bound imports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define BOUND_SECTION_RVA       0x1000
#define BOUND_IMAGE_SIZE        0x2000
#define BOUND_FUNCTION_RVA      0x1000
#define BOUND_EXPORT_RVA        0x1100
#define BOUND_IMPORT_RVA        0x1100
#define BOUND_INT_RVA           0x1140
#define BOUND_IAT_RVA           0x1160
#define BOUND_NAME_RVA          0x1180
#define BOUND_HINT_NAME_RVA     0x11A0
#define BOUND_RELOC_RVA         0x1200
#define BOUND_DIRECTORY_OFFSET  0x800
#define BOUND_TIMESTAMP         0x5A5A1234
#define BOUND_STALE_OFFSET      0x1001

static const char BoundExportName[] = "BoundFunc";

typedef struct _BOUND_IMAGE
{
    UCHAR Bytes[BOUND_IMAGE_SIZE];
} BOUND_IMAGE, *PBOUND_IMAGE;

static
PIMAGE_NT_HEADERS
InitImage(
    _Out_ PBOUND_IMAGE Image,
    _In_ ULONG_PTR ImageBase,
    _In_ USHORT DllCharacteristics,
    _In_ ULONG TimeDateStamp)
{
    PIMAGE_NT_HEADERS Self = RtlImageNtHeader(GetModuleHandleW(NULL));
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Image->Bytes;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Image->Bytes + sizeof(*Dos));
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_BASE_RELOCATION Relocation = (PIMAGE_BASE_RELOCATION)(Image->Bytes + BOUND_RELOC_RVA);

    ZeroMemory(Image, sizeof(*Image));
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = Self->FileHeader.Machine;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.TimeDateStamp = TimeDateStamp;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Section = IMAGE_FIRST_SECTION(Nt);
    Nt->FileHeader.Characteristics = (Self->FileHeader.Characteristics & ~IMAGE_FILE_RELOCS_STRIPPED) | IMAGE_FILE_DLL;
    Nt->OptionalHeader.Magic = Self->OptionalHeader.Magic;
    Nt->OptionalHeader.ImageBase = ImageBase;
    Nt->OptionalHeader.SectionAlignment = PAGE_SIZE;
    Nt->OptionalHeader.FileAlignment = PAGE_SIZE;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 6;
    Nt->OptionalHeader.MajorSubsystemVersion = 6;
    Nt->OptionalHeader.SizeOfImage = BOUND_IMAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeaders = BOUND_SECTION_RVA;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Nt->OptionalHeader.DllCharacteristics = DllCharacteristics;
    Nt->OptionalHeader.SizeOfStackReserve = 0x100000;
    Nt->OptionalHeader.SizeOfStackCommit = PAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeapReserve = 0x100000;
    Nt->OptionalHeader.SizeOfHeapCommit = PAGE_SIZE;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = BOUND_RELOC_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = sizeof(*Relocation) + 2 * sizeof(USHORT);
    memcpy(Section->Name, ".text", sizeof(".text"));
    Section->Misc.VirtualSize = BOUND_IMAGE_SIZE - BOUND_SECTION_RVA;
    Section->VirtualAddress = BOUND_SECTION_RVA;
    Section->SizeOfRawData = BOUND_IMAGE_SIZE - BOUND_SECTION_RVA;
    Section->PointerToRawData = BOUND_SECTION_RVA;
    Section->Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    Relocation->VirtualAddress = BOUND_SECTION_RVA;
    Relocation->SizeOfBlock = sizeof(*Relocation) + 2 * sizeof(USHORT);
    return Nt;
}

static
VOID
BuildExporter(
    _Out_ PBOUND_IMAGE Image,
    _In_ ULONG_PTR ImageBase,
    _In_ USHORT DllCharacteristics,
    _In_ PCSTR DllName)
{
    PIMAGE_NT_HEADERS Nt = InitImage(Image, ImageBase, DllCharacteristics, BOUND_TIMESTAMP);
    PIMAGE_EXPORT_DIRECTORY Export = (PIMAGE_EXPORT_DIRECTORY)(Image->Bytes + BOUND_EXPORT_RVA);
    PULONG Functions = (PULONG)(Export + 1);
    PULONG Names = Functions + 1;
    PUSHORT Ordinals = (PUSHORT)(Names + 1);

    Image->Bytes[BOUND_FUNCTION_RVA] = 0xC3;
    Export->TimeDateStamp = BOUND_TIMESTAMP;
    Export->Name = BOUND_NAME_RVA;
    Export->Base = 1;
    Export->NumberOfFunctions = 1;
    Export->NumberOfNames = 1;
    Export->AddressOfFunctions = BOUND_EXPORT_RVA + (ULONG)((PUCHAR)Functions - (PUCHAR)Export);
    Export->AddressOfNames = BOUND_EXPORT_RVA + (ULONG)((PUCHAR)Names - (PUCHAR)Export);
    Export->AddressOfNameOrdinals = BOUND_EXPORT_RVA + (ULONG)((PUCHAR)Ordinals - (PUCHAR)Export);
    Functions[0] = BOUND_FUNCTION_RVA;
    Names[0] = BOUND_HINT_NAME_RVA;
    Ordinals[0] = 0;
    strcpy((PCHAR)Image->Bytes + BOUND_NAME_RVA, DllName);
    strcpy((PCHAR)Image->Bytes + BOUND_HINT_NAME_RVA, BoundExportName);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = BOUND_EXPORT_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size = 0x100;
}

static
VOID
BuildImporter(
    _Out_ PBOUND_IMAGE Image,
    _In_ PCSTR ExporterName,
    _In_ ULONG_PTR BoundAddress)
{
    PIMAGE_NT_HEADERS Nt = InitImage(Image, 0, IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT, 0x5A5A5678);
    PIMAGE_IMPORT_DESCRIPTOR Import = (PIMAGE_IMPORT_DESCRIPTOR)(Image->Bytes + BOUND_IMPORT_RVA);
    PIMAGE_THUNK_DATA Int = (PIMAGE_THUNK_DATA)(Image->Bytes + BOUND_INT_RVA);
    PIMAGE_THUNK_DATA Iat = (PIMAGE_THUNK_DATA)(Image->Bytes + BOUND_IAT_RVA);
    PIMAGE_BOUND_IMPORT_DESCRIPTOR Bound = (PIMAGE_BOUND_IMPORT_DESCRIPTOR)(Image->Bytes + BOUND_DIRECTORY_OFFSET);

    Nt->OptionalHeader.ImageBase = 0x10000000;
    Import->OriginalFirstThunk = BOUND_INT_RVA;
    Import->TimeDateStamp = MAXULONG;
    Import->ForwarderChain = MAXULONG;
    Import->Name = BOUND_NAME_RVA;
    Import->FirstThunk = BOUND_IAT_RVA;
    Int[0].u1.AddressOfData = BOUND_HINT_NAME_RVA;
    Iat[0].u1.Function = BoundAddress;
    strcpy((PCHAR)Image->Bytes + BOUND_NAME_RVA, ExporterName);
    strcpy((PCHAR)Image->Bytes + BOUND_HINT_NAME_RVA + sizeof(USHORT), BoundExportName);
    Bound[0].TimeDateStamp = BOUND_TIMESTAMP;
    Bound[0].OffsetModuleName = 2 * sizeof(*Bound);
    strcpy((PCHAR)(Bound + 2), ExporterName);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = BOUND_IMPORT_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = 2 * sizeof(*Import);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress = BOUND_IAT_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].Size = 2 * sizeof(*Iat);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].VirtualAddress = BOUND_DIRECTORY_OFFSET;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].Size = 2 * sizeof(*Bound) + 16;
}

static
BOOL
WriteImage(
    _In_ PCWSTR Path,
    _In_ PBOUND_IMAGE Image)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Image->Bytes, sizeof(Image->Bytes), &Written, NULL) && Written == sizeof(Image->Bytes);
    CloseHandle(File);
    return Result;
}

static
VOID
CheckBoundImport(
    _In_ PCWSTR ExporterPath,
    _In_ PCWSTR ImporterPath,
    _In_ PCSTR ExporterName,
    _In_ ULONG_PTR ExporterBase,
    _In_ BOOLEAN Relocated)
{
    HMODULE Exporter, Importer;
    PVOID Expected;

    Exporter = LoadLibraryW(ExporterPath);
    ok(Exporter != NULL, "Loading %ls failed with %lu\n", ExporterPath, GetLastError());
    if (Exporter == NULL)
        return;

    if (Relocated)
    {
        ok((ULONG_PTR)Exporter != ExporterBase, "%hs stayed at its preferred base %p\n", ExporterName, Exporter);
    }
    else if ((ULONG_PTR)Exporter != ExporterBase)
    {
        skip("%hs was not mapped at its preferred base %p\n", ExporterName, (PVOID)ExporterBase);
        FreeLibrary(Exporter);
        return;
    }

    Expected = GetProcAddress(Exporter, BoundExportName);
    ok_ptr(Expected, (PUCHAR)Exporter + BOUND_FUNCTION_RVA);

    Importer = LoadLibraryExW(ImporterPath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    ok(Importer != NULL, "Loading %ls failed with %lu\n", ImporterPath, GetLastError());
    if (Importer != NULL)
    {
        ok_ptr((PVOID)((PIMAGE_THUNK_DATA)((PUCHAR)Importer + BOUND_IAT_RVA))->u1.Function, Expected);
        FreeLibrary(Importer);
    }

    FreeLibrary(Exporter);
}

static
VOID
TestBoundImport(
    _In_ PCWSTR Directory,
    _In_ PCSTR ExporterName,
    _In_ ULONG_PTR ExporterBase,
    _In_ USHORT DllCharacteristics,
    _In_ BOOLEAN Relocated)
{
    static BOUND_IMAGE Image;
    WCHAR ExporterPath[MAX_PATH], ImporterPath[MAX_PATH];
    BOOL Written;

    _snwprintf(ExporterPath, ARRAYSIZE(ExporterPath), L"%ls\\%hs", Directory, ExporterName);
    _snwprintf(ImporterPath, ARRAYSIZE(ImporterPath), L"%ls\\imp_%hs", Directory, ExporterName);

    BuildExporter(&Image, ExporterBase, DllCharacteristics, ExporterName);
    Written = WriteImage(ExporterPath, &Image);
    ok(Written, "Writing %ls failed with %lu\n", ExporterPath, GetLastError());
    BuildImporter(&Image, ExporterName, ExporterBase + BOUND_STALE_OFFSET);
    Written = Written && WriteImage(ImporterPath, &Image);
    ok(Written, "Writing %ls failed with %lu\n", ImporterPath, GetLastError());

    if (Written)
        CheckBoundImport(ExporterPath, ImporterPath, ExporterName, ExporterBase, Relocated);

    DeleteFileW(ImporterPath);
    DeleteFileW(ExporterPath);
}

static
PVOID
ReserveLowRegion(VOID)
{
    ULONG_PTR Candidate;
    PVOID Region;

    for (Candidate = 0x10000000; Candidate < 0x80000000; Candidate += 0x01000000)
    {
        Region = VirtualAlloc((PVOID)Candidate, BOUND_IMAGE_SIZE, MEM_RESERVE, PAGE_NOACCESS);
        if (Region == (PVOID)Candidate)
            return Region;
        if (Region != NULL)
            VirtualFree(Region, 0, MEM_RELEASE);
    }
    return NULL;
}

START_TEST(LdrBoundImports)
{
    WCHAR Directory[MAX_PATH];
    DWORD Length;
    PVOID Region;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    ok(Length != 0 && Length < ARRAYSIZE(Directory), "GetTempPathW failed with %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Directory))
        return;
    if (Directory[Length - 1] == L'\\')
        Directory[Length - 1] = UNICODE_NULL;

    Region = ReserveLowRegion();
    ok(Region != NULL, "No free region below 2 GB\n");
    if (Region != NULL)
    {
        TestBoundImport(Directory, "ldrbnddyn.dll", (ULONG_PTR)Region,
                        IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT, TRUE);
        TestBoundImport(Directory, "ldrbndfix.dll", (ULONG_PTR)Region, 0, TRUE);
        VirtualFree(Region, 0, MEM_RELEASE);
        TestBoundImport(Directory, "ldrbndbase.dll", (ULONG_PTR)Region, 0, FALSE);
    }
}
