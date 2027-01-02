/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of its debug files that SymSrvGetFileIndexInfo reads from an image
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <delayimp.h>

#include "wine/test.h"

#define SECTION_ALIGNMENT 0x1000
#define FILE_ALIGNMENT 0x200
#define MAX_IMAGE 0x8000
#define AFTER 0x8000
#define FILL 0xA5

static BYTE Image[MAX_IMAGE];
static ULONG ImageUsed;

typedef enum { MiscAnsi, MiscUnicode, CodeView } KIND;

static const char *const Kinds[] = { "ANSI record", "Unicode record", "CodeView record" };

static IMAGE_NT_HEADERS *Headers(void)
{
    return (IMAGE_NT_HEADERS *)(Image + sizeof(IMAGE_DOS_HEADER));
}

static void StartImage(void)
{
    IMAGE_DOS_HEADER *Dos = (IMAGE_DOS_HEADER *)Image;
    IMAGE_NT_HEADERS *Nt = Headers();

    memset(Image, 0, sizeof(Image));
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Nt->Signature = IMAGE_NT_SIGNATURE;
#ifdef _WIN64
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
#else
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
#endif
    Nt->FileHeader.TimeDateStamp = 0x12345678;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.ImageBase = 0x10000000;
    Nt->OptionalHeader.SectionAlignment = SECTION_ALIGNMENT;
    Nt->OptionalHeader.FileAlignment = FILE_ALIGNMENT;
    Nt->OptionalHeader.MajorSubsystemVersion = 6;
    Nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Nt->OptionalHeader.SizeOfHeaders = 2 * FILE_ALIGNMENT;
    Nt->OptionalHeader.SizeOfImage = SECTION_ALIGNMENT;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    ImageUsed = 2 * FILE_ALIGNMENT;
}

/* One section with a debug directory of one entry, followed by its data */
static void AddDebugData(ULONG Type, const void *Data, ULONG Size)
{
    IMAGE_NT_HEADERS *Nt = Headers();
    IMAGE_SECTION_HEADER *Section = IMAGE_FIRST_SECTION(Nt);
    IMAGE_DEBUG_DIRECTORY *Directory = (IMAGE_DEBUG_DIRECTORY *)(Image + ImageUsed);
    ULONG Total = sizeof(*Directory) + Size;

    Nt->FileHeader.NumberOfSections = 1;
    memcpy(Section->Name, ".rdata", 6);
    Section->Misc.VirtualSize = Total;
    Section->VirtualAddress = Nt->OptionalHeader.SizeOfImage;
    Section->SizeOfRawData = (Total + FILE_ALIGNMENT - 1) & ~(FILE_ALIGNMENT - 1);
    Section->PointerToRawData = ImageUsed;
    Section->Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ;
    Directory->Type = Type;
    Directory->SizeOfData = Size;
    Directory->AddressOfRawData = Section->VirtualAddress + sizeof(*Directory);
    Directory->PointerToRawData = Section->PointerToRawData + sizeof(*Directory);
    memcpy(Directory + 1, Data, Size);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG].VirtualAddress = Section->VirtualAddress;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG].Size = sizeof(*Directory);
    ImageUsed += Section->SizeOfRawData;
    Nt->OptionalHeader.SizeOfImage += (Total + SECTION_ALIGNMENT - 1) & ~(SECTION_ALIGNMENT - 1);
}

static void AddName(KIND Kind, ULONG Length)
{
    static ULONG Data[0x1000];
    BYTE *Bytes = (BYTE *)Data;
    ULONG Index, Size;

    memset(Data, 0, sizeof(Data));
    if (Kind == CodeView)
    {
        /* "RSDS", a GUID, the age and the name */
        memcpy(Bytes, "RSDS", 4);
        Data[5] = 1;
        memset(Bytes + 24, 'n', Length);
        Size = 24 + Length + 1;
        AddDebugData(IMAGE_DEBUG_TYPE_CODEVIEW, Data, Size);
    }
    else
    {
        IMAGE_DEBUG_MISC *Misc = (IMAGE_DEBUG_MISC *)Data;

        Size = FIELD_OFFSET(IMAGE_DEBUG_MISC, Data) + (Length + 1) * (Kind == MiscUnicode ? sizeof(WCHAR) : 1);
        Misc->DataType = IMAGE_DEBUG_MISC_EXENAME;
        Misc->Length = Size;
        Misc->Unicode = Kind == MiscUnicode;
        for (Index = 0; Index < Length; Index++)
        {
            if (Kind == MiscUnicode)
                ((WCHAR *)Misc->Data)[Index] = L'n';
            else
                Misc->Data[Index] = 'n';
        }
        Headers()->FileHeader.Characteristics |= IMAGE_FILE_DEBUG_STRIPPED;
        AddDebugData(IMAGE_DEBUG_TYPE_MISC, Data, Size);
    }
}

static BOOL WriteImage(char *Path)
{
    char Directory[MAX_PATH];
    HANDLE File;
    DWORD Written;
    BOOL Done;

    GetTempPathA(sizeof(Directory), Directory);
    if (!GetTempFileNameA(Directory, "dbn", 0, Path))
        return FALSE;
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Image, ImageUsed, &Written, NULL) && Written == ImageUsed;
    CloseHandle(File);
    return Done;
}

typedef struct
{
    SYMSRV_INDEX_INFOW Info;
    BYTE After[AFTER];
} BLOCK;

static BLOCK Block;

static ULONG Query(KIND Kind, ULONG Length, BOOL *Ret)
{
    const WCHAR *Name = Kind == CodeView ? Block.Info.pdbfile : Block.Info.dbgfile;
    char Path[MAX_PATH];
    WCHAR PathW[MAX_PATH];
    ULONG Used;

    StartImage();
    AddName(Kind, Length);
    memset(&Block, FILL, sizeof(Block));
    memset(&Block.Info, 0, sizeof(Block.Info));
    Block.Info.sizeofstruct = sizeof(Block.Info);
    *Ret = FALSE;
    if (!WriteImage(Path))
    {
        ok(0, "No test file, error %lu\n", GetLastError());
        return 0;
    }
    MultiByteToWideChar(CP_ACP, 0, Path, -1, PathW, ARRAYSIZE(PathW));
    SetLastError(0xbeef);
    *Ret = SymSrvGetFileIndexInfoW(PathW, &Block.Info, 0);
    for (Used = 0; Used < ARRAYSIZE(Block.Info.dbgfile) && Name[Used]; Used++)
        ;
    trace("%s, %lu characters: returned %d, error %lu, %lu characters given\n", Kinds[Kind], Length, *Ret, GetLastError(), Used);
    DeleteFileA(Path);
    return Used;
}

static void CheckName(KIND Kind, ULONG Length)
{
    const WCHAR *Name = Kind == CodeView ? Block.Info.pdbfile : Block.Info.dbgfile;
    const WCHAR *Other = Kind == CodeView ? Block.Info.dbgfile : Block.Info.pdbfile;
    ULONG Used, Index;
    BOOL Ret;

    Used = Query(Kind, Length, &Ret);
    ok(!Other[0], "%s, %lu: the other name starts with %#x\n", Kinds[Kind], Length, Other[0]);
    for (Index = 0; Index < sizeof(Block.After) && Block.After[Index] == FILL; Index++)
        ;
    ok(Index == sizeof(Block.After), "%s, %lu: byte %lu after the structure changed\n", Kinds[Kind], Length, Index);
    for (Index = 0; Index < Used && Name[Index] == L'n'; Index++)
        ;
    ok(Used && Index == Used, "%s, %lu: %lu characters, character %lu is not the name's\n", Kinds[Kind], Length, Used, Index);
    if (Length < MAX_PATH)
        ok(Ret, "%s, %lu: the query failed\n", Kinds[Kind], Length);
    if (Kind == MiscUnicode)
        ok(Used < ARRAYSIZE(Block.Info.dbgfile), "%s, %lu: the name is not terminated\n", Kinds[Kind], Length);
    else if (Length <= MAX_PATH)
        ok(Used == Length, "%s, %lu: %lu characters given\n", Kinds[Kind], Length, Used);
    else
        ok(Used >= MAX_PATH, "%s, %lu: %lu characters given\n", Kinds[Kind], Length, Used);
}

static const ULONG Lengths[] = { 1, 12, MAX_PATH - 1, MAX_PATH, 300, 3000 };

START_TEST(DebugFileNames)
{
    ULONG Kind, Index;

    for (Kind = MiscAnsi; Kind <= CodeView; Kind++)
    {
        for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
            CheckName((KIND)Kind, Lengths[Index]);
    }
}

/* LiberNT terminates a long name and reads a Unicode record as UTF-16; Windows does neither */
START_TEST(DebugFileNameLimits)
{
    ULONG Kind, Index, Used, Expected;
    BOOL Ret;

    for (Kind = MiscAnsi; Kind <= CodeView; Kind++)
    {
        for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
        {
            if (Kind == MiscUnicode)
                Expected = is_reactos() ? min(Lengths[Index], MAX_PATH) : 1;
            else if (Lengths[Index] > MAX_PATH)
                Expected = is_reactos() ? MAX_PATH : MAX_PATH + 1;
            else
                continue;
            Used = Query((KIND)Kind, Lengths[Index], &Ret);
            ok(Used == Expected, "%s, %lu: %lu characters, expected %lu\n", Kinds[Kind], Lengths[Index], Used, Expected);
        }
    }
}
