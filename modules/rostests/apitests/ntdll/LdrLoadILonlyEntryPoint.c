/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which entry point runs when a PE32 IL-only DLL loads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define IMAGE_BYTES        0x800
#define TEXT_RAW           0x200
#define RDATA_RAW          0x400
#define RELOC_RAW          0x600
#define TEXT_RVA           0x1000
#define RDATA_RVA          0x2000
#define RELOC_RVA          0x3000
#define RELOC_BYTES        0xC
#define IMPORT_OFFSET      0x60

static const struct
{
    PCWSTR Name;
    ULONG CorFlags;
    BOOLEAN HasCorHeader;
    BOOLEAN HasImport;
    DWORD Error32;
    DWORD Error64;
}
Cases[] =
{
    { L"ilentry_ilonly.dll",   COMIMAGE_FLAGS_ILONLY,                                    TRUE,  FALSE, ERROR_SUCCESS,         ERROR_SUCCESS },
    { L"ilentry_x86.dll",      COMIMAGE_FLAGS_ILONLY | COMIMAGE_FLAGS_32BITREQUIRED,     TRUE,  FALSE, ERROR_SUCCESS,         ERROR_BAD_EXE_FORMAT },
    { L"ilentry_nativeep.dll", COMIMAGE_FLAGS_ILONLY | COMIMAGE_FLAGS_NATIVE_ENTRYPOINT, TRUE,  FALSE, ERROR_SUCCESS,         ERROR_SUCCESS },
    { L"ilentry_import.dll",   COMIMAGE_FLAGS_ILONLY,                                    TRUE,  TRUE,  ERROR_SUCCESS,         ERROR_SUCCESS },
    { L"ilentry_mixed.dll",    0,                                                        TRUE,  FALSE, ERROR_DLL_INIT_FAILED, ERROR_BAD_EXE_FORMAT },
    { L"ilentry_native.dll",   0,                                                        FALSE, FALSE, ERROR_DLL_INIT_FAILED, ERROR_BAD_EXE_FORMAT },
    { L"ilentry_nativeimp.dll", 0,                                                       FALSE, TRUE,  ERROR_MOD_NOT_FOUND,   ERROR_BAD_EXE_FORMAT },
};

static
BOOLEAN
WriteImage(
    _In_ PCWSTR FileName,
    _In_ ULONG CorFlags,
    _In_ BOOLEAN HasCorHeader,
    _In_ BOOLEAN HasImport)
{
    ULONG Storage[IMAGE_BYTES / sizeof(ULONG)];
    BYTE *Image = (BYTE *)Storage;
    PIMAGE_DOS_HEADER DosHeader;
    PIMAGE_NT_HEADERS32 NtHeaders;
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_COR20_HEADER CorHeader;
    PIMAGE_BASE_RELOCATION Relocation;
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PULONG Thunks;
    HANDLE File;
    DWORD Written;
    BOOL WrittenOk;

    memset(Storage, 0, sizeof(Storage));

    DosHeader = (PIMAGE_DOS_HEADER)Image;
    DosHeader->e_magic = IMAGE_DOS_SIGNATURE;
    DosHeader->e_lfanew = 0x40;
    NtHeaders = (PIMAGE_NT_HEADERS32)(Image + DosHeader->e_lfanew);
    NtHeaders->Signature = IMAGE_NT_SIGNATURE;
    NtHeaders->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    NtHeaders->FileHeader.NumberOfSections = 3;
    NtHeaders->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    NtHeaders->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_32BIT_MACHINE | IMAGE_FILE_DLL;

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
    if (HasImport)
    {
        NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = RDATA_RVA + IMPORT_OFFSET;
        NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = 2 * sizeof(IMAGE_IMPORT_DESCRIPTOR);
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

    /* Entry point: xor eax, eax / ret 0Ch, a DllMain that fails if it runs */
    Image[TEXT_RAW] = 0x33;
    Image[TEXT_RAW + 1] = 0xC0;
    Image[TEXT_RAW + 2] = 0xC2;
    Image[TEXT_RAW + 3] = 0x0C;
    Image[TEXT_RAW + 4] = 0x00;

    if (HasCorHeader)
    {
        CorHeader = (PIMAGE_COR20_HEADER)(Image + RDATA_RAW);
        CorHeader->cb = sizeof(IMAGE_COR20_HEADER);
        CorHeader->MajorRuntimeVersion = 2;
        CorHeader->MinorRuntimeVersion = 5;
        CorHeader->Flags = CorFlags;
    }

    if (HasImport)
    {
        /* One import of Missing from ilentry_absent.dll, which does not exist */
        Import = (PIMAGE_IMPORT_DESCRIPTOR)(Image + RDATA_RAW + IMPORT_OFFSET);
        Import->OriginalFirstThunk = RDATA_RVA + 0x90;
        Import->Name = RDATA_RVA + 0xC0;
        Import->FirstThunk = RDATA_RVA + 0xA0;
        Thunks = (PULONG)(Image + RDATA_RAW + 0x90);
        Thunks[0] = RDATA_RVA + 0xB0;
        Thunks = (PULONG)(Image + RDATA_RAW + 0xA0);
        Thunks[0] = RDATA_RVA + 0xB0;
        memcpy(Image + RDATA_RAW + 0xB2, "Missing", sizeof("Missing"));
        memcpy(Image + RDATA_RAW + 0xC0, "ilentry_absent.dll", sizeof("ilentry_absent.dll"));
    }

    Relocation = (PIMAGE_BASE_RELOCATION)(Image + RELOC_RAW);
    Relocation->VirtualAddress = TEXT_RVA;
    Relocation->SizeOfBlock = RELOC_BYTES;

    File = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", FileName, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WrittenOk = WriteFile(File, Image, sizeof(Storage), &Written, NULL);
    ok(WrittenOk && Written == sizeof(Storage), "WriteFile(%ls) wrote %lu of %lu bytes, error %lu\n",
       FileName, Written, (ULONG)sizeof(Storage), GetLastError());
    CloseHandle(File);
    if (WrittenOk && Written == sizeof(Storage))
        return TRUE;
    ok(DeleteFileW(FileName), "DeleteFileW(%ls) failed: %lu\n", FileName, GetLastError());
    return FALSE;
}

START_TEST(LdrLoadILonlyEntryPoint)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HMODULE Module, Mscoree;
    DWORD Error, Expected, Length;
    ULONG i, Attempt;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    ok(Length && Length < ARRAYSIZE(Directory), "GetTempPathW failed: %lu\n", GetLastError());
    if (!Length || Length >= ARRAYSIZE(Directory))
        return;
    for (Attempt = 0; Attempt < 100; Attempt++)
    {
        if (StringCchPrintfW(Directory + Length, ARRAYSIZE(Directory) - Length, L"ilentry_%lu_%lu\\",
                             GetCurrentProcessId(), Attempt) != S_OK)
        {
            ok(0, "The test folder path is too long\n");
            return;
        }
        if (CreateDirectoryW(Directory, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            ok(0, "CreateDirectoryW(%ls) failed: %lu\n", Directory, GetLastError());
            return;
        }
    }
    if (Attempt == 100)
    {
        ok(0, "No free test folder under the temp path\n");
        return;
    }

    Mscoree = GetModuleHandleW(L"mscoree.dll");
    ok(Mscoree == NULL, "mscoree.dll is already loaded at %p\n", Mscoree);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (StringCbCopyW(Path, sizeof(Path), Directory) != S_OK ||
            StringCbCatW(Path, sizeof(Path), Cases[i].Name) != S_OK)
        {
            ok(0, "%ls: path too long\n", Cases[i].Name);
            continue;
        }
        if (!WriteImage(Path, Cases[i].CorFlags, Cases[i].HasCorHeader, Cases[i].HasImport))
            continue;

        Expected = sizeof(PVOID) == sizeof(ULONG) ? Cases[i].Error32 : Cases[i].Error64;
        SetLastError(ERROR_SUCCESS);
        Module = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        Error = Module ? ERROR_SUCCESS : GetLastError();
        ok(Error == Expected, "%ls: LoadLibraryExW gave %p with error %lu, expected error %lu\n",
           Cases[i].Name, Module, Error, Expected);
        ok((Module != NULL) == (Expected == ERROR_SUCCESS), "%ls: LoadLibraryExW gave %p\n", Cases[i].Name, Module);
        if (Mscoree == NULL)
            ok(GetModuleHandleW(L"mscoree.dll") == NULL, "%ls: mscoree.dll was loaded\n", Cases[i].Name);
        else
            skip("%ls: mscoree.dll was loaded before the test\n", Cases[i].Name);
        if (Module)
            FreeLibrary(Module);
        ok(DeleteFileW(Path), "DeleteFileW(%ls) failed: %lu\n", Path, GetLastError());
    }

    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW(%ls) failed: %lu\n", Directory, GetLastError());
}
