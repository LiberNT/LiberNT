/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up a function entry of an image through an indirect .pdata entry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TEXT_RVA     0x1000
#define PDATA_RVA    0x2000
#define XDATA_RVA    0x3000
#define PRIMARY_RVA  0x1000
#define FRAGMENT_RVA 0x1010
#define IMAGE_SIZE   0x4000

static BOOL
WriteTestImage(PCWSTR Path)
{
    static BYTE Image[0x800];
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Image;
    PIMAGE_NT_HEADERS64 Nt = (PIMAGE_NT_HEADERS64)(Image + 0x80);
    PIMAGE_SECTION_HEADER Sections;
    PRUNTIME_FUNCTION Pdata = (PRUNTIME_FUNCTION)(Image + 0x400);
    HANDLE File;
    DWORD Written;
    BOOL Ok;

    ZeroMemory(Image, sizeof(Image));
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Nt->FileHeader.NumberOfSections = 3;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER64);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Nt->OptionalHeader.ImageBase = 0x10000000;
    Nt->OptionalHeader.SectionAlignment = 0x1000;
    Nt->OptionalHeader.FileAlignment = 0x200;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 6;
    Nt->OptionalHeader.MajorSubsystemVersion = 6;
    Nt->OptionalHeader.SizeOfImage = IMAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeaders = 0x200;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Nt->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Nt->OptionalHeader.SizeOfStackReserve = 0x100000;
    Nt->OptionalHeader.SizeOfStackCommit = 0x1000;
    Nt->OptionalHeader.SizeOfHeapReserve = 0x100000;
    Nt->OptionalHeader.SizeOfHeapCommit = 0x1000;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].VirtualAddress = PDATA_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].Size = 2 * sizeof(RUNTIME_FUNCTION);

    Sections = IMAGE_FIRST_SECTION(Nt);
    memcpy(Sections[0].Name, ".text", 5);
    Sections[0].Misc.VirtualSize = 0x20;
    Sections[0].VirtualAddress = TEXT_RVA;
    Sections[0].SizeOfRawData = 0x200;
    Sections[0].PointerToRawData = 0x200;
    Sections[0].Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
    memcpy(Sections[1].Name, ".pdata", 6);
    Sections[1].Misc.VirtualSize = 2 * sizeof(RUNTIME_FUNCTION);
    Sections[1].VirtualAddress = PDATA_RVA;
    Sections[1].SizeOfRawData = 0x200;
    Sections[1].PointerToRawData = 0x400;
    Sections[1].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    memcpy(Sections[2].Name, ".xdata", 6);
    Sections[2].Misc.VirtualSize = 4;
    Sections[2].VirtualAddress = XDATA_RVA;
    Sections[2].SizeOfRawData = 0x200;
    Sections[2].PointerToRawData = 0x600;
    Sections[2].Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;

    Image[0x200] = 0xC3;
    Image[0x210] = 0xC3;
    Pdata[0].BeginAddress = PRIMARY_RVA;
    Pdata[0].EndAddress = PRIMARY_RVA + 1;
    Pdata[0].UnwindData = XDATA_RVA;
    Pdata[1].BeginAddress = FRAGMENT_RVA;
    Pdata[1].EndAddress = FRAGMENT_RVA + 1;
    Pdata[1].UnwindData = PDATA_RVA | RUNTIME_FUNCTION_INDIRECT;
    Image[0x600] = 1;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Image, sizeof(Image), &Written, NULL) && Written == sizeof(Image);
    CloseHandle(File);
    return Ok;
}

START_TEST(RtlLookupFunctionEntryIndirect)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    PRUNTIME_FUNCTION Entry;
    DWORD64 ImageBase;
    HMODULE Module;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"rfi", 0, Path);
    ok(WriteTestImage(Path), "writing the test image failed with %lu\n", GetLastError());
    Module = LoadLibraryW(Path);
    ok(Module != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (!Module)
    {
        DeleteFileW(Path);
        return;
    }

    ImageBase = 0;
    Entry = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)Module + PRIMARY_RVA, &ImageBase, NULL);
    ok(Entry == (PRUNTIME_FUNCTION)((PBYTE)Module + PDATA_RVA), "primary entry %p, expected %p\n",
       Entry, (PBYTE)Module + PDATA_RVA);
    ok(ImageBase == (DWORD64)(ULONG_PTR)Module, "image base %I64x, expected %p\n", ImageBase, Module);

    ImageBase = 0;
    Entry = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)Module + FRAGMENT_RVA, &ImageBase, NULL);
    ok(Entry == (PRUNTIME_FUNCTION)((PBYTE)Module + PDATA_RVA), "indirect entry resolved to %p, expected %p\n",
       Entry, (PBYTE)Module + PDATA_RVA);
    ok(ImageBase == (DWORD64)(ULONG_PTR)Module, "image base %I64x, expected %p\n", ImageBase, Module);
    if (Entry)
    {
        static DWORD64 Stack[4] = {0, 0x1122334455667788ULL, 0, 0};
        CONTEXT Context;
        PVOID HandlerData = NULL;
        DWORD64 Establisher = 0;

        ok(Entry->UnwindData == XDATA_RVA, "unwind data %lx, expected %x\n", Entry->UnwindData, XDATA_RVA);

        ZeroMemory(&Context, sizeof(Context));
        Context.ContextFlags = CONTEXT_FULL;
        Context.Rip = (DWORD64)(ULONG_PTR)Module + FRAGMENT_RVA;
        Context.Rsp = (DWORD64)(ULONG_PTR)&Stack[1];
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ImageBase, Context.Rip, Entry, &Context, &HandlerData, &Establisher, NULL);
        ok(Context.Rip == Stack[1], "fragment unwound to rip %I64x, expected %I64x\n", Context.Rip, Stack[1]);
        ok(Context.Rsp == (DWORD64)(ULONG_PTR)&Stack[2], "fragment unwound to rsp %I64x, expected %p\n", Context.Rsp, &Stack[2]);
        ok(Establisher == (DWORD64)(ULONG_PTR)&Stack[1], "establisher frame %I64x, expected %p\n", Establisher, &Stack[1]);
    }

    FreeLibrary(Module);
    DeleteFileW(Path);
}
