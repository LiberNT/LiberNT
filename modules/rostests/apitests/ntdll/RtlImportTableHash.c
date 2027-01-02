/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test RtlComputeImportTableHash
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HEADER_SIZE 0x200
#define SECTION_RVA 0x1000
#define SECTION_SIZE 0x600
#define MAX_MODULES 5
#define MAX_FUNCTIONS 7
#define BY_ORDINAL(n) ((PCSTR)(ULONG_PTR)(n))

typedef struct _MODULE
{
    PCSTR Name;
    PCSTR Functions[MAX_FUNCTIONS];
} MODULE;

typedef struct _MD5_CONTEXT
{
    ULONG State[22];
    UCHAR Digest[16];
} MD5_CONTEXT;

typedef NTSTATUS (NTAPI *PFN_HASH)(HANDLE, PUCHAR, ULONG);
typedef VOID (WINAPI *PFN_MD5INIT)(PVOID);
typedef VOID (WINAPI *PFN_MD5UPDATE)(PVOID, const VOID *, ULONG);
typedef VOID (WINAPI *PFN_MD5FINAL)(PVOID);

static PFN_HASH pHash;
static PFN_MD5INIT pMD5Init;
static PFN_MD5UPDATE pMD5Update;
static PFN_MD5FINAL pMD5Final;

static const struct
{
    PCSTR Name;
    PCSTR Hashed;
    BOOLEAN Narrow;
    BOOLEAN NoNameTable;
    MODULE Modules[MAX_MODULES];
} Images[] =
{
    { "no modules", "" },
    { "sorted functions", "Abc.dllFafbFz", FALSE, FALSE, { { "Abc.dll", { "Fz", "Fa", "fb" } } } },
    { "32-bit", "Abc.dllFaFz", TRUE, FALSE, { { "Abc.dll", { "Fz", "Fa" } } } },
    { "ordinals", "Abc.dllFn", FALSE, FALSE, { { "Abc.dll", { BY_ORDINAL(5), "Fn", BY_ORDINAL(300) } } } },
    { "32-bit ordinals", "Abc.dll", TRUE, FALSE, { { "Abc.dll", { BY_ORDINAL(7) } } } },
    { "no name table", "Abc.dll", FALSE, TRUE, { { "Abc.dll", { "Fz" } } } },
    { "sorted modules", "_.dllxa.dllzB.dllwZ.dlly", FALSE, FALSE,
      { { "_.dll", { "x" } }, { "Z.dll", { "y" } }, { "a.dll", { "z" } }, { "B.dll", { "w" } } } },
    { "no functions", "a.dllb.dllx", FALSE, FALSE, { { "a.dll" }, { "b.dll", { "x" } } } },
    { "a module twice", "a.dllqA.DLLpb.dllr", FALSE, FALSE,
      { { "a.dll", { "q" } }, { "b.dll", { "r" } }, { "A.DLL", { "p" } } } },
    { "the same module", "a.dllbqa.dllp", FALSE, FALSE, { { "a.dll", { "q", "b" } }, { "a.dll", { "p" } } } },
    { "functions that differ in case", "m.dllaaBAbabABzz", FALSE, FALSE,
      { { "m.dll", { "zz", "ab", "AB", "a", "Ab", "aB" } } } },
    { "modules that differ in case", "ab.dll1aB.dll4Ab.dll3AB.dll2", FALSE, FALSE,
      { { "ab.dll", { "1" } }, { "AB.dll", { "2" } }, { "Ab.dll", { "3" } }, { "aB.dll", { "4" } } } },
    { "characters around the letters", "m.dll[x_aZazz\xC9" "b\xE9" "a", FALSE, FALSE,
      { { "m.dll", { "\xE9" "a", "\xC9" "b", "zz", "_a", "Za", "[x" } } } },
};

static UCHAR File[HEADER_SIZE + SECTION_SIZE];
static ULONG Used;

static
ULONG
Add(
    _In_ const VOID *Data,
    _In_ ULONG Size)
{
    ULONG Offset = ALIGN_UP_BY(Used, 8);

    Used = Offset + Size;
    memcpy(File + HEADER_SIZE + Offset, Data, Size);
    return SECTION_RVA + Offset;
}

static
ULONG
AddThunks(
    _In_ const MODULE *Module,
    _In_ BOOLEAN Narrow)
{
    ULONGLONG Thunks[MAX_FUNCTIONS + 1] = { 0 };
    ULONG Narrows[MAX_FUNCTIONS + 1] = { 0 };
    struct { USHORT Hint; CHAR Name[30]; } Import = { 7 };
    ULONG Index;

    for (Index = 0; Index < MAX_FUNCTIONS && Module->Functions[Index]; Index++)
    {
        if ((ULONG_PTR)Module->Functions[Index] <= MAXUSHORT)
        {
            Thunks[Index] = IMAGE_ORDINAL_FLAG64 | (ULONG_PTR)Module->Functions[Index];
            Narrows[Index] = IMAGE_ORDINAL_FLAG32 | (ULONG)(ULONG_PTR)Module->Functions[Index];
            continue;
        }
        strcpy(Import.Name, Module->Functions[Index]);
        Narrows[Index] = Add(&Import, sizeof(Import));
        Thunks[Index] = Narrows[Index];
    }
    return Narrow ? Add(Narrows, (Index + 1) * sizeof(ULONG)) : Add(Thunks, (Index + 1) * sizeof(ULONGLONG));
}

static
VOID
BuildImage(
    _In_ const MODULE *Modules,
    _In_ BOOLEAN Narrow,
    _In_ BOOLEAN NoNameTable)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)File;
    PIMAGE_NT_HEADERS64 Wide64 = (PIMAGE_NT_HEADERS64)(File + sizeof(*Dos));
    PIMAGE_NT_HEADERS32 Narrow32 = (PIMAGE_NT_HEADERS32)Wide64;
    PIMAGE_IMPORT_DESCRIPTOR Imports = (PIMAGE_IMPORT_DESCRIPTOR)(File + HEADER_SIZE);
    IMAGE_DATA_DIRECTORY Directory = { SECTION_RVA, (MAX_MODULES + 1) * sizeof(*Imports) };
    PIMAGE_SECTION_HEADER Section;
    ULONG Index;

    memset(File, 0, sizeof(File));
    Used = Directory.Size;
    for (Index = 0; Index < MAX_MODULES && Modules[Index].Name; Index++)
    {
        Imports[Index].FirstThunk = AddThunks(&Modules[Index], Narrow);
        Imports[Index].OriginalFirstThunk = NoNameTable ? 0 : Imports[Index].FirstThunk;
        Imports[Index].Name = Add(Modules[Index].Name, (ULONG)strlen(Modules[Index].Name) + 1);
    }

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Wide64->Signature = IMAGE_NT_SIGNATURE;
    Wide64->FileHeader.NumberOfSections = 1;
    Wide64->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    if (Narrow)
    {
        Narrow32->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
        Narrow32->FileHeader.SizeOfOptionalHeader = sizeof(Narrow32->OptionalHeader);
        Narrow32->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
        Narrow32->OptionalHeader.SectionAlignment = SECTION_RVA;
        Narrow32->OptionalHeader.FileAlignment = HEADER_SIZE;
        Narrow32->OptionalHeader.SizeOfImage = 2 * SECTION_RVA;
        Narrow32->OptionalHeader.SizeOfHeaders = HEADER_SIZE;
        Narrow32->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
        Narrow32->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = Directory;
        Section = IMAGE_FIRST_SECTION(Narrow32);
    }
    else
    {
        Wide64->FileHeader.Machine = IMAGE_FILE_MACHINE_ARM64;
        Wide64->FileHeader.SizeOfOptionalHeader = sizeof(Wide64->OptionalHeader);
        Wide64->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        Wide64->OptionalHeader.SectionAlignment = SECTION_RVA;
        Wide64->OptionalHeader.FileAlignment = HEADER_SIZE;
        Wide64->OptionalHeader.SizeOfImage = 2 * SECTION_RVA;
        Wide64->OptionalHeader.SizeOfHeaders = HEADER_SIZE;
        Wide64->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
        Wide64->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = Directory;
        Section = IMAGE_FIRST_SECTION(Wide64);
    }
    Section->VirtualAddress = SECTION_RVA;
    Section->Misc.VirtualSize = SECTION_SIZE;
    Section->SizeOfRawData = SECTION_SIZE;
    Section->PointerToRawData = HEADER_SIZE;
}

static
NTSTATUS
HashFile(
    _In_ ULONG Size,
    _In_ ULONG Revision,
    _Out_writes_bytes_(17) PUCHAR Hash)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE Handle;
    NTSTATUS Status;
    DWORD Written;

    memset(Hash, 0xCC, 17);
    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    GetTempFileNameW(Directory, L"lnt", 0, Path);
    Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Creating %S failed: %lu\n", Path, GetLastError());
    ok(WriteFile(Handle, File, Size, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    Status = pHash(Handle, Hash, Revision);
    CloseHandle(Handle);
    ok(Hash[16] == 0xCC, "Byte 16 is %x\n", Hash[16]);
    return Status;
}

START_TEST(RtlImportTableHash)
{
    static const MODULE One[MAX_MODULES] = { { "a.dll", { "x" } } };
    static UCHAR Untouched[16];
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    MD5_CONTEXT Context;
    UCHAR Hash[17];
    NTSTATUS Status;
    ULONG Index;

    pHash = (PFN_HASH)GetProcAddress(Ntdll, "RtlComputeImportTableHash");
    pMD5Init = (PFN_MD5INIT)GetProcAddress(Ntdll, "MD5Init");
    pMD5Update = (PFN_MD5UPDATE)GetProcAddress(Ntdll, "MD5Update");
    pMD5Final = (PFN_MD5FINAL)GetProcAddress(Ntdll, "MD5Final");
    ok(pHash && pMD5Init && pMD5Update && pMD5Final, "A function is missing\n");
    if (!pHash || !pMD5Init || !pMD5Update || !pMD5Final)
        return;
    memset(Untouched, 0xCC, sizeof(Untouched));

    for (Index = 0; Index < RTL_NUMBER_OF(Images); Index++)
    {
        memset(&Context, 0, sizeof(Context));
        pMD5Init(&Context);
        pMD5Update(&Context, Images[Index].Hashed, (ULONG)strlen(Images[Index].Hashed));
        pMD5Final(&Context);

        BuildImage(Images[Index].Modules, Images[Index].Narrow, Images[Index].NoNameTable);
        Status = HashFile(sizeof(File), 1, Hash);
        ok(Status == STATUS_SUCCESS, "%s: status %lx\n", Images[Index].Name, Status);
        ok(!memcmp(Hash, Context.Digest, 16), "%s: wrong hash\n", Images[Index].Name);
    }

    BuildImage(One, FALSE, FALSE);
    for (Index = 0; Index < 4; Index++)
    {
        Status = HashFile(sizeof(File), Index, Hash);
        ok(Status == (Index == 1 ? STATUS_SUCCESS : STATUS_UNKNOWN_REVISION), "Revision %lu: status %lx\n", Index, Status);
        ok(!memcmp(Hash, Untouched, 16) == (Index != 1), "Revision %lu: wrong use of the buffer\n", Index);
    }
    ok_ntstatus(pHash(UlongToHandle(0x1234), Hash, 0), STATUS_UNKNOWN_REVISION);
    ok_ntstatus(pHash(UlongToHandle(0x1234), Hash, 1), STATUS_INVALID_HANDLE);
    ok_ntstatus(HashFile(0, 1, Hash), STATUS_INVALID_HANDLE);
    ok_ntstatus(HashFile(0x30, 1, Hash), STATUS_RESOURCE_DATA_NOT_FOUND);
    ((PIMAGE_NT_HEADERS)(File + sizeof(IMAGE_DOS_HEADER)))->Signature = 0;
    ok_ntstatus(HashFile(sizeof(File), 1, Hash), STATUS_RESOURCE_DATA_NOT_FOUND);
}
