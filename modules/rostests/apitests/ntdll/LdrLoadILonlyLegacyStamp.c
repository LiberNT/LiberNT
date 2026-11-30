/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test loading PE32 IL-only images into a 64-bit process whatever runtime version stamps them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

/* A minimal PE32 DLL: .text with a code entry point, .rdata with a COR header, .reloc */
#define IMAGE_BYTES        0x800
#define TEXT_RAW           0x200
#define RDATA_RAW          0x400
#define RELOC_RAW          0x600
#define TEXT_RVA           0x1000
#define RDATA_RVA          0x2000
#define RELOC_RVA          0x3000
#define RELOC_BYTES        0xC

static const struct
{
    PCWSTR Name;
    USHORT MinorRuntimeVersion;
    ULONG CorFlags;
    BOOLEAN HasCorHeader;
    BOOLEAN LoadsIn64Bit;    /* expected result of LoadLibraryExW in a 64-bit process */
    BOOLEAN LoadsIn32Bit;    /* expected in a 32-bit process; FALSE means no expectation */
}
Cases[] =
{
    /* Runtime 2.0, ILONLY: the kernel reports no ComPlus flag for this stamp */
    { L"ironly_20.dll",     0, COMIMAGE_FLAGS_ILONLY,                                   TRUE,  TRUE,  TRUE  },
    /* Runtime 2.5, ILONLY: the kernel reports ComPlusNativeReady */
    { L"ironly_25.dll",     5, COMIMAGE_FLAGS_ILONLY,                                   TRUE,  TRUE,  TRUE  },
    /* Runtime 2.5, ILONLY|32BITREQUIRED: needs a 32-bit process */
    { L"ironly_25_x86.dll", 5, COMIMAGE_FLAGS_ILONLY | COMIMAGE_FLAGS_32BITREQUIRED,    TRUE,  FALSE, FALSE },
    /* No COR header: a native x86 DLL */
    { L"native_x86.dll",    0, 0,                                                       FALSE, FALSE, TRUE  },
};

static
BOOLEAN
WriteImage(
    _In_ PCWSTR FileName,
    _In_ USHORT MinorRuntimeVersion,
    _In_ ULONG CorFlags,
    _In_ BOOLEAN HasCorHeader)
{
    ULONG Storage[IMAGE_BYTES / sizeof(ULONG)];
    BYTE *Image = (BYTE *)Storage;
    PIMAGE_DOS_HEADER DosHeader;
    PIMAGE_NT_HEADERS32 NtHeaders;
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_COR20_HEADER CorHeader;
    PIMAGE_BASE_RELOCATION Relocation;
    HANDLE File;
    DWORD Written;
    BOOL WrittenOk;

    memset(Storage, 0, sizeof(Storage));

    /* DOS header, then the PE headers at offset 0x40 */
    DosHeader = (PIMAGE_DOS_HEADER)Image;
    DosHeader->e_magic = IMAGE_DOS_SIGNATURE;
    DosHeader->e_lfanew = 0x40;
    NtHeaders = (PIMAGE_NT_HEADERS32)(Image + DosHeader->e_lfanew);
    NtHeaders->Signature = IMAGE_NT_SIGNATURE;
    NtHeaders->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    NtHeaders->FileHeader.NumberOfSections = 3;
    NtHeaders->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    NtHeaders->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_32BIT_MACHINE | IMAGE_FILE_DLL;

    /* SizeOfCode and an entry point in an executable section: the kernel reports ImageContainsCode */
    NtHeaders->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    NtHeaders->OptionalHeader.SizeOfCode = 0x200;
    NtHeaders->OptionalHeader.SizeOfInitializedData = 0x400;
    NtHeaders->OptionalHeader.AddressOfEntryPoint = TEXT_RVA;
    NtHeaders->OptionalHeader.BaseOfCode = TEXT_RVA;
    NtHeaders->OptionalHeader.BaseOfData = RDATA_RVA;
    NtHeaders->OptionalHeader.ImageBase = 0x10000000;
    NtHeaders->OptionalHeader.SectionAlignment = 0x1000;
    NtHeaders->OptionalHeader.FileAlignment = 0x200;
    NtHeaders->OptionalHeader.MajorOperatingSystemVersion = 4;
    NtHeaders->OptionalHeader.MajorSubsystemVersion = 4;
    NtHeaders->OptionalHeader.SizeOfImage = RELOC_RVA + 0x1000;
    NtHeaders->OptionalHeader.SizeOfHeaders = TEXT_RAW;
    NtHeaders->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    NtHeaders->OptionalHeader.SizeOfStackReserve = 0x100000;
    NtHeaders->OptionalHeader.SizeOfStackCommit = 0x1000;
    NtHeaders->OptionalHeader.SizeOfHeapReserve = 0x100000;
    NtHeaders->OptionalHeader.SizeOfHeapCommit = 0x1000;
    NtHeaders->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = RELOC_RVA;
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = RELOC_BYTES;
    if (HasCorHeader)
    {
        NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress = RDATA_RVA;
        NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].Size = sizeof(IMAGE_COR20_HEADER);
    }

    Section = IMAGE_FIRST_SECTION(NtHeaders);
    memcpy(Section[0].Name, ".text", 6);
    Section[0].Misc.VirtualSize = 0x10;
    Section[0].VirtualAddress = TEXT_RVA;
    Section[0].SizeOfRawData = 0x200;
    Section[0].PointerToRawData = TEXT_RAW;
    Section[0].Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
    memcpy(Section[1].Name, ".rdata", 7);
    Section[1].Misc.VirtualSize = 0x200;
    Section[1].VirtualAddress = RDATA_RVA;
    Section[1].SizeOfRawData = 0x200;
    Section[1].PointerToRawData = RDATA_RAW;
    Section[1].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    memcpy(Section[2].Name, ".reloc", 7);
    Section[2].Misc.VirtualSize = RELOC_BYTES;
    Section[2].VirtualAddress = RELOC_RVA;
    Section[2].SizeOfRawData = 0x200;
    Section[2].PointerToRawData = RELOC_RAW;
    Section[2].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_DISCARDABLE | IMAGE_SCN_MEM_READ;

    /* Entry point: mov eax, 1 / ret, a DllMain that succeeds when the image runs as native x86 code */
    Image[TEXT_RAW] = 0xB8;
    Image[TEXT_RAW + 1] = 0x01;
    Image[TEXT_RAW + 5] = 0xC3;

    if (HasCorHeader)
    {
        CorHeader = (PIMAGE_COR20_HEADER)(Image + RDATA_RAW);
        CorHeader->cb = sizeof(IMAGE_COR20_HEADER);
        CorHeader->MajorRuntimeVersion = 2;
        CorHeader->MinorRuntimeVersion = MinorRuntimeVersion;
        CorHeader->Flags = CorFlags;
    }

    /* One block with two padding entries, so the image can load away from its base */
    Relocation = (PIMAGE_BASE_RELOCATION)(Image + RELOC_RAW);
    Relocation->VirtualAddress = TEXT_RVA;
    Relocation->SizeOfBlock = RELOC_BYTES;

    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", FileName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WrittenOk = WriteFile(File, Image, sizeof(Storage), &Written, NULL);
    ok(WrittenOk && Written == sizeof(Storage), "WriteFile(%ls) wrote %lu of %lu bytes, error %lu\n",
       FileName, Written, (ULONG)sizeof(Storage), GetLastError());
    CloseHandle(File);
    return WrittenOk && Written == sizeof(Storage);
}

START_TEST(LdrLoadILonlyLegacyStamp)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HMODULE Module;
    DWORD Error, Length;
    ULONG i;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    ok(Length && Length < ARRAYSIZE(Directory), "GetTempPathW failed: %lu\n", GetLastError());
    if (!Length || Length >= ARRAYSIZE(Directory))
        return;

    trace("%u-bit process\n", (UINT)(sizeof(PVOID) * 8));

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (StringCbCopyW(Path, sizeof(Path), Directory) != S_OK ||
            StringCbCatW(Path, sizeof(Path), Cases[i].Name) != S_OK)
        {
            ok(0, "%ls: path too long\n", Cases[i].Name);
            continue;
        }
        if (!WriteImage(Path, Cases[i].MinorRuntimeVersion, Cases[i].CorFlags, Cases[i].HasCorHeader))
            continue;

        Module = NULL;
        Error = ERROR_SUCCESS;
#ifdef _WIN64
        SetLastError(ERROR_SUCCESS);
        Module = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        Error = GetLastError();
        if (Cases[i].LoadsIn64Bit)
        {
            ok(Module != NULL, "%ls: LoadLibraryExW failed: %lu\n", Cases[i].Name, Error);
        }
        else
        {
            ok(Module == NULL && Error == ERROR_BAD_EXE_FORMAT,
               "%ls: LoadLibraryExW returned %p with error %lu, expected failure with error %lu\n",
               Cases[i].Name, Module, Error, (DWORD)ERROR_BAD_EXE_FORMAT);
        }
#else
        if (Cases[i].LoadsIn32Bit)
        {
            SetLastError(ERROR_SUCCESS);
            Module = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
            Error = GetLastError();
            ok(Module != NULL, "%ls: LoadLibraryExW failed: %lu\n", Cases[i].Name, Error);
        }
        else
        {
            skip("%ls: no expectation for a 32BITREQUIRED IL-only image in a 32-bit process\n", Cases[i].Name);
        }
#endif
        if (Module)
            FreeLibrary(Module);
        DeleteFileW(Path);
    }
}
