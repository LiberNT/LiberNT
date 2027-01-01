/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     File attributes of the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/sdbfileattr.c"
#include <pseh/pseh2.h>
#include <sys/mman.h>
#include "hostcheck.h"

#define ATTRIBUTE_COUNT 41
#define PAGE 4096
#define FILE_PAGES 2
#define SECTION_RVA 0x1000
#define SECTION_OFFSET 0x200
#define SECTION_SIZE 0x200

ULONG g_ShimDebugLevel;

static PBYTE FileEnd;
static PBYTE File;
static SIZE_T FileSize;
static BOOL FileMissing;
static BOOL HasVersion;
static LONG Mapped;
static LONG Allocations;
static LONG AllocationsUntilFailure;
static BOOL AllocationFailed;

BOOL WINAPIV ShimDbgPrint(SHIM_LOG_LEVEL Level, PCSTR FunctionName, PCSTR Format, ...) { return TRUE; }

LPVOID SdbpAlloc(SIZE_T size)
{
    if (AllocationsUntilFailure && !--AllocationsUntilFailure)
    {
        AllocationFailed = TRUE;
        return NULL;
    }
    ++Allocations;
    return calloc(1, size);
}

void SdbpFree(LPVOID mem)
{
    --Allocations;
    free(mem);
}

PWSTR SdbpStrDup(LPCWSTR string)
{
    PWSTR Copy = SdbpAlloc((wcslen(string) + 1) * sizeof(WCHAR));

    if (Copy)
        wcscpy(Copy, string);
    return Copy;
}

BOOL WINAPI SdbpOpenMemMappedFile(LPCWSTR path, PMEMMAPPED mapping)
{
    memset(mapping, 0, sizeof(*mapping));
    if (FileMissing)
        return FALSE;
    mapping->view = FileSize ? File : NULL;
    mapping->size = mapping->mapped_size = FileSize;
    ++Mapped;
    return TRUE;
}

void WINAPI SdbpCloseMemMappedFile(PMEMMAPPED mapping) { --Mapped; }

ULONG NTAPI RtlComputeCrc32(ULONG Initial, const UCHAR *Data, ULONG Length) { return 0x1234; }

PVOID NTAPI RtlImageDirectoryEntryToData(PVOID Base, BOOLEAN MappedAsImage, USHORT Entry, PULONG Size)
{
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)((PBYTE)Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    ULONG Address = Headers->OptionalHeader.DataDirectory[Entry].VirtualAddress;

    *Size = Headers->OptionalHeader.DataDirectory[Entry].Size;
    return Address ? (PBYTE)Base + Address - SECTION_RVA + SECTION_OFFSET : NULL;
}

PVOID NTAPI RtlImageRvaToVa(PIMAGE_NT_HEADERS Headers, PVOID Base, ULONG Rva, PIMAGE_SECTION_HEADER *Section)
{
    return Rva >= SECTION_RVA ? (PBYTE)Base + Rva - SECTION_RVA + SECTION_OFFSET : NULL;
}

DWORD WINAPI GetFileVersionInfoSizeW(LPCWSTR Name, LPDWORD Handle) { return HasVersion ? 64 : 0; }
BOOL WINAPI GetFileVersionInfoW(LPCWSTR Name, DWORD Handle, DWORD Size, LPVOID Data) { return TRUE; }

BOOL WINAPI VerQueryValueW(LPCVOID Block, LPCWSTR Name, LPVOID *Value, PUINT Size)
{
    static const WORD Translation[2] = { 0x409, 1200 };
    static VS_FIXEDFILEINFO Fixed = { VS_FFI_SIGNATURE, 0, 0x10002, 0x30004, 0x50006, 0x70008, 0, 0, 5, 6 };
    static const struct { PCWSTR Name, Value; } Strings[] =
    {
        { L"\\StringFileInfo\\040904b0\\ProductName", L"Product" },
        { L"\\StringFileInfo\\040904b0\\ProductVersion", L"5.6" },
        { L"\\StringFileInfo\\040904b0\\FileVersion", L"1.2" },
        { L"\\StringFileInfo\\040904b0\\FileDescription", L"Description" },
        { L"\\StringFileInfo\\040904b0\\CompanyName", L"Company" },
        { L"\\StringFileInfo\\040904b0\\OriginalFilename", L"original.exe" },
        { L"\\StringFileInfo\\040904b0\\InternalName", L"internal" },
        { L"\\StringFileInfo\\040904b0\\LegalCopyright", L"Copyright" },
    };

    if (!wcscmp(Name, L"\\"))
    {
        *Value = &Fixed;
        *Size = sizeof(Fixed);
        return TRUE;
    }
    if (!wcscmp(Name, L"\\VarFileInfo\\Translation"))
    {
        *Value = (PVOID)Translation;
        *Size = sizeof(Translation);
        return TRUE;
    }
    for (ULONG n = 0; n < ARRAYSIZE(Strings); ++n)
    {
        if (!wcscmp(Name, Strings[n].Name))
        {
            *Value = (PVOID)Strings[n].Value;
            *Size = (UINT)wcslen(Strings[n].Value) + 1;
            return TRUE;
        }
    }
    return FALSE;
}

static void NewFile(SIZE_T Size)
{
    FileSize = Size;
    File = FileEnd - Size;
    memset(FileEnd - FILE_PAGES * PAGE, 0, FILE_PAGES * PAGE);
}

static PIMAGE_EXPORT_DIRECTORY BuildPe(ULONG NameOffset)
{
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS Nt;
    PIMAGE_EXPORT_DIRECTORY Export;

    NewFile(SECTION_OFFSET + SECTION_SIZE);
    Dos = (PIMAGE_DOS_HEADER)File;
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt = (PIMAGE_NT_HEADERS)(File + 0x80);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    Nt->FileHeader.TimeDateStamp = 77;
    Nt->OptionalHeader.SizeOfImage = 0x2000;
    Nt->OptionalHeader.CheckSum = 88;
    Nt->OptionalHeader.MajorImageVersion = 3;
    Nt->OptionalHeader.MinorImageVersion = 4;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = SECTION_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size = sizeof(*Export);
    Export = (PIMAGE_EXPORT_DIRECTORY)(File + SECTION_OFFSET);
    Export->Name = SECTION_RVA + NameOffset;
    return Export;
}

static PBYTE BuildNe(SIZE_T Size, LONG Description, WORD ModuleName)
{
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_OS2_HEADER Os2;

    NewFile(Size);
    Dos = (PIMAGE_DOS_HEADER)File;
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x40;
    Os2 = (PIMAGE_OS2_HEADER)(File + 0x40);
    Os2->ne_magic = IMAGE_OS2_SIGNATURE;
    Os2->ne_nrestab = Description;
    Os2->ne_restab = ModuleName;
    return File;
}

static BOOL Get(PCSTR What, PATTRINFO *Attributes, PDWORD Count)
{
    BOOL Result = FALSE;
    BOOL Fault = FALSE;

    *Attributes = (PATTRINFO)0xdead;
    *Count = 333;
    _SEH2_TRY
    {
        Result = SdbGetFileAttributes(L"C:\\app\\test.exe", Attributes, Count);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;

    HOST_CHECK_MSG(!Fault, "%s: memory fault", What);
    if (Fault)
    {
        Mapped = Allocations = 0;
        return FALSE;
    }
    HOST_CHECK_MSG(Mapped == 0, "%s: %d files still mapped", What, Mapped);
    HOST_CHECK_MSG(!Result == (*Attributes == NULL) && *Count == (Result ? ATTRIBUTE_COUNT : 0),
                   "%s: result %d, attributes %p, count %u", What, Result, *Attributes, *Count);
    if (!Result)
        HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    return Result;
}

static void Release(PCSTR What, PATTRINFO Attributes)
{
    HOST_CHECK(SdbFreeFileAttributes(Attributes));
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    Allocations = 0;
}

static PATTRINFO Find(PATTRINFO Attributes, TAG Tag)
{
    for (ULONG n = 0; n < ATTRIBUTE_COUNT; ++n)
        if (Attributes[n].type == Tag)
            return Attributes[n].flags == ATTRIBUTE_AVAILABLE ? &Attributes[n] : NULL;
    HOST_CHECK_MSG(FALSE, "no entry for tag %#x", Tag);
    return NULL;
}

static void CheckNumber(PATTRINFO Attributes, TAG Tag, QWORD Value)
{
    PATTRINFO Found = Find(Attributes, Tag);

    HOST_CHECK_MSG(Found && ((Tag & TAG_TYPE_MASK) == TAG_TYPE_QWORD ? Found->qwattr : Found->dwattr) == Value,
                   "tag %#x", Tag);
}

static void CheckText(PATTRINFO Attributes, TAG Tag, PCWSTR Value)
{
    PATTRINFO Found = Find(Attributes, Tag);

    if (Value)
        HOST_CHECK_MSG(Found && Found->lpattr && !wcscmp(Found->lpattr, Value), "tag %#x", Tag);
    else
        HOST_CHECK_MSG(!Found, "tag %#x is there", Tag);
}

static void TestPe(void)
{
    static const TAG Numbers[] = { TAG_FROM_LINK_DATE, TAG_UPTO_LINK_DATE, TAG_LINK_DATE };
    PATTRINFO Attributes;
    DWORD Count;

    BuildPe(0x40);
    memcpy(File + SECTION_OFFSET + 0x40, "test.dll", 9);
    HasVersion = TRUE;
    if (!Get("PE file", &Attributes, &Count))
        return;
    CheckNumber(Attributes, TAG_SIZE, FileSize);
    CheckNumber(Attributes, TAG_FILESIZE, FileSize);
    CheckNumber(Attributes, TAG_MODULE_TYPE, 3);
    CheckNumber(Attributes, TAG_FILE_KIND_DETAIL, 6);
    CheckNumber(Attributes, TAG_CRC_CHECKSUM, 0x1234);
    CheckNumber(Attributes, TAG_SIZE_OF_IMAGE, 0x2000);
    CheckNumber(Attributes, TAG_PE_CHECKSUM, 88);
    CheckNumber(Attributes, TAG_LINKER_VERSION, 0x30004);
    CheckNumber(Attributes, TAG_EXE_WRAPPER, 0);
    for (ULONG n = 0; n < ARRAYSIZE(Numbers); ++n)
        CheckNumber(Attributes, Numbers[n], 77);
    CheckNumber(Attributes, TAG_BIN_FILE_VERSION, 0x1000200030004ULL);
    CheckNumber(Attributes, TAG_FROM_BIN_FILE_VERSION, 0x1000200030004ULL);
    CheckNumber(Attributes, TAG_UPTO_BIN_FILE_VERSION, 0x1000200030004ULL);
    CheckNumber(Attributes, TAG_BIN_PRODUCT_VERSION, 0x5000600070008ULL);
    CheckNumber(Attributes, TAG_FROM_BIN_PRODUCT_VERSION, 0x5000600070008ULL);
    CheckNumber(Attributes, TAG_UPTO_BIN_PRODUCT_VERSION, 0x5000600070008ULL);
    CheckNumber(Attributes, TAG_VERFILEOS, 5);
    CheckNumber(Attributes, TAG_VERFILETYPE, 6);
    CheckNumber(Attributes, TAG_VER_LANGUAGE, 0x409);
    CheckText(Attributes, TAG_PRODUCT_NAME, L"Product");
    CheckText(Attributes, TAG_PRODUCT_VERSION, L"5.6");
    CheckText(Attributes, TAG_FROM_PRODUCT_VERSION, L"5.6");
    CheckText(Attributes, TAG_UPTO_PRODUCT_VERSION, L"5.6");
    CheckText(Attributes, TAG_FILE_VERSION, L"1.2");
    CheckText(Attributes, TAG_FROM_FILE_VERSION, L"1.2");
    CheckText(Attributes, TAG_UPTO_FILE_VERSION, L"1.2");
    CheckText(Attributes, TAG_FILE_DESCRIPTION, L"Description");
    CheckText(Attributes, TAG_COMPANY_NAME, L"Company");
    CheckText(Attributes, TAG_ORIGINAL_FILENAME, L"original.exe");
    CheckText(Attributes, TAG_INTERNAL_NAME, L"internal");
    CheckText(Attributes, TAG_LEGAL_COPYRIGHT, L"Copyright");
    CheckText(Attributes, TAG_EXPORT_NAME, L"test.dll");
    CheckText(Attributes, TAG_16BIT_MODULE_NAME, NULL);
    HOST_CHECK(!Find(Attributes, TAG_IS_ARM64X) && !Find(Attributes, TAG_CRC_CHECKSUM_BOOT));
    Release("PE file", Attributes);
}

static void TestSmallFiles(void)
{
    PATTRINFO Attributes;
    DWORD Count;

    HasVersion = FALSE;
    NewFile(0);
    if (Get("empty file", &Attributes, &Count))
    {
        CheckNumber(Attributes, TAG_SIZE, 0);
        CheckNumber(Attributes, TAG_MODULE_TYPE, 0);
        CheckNumber(Attributes, TAG_FILE_KIND_DETAIL, 1);
        HOST_CHECK(!Find(Attributes, TAG_FILESIZE) && !Find(Attributes, TAG_CHECKSUM));
        Release("empty file", Attributes);
    }

    NewFile(2);
    memcpy(File, "MZ", 2);
    if (Get("two bytes", &Attributes, &Count))
    {
        CheckNumber(Attributes, TAG_SIZE, 2);
        CheckNumber(Attributes, TAG_CHECKSUM, 0);
        CheckNumber(Attributes, TAG_MODULE_TYPE, 0);
        CheckNumber(Attributes, TAG_FILE_KIND_DETAIL, 2);
        Release("two bytes", Attributes);
    }

    BuildPe(0);
    File = FileEnd - 0x90;
    memmove(File, FileEnd - FileSize, 0x90);
    FileSize = 0x90;
    if (Get("cut PE file", &Attributes, &Count))
    {
        CheckNumber(Attributes, TAG_MODULE_TYPE, 3);
        HOST_CHECK(!Find(Attributes, TAG_LINK_DATE) && !Find(Attributes, TAG_FILE_KIND_DETAIL));
        Release("cut PE file", Attributes);
    }

    FileMissing = TRUE;
    HOST_CHECK(!Get("missing file", &Attributes, &Count));
    FileMissing = FALSE;
}

static void TestChecksum(void)
{
    static const struct { ULONG Size; DWORD Checksum; } Cases[] =
    {
        { 3, 0 }, { 7, 0xa870380 }, { 0xfff, 0xe2444bc1 }, { 0x1000, 0x7523235a }, { 0x1103, 0x1b9ebeb6 },
        { 0x1200, 0xd97df73b }, { 0x1a01, 0xd97df73b },
    };
    PATTRINFO Attributes;
    DWORD Count;

    HasVersion = FALSE;
    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        NewFile(Cases[n].Size);
        for (SIZE_T i = 0; i < FileSize; ++i)
            File[i] = (BYTE)(i * 7 + (i >> 8));
        if (Get("file contents", &Attributes, &Count))
        {
            PATTRINFO Checksum = Find(Attributes, TAG_CHECKSUM);

            HOST_CHECK_MSG(Checksum && Checksum->dwattr == Cases[n].Checksum, "size %#x: checksum %#x",
                           Cases[n].Size, Checksum ? Checksum->dwattr : 0);
            HOST_CHECK(!Find(Attributes, TAG_CRC_CHECKSUM) == (Cases[n].Size > PAGE));
            Release("file contents", Attributes);
        }
    }
}

static void TestExportName(void)
{
    static const struct { ULONG Offset; PCSTR Text; ULONG Size; PCWSTR Name; PCSTR What; } Cases[] =
    {
        { SECTION_SIZE - 4, "abc", 4, L"abc", "name ends with the file" },
        { SECTION_SIZE - 3, "abc", 3, NULL, "name without an end" },
        { SECTION_SIZE - 1, "a", 1, NULL, "one character without an end" },
        { SECTION_SIZE, "", 0, NULL, "name starts at the end of the file" },
        { SECTION_SIZE + 16, "", 0, NULL, "name starts behind the file" },
        { 0x40, "", 1, NULL, "empty name" },
    };
    PATTRINFO Attributes;
    DWORD Count;

    HasVersion = FALSE;
    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        BuildPe(Cases[n].Offset);
        memcpy(File + SECTION_OFFSET + Cases[n].Offset, Cases[n].Text, Cases[n].Size);
        if (Get(Cases[n].What, &Attributes, &Count))
        {
            CheckText(Attributes, TAG_EXPORT_NAME, Cases[n].Name);
            Release(Cases[n].What, Attributes);
        }
    }
}

static void TestNe(void)
{
    static const struct { LONG Description; WORD Module; PCWSTR Text, Name; PCSTR What; } Cases[] =
    {
        { 0xa0, 0x70, L"hello", L"MOD", "both names" },
        { 0xba, 0x70, L"hello", L"MOD", "description ends with the file" },
        { 0xbb, 0x70, NULL, L"MOD", "description without its last character" },
        { 0xc0, 0x70, NULL, L"MOD", "description at the end of the file" },
        { 0x1000, 0x70, NULL, L"MOD", "description behind the file" },
        { -16, 0x70, NULL, L"MOD", "description before the file" },
        { 0xa0, 0x80, L"hello", NULL, "module name at the end of the file" },
        { 0xa0, 0xff00, L"hello", NULL, "module name behind the file" },
        { 0x9f, 0x70, NULL, L"MOD", "empty description" },
    };
    PATTRINFO Attributes;
    DWORD Count;

    HasVersion = FALSE;
    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        BuildNe(0xc0, Cases[n].Description, Cases[n].Module);
        if (Cases[n].Description == 0x9f)
            memcpy(File + 0xa0, "\5hello", 6);
        else if (Cases[n].Description >= 0 && Cases[n].Description < 0xc0)
            memcpy(File + Cases[n].Description, "\5hello", min(6, 0xc0 - Cases[n].Description));
        if (Cases[n].Module == 0x70)
            memcpy(File + 0x40 + 0x70, "\3MOD", 4);
        if (Get(Cases[n].What, &Attributes, &Count))
        {
            CheckNumber(Attributes, TAG_MODULE_TYPE, 2);
            CheckNumber(Attributes, TAG_FILE_KIND_DETAIL, 4);
            CheckText(Attributes, TAG_16BIT_DESCRIPTION, Cases[n].Text);
            CheckText(Attributes, TAG_16BIT_MODULE_NAME, Cases[n].Name);
            Release(Cases[n].What, Attributes);
        }
    }
}

static void TestNoMemory(BOOL Pe)
{
    PATTRINFO Attributes;
    ULONG Failures = 0;
    CHAR What[64];
    DWORD Count;

    HasVersion = TRUE;
    for (LONG n = 1; n < 100; ++n)
    {
        if (Pe)
        {
            BuildPe(0x40);
            memcpy(File + SECTION_OFFSET + 0x40, "test.dll", 9);
        }
        else
        {
            BuildNe(0xc0, 0xa0, 0x70);
            memcpy(File + 0xa0, "\5hello", 6);
            memcpy(File + 0x40 + 0x70, "\3MOD", 4);
        }

        snprintf(What, sizeof(What), "%s file, allocation %d fails", Pe ? "PE" : "NE", n);
        AllocationFailed = FALSE;
        AllocationsUntilFailure = n;
        if (Get(What, &Attributes, &Count))
        {
            for (ULONG i = 0; i < Count; ++i)
            {
                HOST_CHECK_MSG((Attributes[i].type & TAG_TYPE_MASK) != TAG_TYPE_STRINGREF ||
                               !(Attributes[i].flags & ATTRIBUTE_AVAILABLE) || Attributes[i].lpattr,
                               "%s: tag %#x has no string", What, Attributes[i].type);
            }
            AllocationsUntilFailure = 0;
            Release(What, Attributes);
        }
        else
        {
            ++Failures;
        }
        AllocationsUntilFailure = 0;
        if (!AllocationFailed)
            break;
    }
    HOST_CHECK_MSG(Failures == (Pe ? 14 : 3), "%s: %u failed allocations were reported", Pe ? "PE" : "NE", Failures);
}

static void TestParameters(void)
{
    PATTRINFO Attributes = NULL;
    BOOL Fault = FALSE;
    DWORD Count = 0;

    BuildPe(0x40);
    _SEH2_TRY
    {
        HOST_CHECK(!SdbGetFileAttributes(L"C:\\app\\test.exe", NULL, &Count));
        HOST_CHECK(!SdbGetFileAttributes(L"C:\\app\\test.exe", &Attributes, NULL));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault, "missing output pointer: memory fault");
    HOST_CHECK(SdbFreeFileAttributes(NULL));
}

int main(void)
{
    FileEnd = (PBYTE)mmap(NULL, (FILE_PAGES + 1) * PAGE, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) + FILE_PAGES * PAGE;
    mprotect(FileEnd, PAGE, PROT_NONE);

    TestPe();
    TestSmallFiles();
    TestChecksum();
    TestExportName();
    TestNe();
    TestNoMemory(TRUE);
    TestNoMemory(FALSE);
    TestParameters();
    return HOST_CHECK_DONE();
}
