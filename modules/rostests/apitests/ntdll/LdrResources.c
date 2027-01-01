/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the resource lookup of images, data files and damaged resources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winnls.h>

#define IMAGE_SIZE 0x10000
#define RESOURCE_RVA 0x2000
#define RESOURCE_SIZE 0x3000
#define DIRECTORY_FLAG 0x80000000

#define AS_FILE(Base) ((PVOID)((ULONG_PTR)(Base) | 1))
#define NOT_WRITTEN ((PVOID)(ULONG_PTR)0x1111)

static NTSTATUS (NTAPI *pLdrResFindResource)(PVOID, ULONG_PTR, ULONG_PTR, ULONG_PTR, PVOID *, PSIZE_T, PWSTR, PULONG, ULONG);
static NTSTATUS (NTAPI *pLdrResFindResourceDirectory)(PVOID, ULONG_PTR, ULONG_PTR, PVOID *, PWSTR, PULONG, ULONG);

static PUCHAR Image, Resources;
static ULONG Top;

static PIMAGE_RESOURCE_DIRECTORY Types, Names5, Names10, NamesText, Languages, LanguageOne;

static
PIMAGE_RESOURCE_DIRECTORY
AddDirectory(
    _In_ USHORT Named,
    _In_ USHORT Ids)
{
    PIMAGE_RESOURCE_DIRECTORY Directory = (PIMAGE_RESOURCE_DIRECTORY)(Resources + Top);

    Directory->NumberOfNamedEntries = Named;
    Directory->NumberOfIdEntries = Ids;
    Top += sizeof(*Directory) + (Named + Ids) * sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY);
    return Directory;
}

static
ULONG
AddName(
    _In_ PCWSTR Name)
{
    ULONG Offset = Top;
    USHORT Length = (USHORT)wcslen(Name);

    *(PUSHORT)(Resources + Top) = Length;
    RtlCopyMemory(Resources + Top + sizeof(USHORT), Name, Length * sizeof(WCHAR));
    Top = ALIGN_UP_BY(Top + sizeof(USHORT) + Length * sizeof(WCHAR), 8);
    return DIRECTORY_FLAG | Offset;
}

static
ULONG
AddData(
    _In_ ULONG Rva,
    _In_ ULONG Size)
{
    PIMAGE_RESOURCE_DATA_ENTRY Entry = (PIMAGE_RESOURCE_DATA_ENTRY)(Resources + Top);

    Entry->OffsetToData = Rva;
    Entry->Size = Size;
    Top += sizeof(*Entry);
    return (ULONG)((PUCHAR)Entry - Resources);
}

static
VOID
SetEntry(
    _In_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _In_ ULONG Index,
    _In_ ULONG Name,
    _In_ ULONG Target)
{
    PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry = (PIMAGE_RESOURCE_DIRECTORY_ENTRY)(Directory + 1) + Index;

    Entry->Name = Name;
    Entry->OffsetToData = Target;
}

static
ULONG
ToDirectory(
    _In_ PVOID Directory)
{
    return DIRECTORY_FLAG | (ULONG)((PUCHAR)Directory - Resources);
}

static
VOID
BuildImage(VOID)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Image;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Image + 0x80);
    PIMAGE_SECTION_HEADER Section;

    RtlZeroMemory(Image, IMAGE_SIZE);
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress)->FileHeader.Machine;
    Nt->FileHeader.NumberOfSections = 2;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.SectionAlignment = 0x1000;
    Nt->OptionalHeader.FileAlignment = 0x200;
    Nt->OptionalHeader.SizeOfImage = IMAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeaders = 0x400;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress = RESOURCE_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].Size = RESOURCE_SIZE;

    Section = IMAGE_FIRST_SECTION(Nt);
    Section[0].VirtualAddress = RESOURCE_RVA;
    Section[0].Misc.VirtualSize = RESOURCE_SIZE;
    Section[0].PointerToRawData = RESOURCE_RVA;
    Section[0].SizeOfRawData = RESOURCE_SIZE;
    Section[1].VirtualAddress = 0x8000;
    Section[1].Misc.VirtualSize = 0x1000;
    Section[1].PointerToRawData = 0x600;
    Section[1].SizeOfRawData = 0x200;

    Resources = Image + RESOURCE_RVA;
    Top = 0;
    Types = AddDirectory(2, 3);
    Names5 = AddDirectory(0, 2);
    Names10 = AddDirectory(1, 1);
    NamesText = AddDirectory(0, 1);
    Languages = AddDirectory(0, 3);
    LanguageOne = AddDirectory(0, 1);

    SetEntry(Types, 0, AddName(L"ABC"), ToDirectory(NamesText));
    SetEntry(Types, 1, AddName(L"FOO"), AddData(RESOURCE_RVA + 0x1000, 7));
    SetEntry(Types, 2, 5, ToDirectory(Names5));
    SetEntry(Types, 3, 10, ToDirectory(Names10));
    SetEntry(Types, 4, 16, DIRECTORY_FLAG | 0x2FF0);
    SetEntry(Names5, 0, 1, ToDirectory(Languages));
    SetEntry(Names5, 1, 2, ToDirectory(LanguageOne));
    SetEntry(Names10, 0, AddName(L"N1"), ToDirectory(LanguageOne));
    SetEntry(Names10, 1, 7, AddData(RESOURCE_RVA + 0x1000, 8));
    SetEntry(NamesText, 0, 1, ToDirectory(Languages));
    SetEntry(Languages, 0, 0, AddData(RESOURCE_RVA + 0x1000, 1));
    SetEntry(Languages, 1, 0x409, AddData(RESOURCE_RVA + 0x1100, 2));
    SetEntry(Languages, 2, 0x40C, AddData(RESOURCE_RVA + 0x1200, 3));
    SetEntry(LanguageOne, 0, 0x407, AddData(0x500000, 4));
}

/* The first failed lookup in an image that no file backs reports the search for its language file. */
static
VOID
SettleImage(
    _In_ PVOID Base)
{
    LDR_RESOURCE_INFO Info = { 5, 99, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;

    LdrFindResource_U(Base, &Info, 3, &Entry);
}

static
VOID
ok_find_(
    _In_ int Line,
    _In_ PVOID Base,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _In_ ULONG_PTR Language,
    _In_ ULONG Level,
    _In_ NTSTATUS Expected,
    _In_ ULONG ExpectedSize)
{
    LDR_RESOURCE_INFO Info = { Type, Name, Language };
    PIMAGE_RESOURCE_DATA_ENTRY Entry = NOT_WRITTEN;
    NTSTATUS Status;

    Status = LdrFindResource_U(Base, &Info, Level, &Entry);
    ok_(__FILE__, Line)(Status == Expected, "Status 0x%lx, expected 0x%lx\n", Status, Expected);
    if (NT_SUCCESS(Expected))
    {
        if (NT_SUCCESS(Status))
            ok_(__FILE__, Line)(Entry->Size == ExpectedSize, "Size %lu, expected %lu\n", Entry->Size, ExpectedSize);
        else
            ok_(__FILE__, Line)(FALSE, "No entry\n");
    }
    else
    {
        ok_(__FILE__, Line)(Entry == NOT_WRITTEN, "Entry %p was written\n", Entry);
    }
}
#define ok_find(...) ok_find_(__LINE__, __VA_ARGS__)

static
VOID
ok_directory_(
    _In_ int Line,
    _In_ PVOID Base,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _In_ ULONG Level,
    _In_ NTSTATUS Expected,
    _In_opt_ PVOID ExpectedDirectory)
{
    LDR_RESOURCE_INFO Info = { Type, Name, 0x409 };
    PIMAGE_RESOURCE_DIRECTORY Directory = NOT_WRITTEN;
    NTSTATUS Status;

    Status = LdrFindResourceDirectory_U(Base, &Info, Level, &Directory);
    ok_(__FILE__, Line)(Status == Expected, "Status 0x%lx, expected 0x%lx\n", Status, Expected);
    ok_(__FILE__, Line)(Directory == (NT_SUCCESS(Expected) ? ExpectedDirectory : NOT_WRITTEN),
                        "Directory %p, expected %p\n", Directory, ExpectedDirectory);
}
#define ok_directory(...) ok_directory_(__LINE__, __VA_ARGS__)

static
VOID
Test_Find(
    _In_ PVOID Base)
{
    ULONG Level;

    for (Level = 0; Level < 6; Level++)
    {
        if (Level != 3)
            ok_find(Base, 5, 1, 0x409, Level, STATUS_INVALID_PARAMETER_3, 0);
    }
    ok_find(Base, 5, 1, 0x409, MAXULONG, STATUS_INVALID_PARAMETER_3, 0);

    ok_find(Base, 5, 1, 0x409, 3, STATUS_SUCCESS, 2);
    ok_find(Base, 5, 1, 0x40C, 3, STATUS_SUCCESS, 3);
    ok_find(Base, 5, 1, 0x809, 3, STATUS_SUCCESS, 1);
    ok_find(Base, 5, 1, 0, 3, STATUS_SUCCESS, 1);
    ok_find(Base, 5, 2, 0, 3, STATUS_SUCCESS, 4);
    ok_find(Base, 5, 2, 0x400, 3, STATUS_SUCCESS, 4);
    ok_find(Base, 5, 2, 0x407, 3, STATUS_SUCCESS, 4);
    ok_find(Base, 5, 2, 0x409, 3, STATUS_RESOURCE_LANG_NOT_FOUND, 0);
    ok_find(Base, 5, 2, 0x807, 3, STATUS_RESOURCE_LANG_NOT_FOUND, 0);
    ok_find(Base, 5, 99, 0, 3, STATUS_RESOURCE_NAME_NOT_FOUND, 0);
    ok_find(Base, 5, (ULONG_PTR)L"N1", 0, 3, STATUS_RESOURCE_NAME_NOT_FOUND, 0);
    ok_find(Base, 16, 1, 0, 3, STATUS_RESOURCE_NAME_NOT_FOUND, 0);
    ok_find(Base, 99, 1, 0, 3, STATUS_RESOURCE_TYPE_NOT_FOUND, 0);
    ok_find(Base, (ULONG_PTR)L"ABC", 1, 0x409, 3, STATUS_SUCCESS, 2);
    ok_find(Base, (ULONG_PTR)L"abc", 1, 0x409, 3, STATUS_RESOURCE_TYPE_NOT_FOUND, 0);
    ok_find(Base, (ULONG_PTR)L"AB", 1, 0x409, 3, STATUS_RESOURCE_TYPE_NOT_FOUND, 0);
    ok_find(Base, (ULONG_PTR)L"#5", 1, 0x409, 3, STATUS_RESOURCE_TYPE_NOT_FOUND, 0);
    ok_find(Base, 10, (ULONG_PTR)L"N1", 0x407, 3, STATUS_SUCCESS, 4);

    ok_find(Base, (ULONG_PTR)L"FOO", 1, 0x409, 3, STATUS_SUCCESS, 7);
    ok_find(Base, 10, 7, 0x409, 3, STATUS_SUCCESS, 8);

    ok_directory(Base, 5, 1, 0, STATUS_SUCCESS, Types);
    ok_directory(Base, 5, 1, 1, STATUS_SUCCESS, Names5);
    ok_directory(Base, 5, 1, 2, STATUS_SUCCESS, Languages);
    ok_directory(Base, 5, 1, 3, STATUS_RESOURCE_LANG_NOT_FOUND, NULL);
    ok_directory(Base, 5, 1, 4, STATUS_INVALID_PARAMETER_3, NULL);
    ok_directory(Base, 99, 1, 4, STATUS_INVALID_PARAMETER_3, NULL);
    ok_directory(Base, (ULONG_PTR)L"FOO", 1, 1, STATUS_RESOURCE_TYPE_NOT_FOUND, NULL);
    ok_directory(Base, 10, 7, 2, STATUS_RESOURCE_NAME_NOT_FOUND, NULL);
}

static
VOID
Test_Damaged(
    _In_ BOOLEAN File)
{
    PVOID Base = File ? AS_FILE(Image) : Image;
    PIMAGE_RESOURCE_DIRECTORY Last = (PIMAGE_RESOURCE_DIRECTORY)(Image + IMAGE_SIZE - 0x30);
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Image + 0x80);
    ULONG Index;

    BuildImage();
    Types->NumberOfIdEntries = MAXUSHORT;
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_find(Base, (ULONG_PTR)L"ABC", 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_directory(Base, 5, 1, 1, STATUS_INVALID_IMAGE_FORMAT, NULL);

    BuildImage();
    Languages->NumberOfIdEntries = MAXUSHORT;
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_directory(Base, 5, 1, 2, STATUS_SUCCESS, Languages);

    BuildImage();
    SetEntry(Types, 2, 5, DIRECTORY_FLAG | 0x7FFFFFF0);
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_directory(Base, 5, 1, 1, STATUS_INVALID_IMAGE_FORMAT, NULL);

    BuildImage();
    SetEntry(Names5, 0, 1, DIRECTORY_FLAG | 0x100000);
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_directory(Base, 5, 1, 1, STATUS_SUCCESS, Names5);
    ok_directory(Base, 5, 1, 2, STATUS_INVALID_IMAGE_FORMAT, NULL);

    BuildImage();
    SetEntry(Languages, 1, 0x409, 0x100000);
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_find(Base, 5, 1, 0x40C, 3, STATUS_SUCCESS, 3);

    BuildImage();
    SetEntry(Types, 0, DIRECTORY_FLAG | 0x7FFFFFF0, ToDirectory(NamesText));
    ok_find(Base, (ULONG_PTR)L"ABC", 1, 0x409, 3, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_find(Base, 5, 1, 0x409, 3, STATUS_SUCCESS, 2);

    BuildImage();
    SetEntry(Languages, 1, 0x409, ToDirectory(LanguageOne));
    ok_find(Base, 5, 1, 0x409, 3, STATUS_INVALID_PARAMETER, 0);
    ok_directory(Base, 5, 1, 3, STATUS_SUCCESS, LanguageOne);

    for (Index = 1; Index <= 5; Index++)
    {
        BuildImage();
        Last->NumberOfNamedEntries = 0;
        Last->NumberOfIdEntries = (USHORT)Index;
        SetEntry(Last, 0, 1, ToDirectory(Languages));
        SetEntry(Last, 1, 2, ToDirectory(Languages));
        SetEntry(Last, 2, 3, ToDirectory(Languages));
        SetEntry(Last, 3, 4, ToDirectory(Languages));
        SetEntry(Types, 2, 5, ToDirectory(Last));
        ok_find(Base, 5, 1, 0x409, 3, Index <= 4 ? STATUS_SUCCESS : STATUS_INVALID_IMAGE_FORMAT, 2);
    }

    BuildImage();
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].Size = 0;
    ok_find(Base, 5, 1, 0x409, 3, STATUS_SUCCESS, 2);
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress = 0;
    ok_find(Base, 5, 1, 0x409, 3, STATUS_RESOURCE_DATA_NOT_FOUND, 0);

    BuildImage();
}

static
VOID
ok_access_(
    _In_ int Line,
    _In_ PVOID Base,
    _In_ ULONG Rva,
    _In_ ULONG Size,
    _In_ NTSTATUS Expected,
    _In_ ULONG ExpectedOffset)
{
    PIMAGE_RESOURCE_DATA_ENTRY Entry = (PIMAGE_RESOURCE_DATA_ENTRY)(Resources + 0x2800);
    PVOID Resource = NOT_WRITTEN;
    ULONG Length = 0x2222;
    NTSTATUS Status;

    Entry->OffsetToData = Rva;
    Entry->Size = Size;
    Status = LdrAccessResource(Base, Entry, &Resource, &Length);
    ok_(__FILE__, Line)(Status == Expected, "Status 0x%lx, expected 0x%lx\n", Status, Expected);
    ok_(__FILE__, Line)(Resource == (NT_SUCCESS(Expected) ? Image + ExpectedOffset : NOT_WRITTEN),
                        "Resource %p, image %p\n", Resource, Image);
    ok_(__FILE__, Line)(Length == (NT_SUCCESS(Expected) ? Size : 0x2222), "Length 0x%lx\n", Length);
}
#define ok_access(...) ok_access_(__LINE__, __VA_ARGS__)

static
VOID
Test_Access(VOID)
{
    PIMAGE_RESOURCE_DATA_ENTRY Entry = (PIMAGE_RESOURCE_DATA_ENTRY)(Resources + 0x2800);
    IMAGE_RESOURCE_DATA_ENTRY Outside = { RESOURCE_RVA, 4 };
    ULONG Length = 0x2222;
    PVOID Resource;

    ok_access(Image, RESOURCE_RVA, 4, STATUS_SUCCESS, RESOURCE_RVA);
    ok_access(Image, RESOURCE_RVA, 0, STATUS_SUCCESS, RESOURCE_RVA);
    ok_access(Image, 0, 4, STATUS_SUCCESS, 0);
    ok_access(Image, IMAGE_SIZE - 4, 4, STATUS_SUCCESS, IMAGE_SIZE - 4);
    ok_access(Image, IMAGE_SIZE - 4, 5, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_access(Image, IMAGE_SIZE, 0, STATUS_SUCCESS, IMAGE_SIZE);
    ok_access(Image, IMAGE_SIZE, 4, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_access(Image, 0x500000, 4, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_access(Image, MAXULONG, 4, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_access(Image, 4, MAXULONG, STATUS_INVALID_IMAGE_FORMAT, 0);
    ok_access(Image, 0x8000, 4, STATUS_SUCCESS, 0x8000);

    ok_access(AS_FILE(Image), RESOURCE_RVA, 4, STATUS_SUCCESS, RESOURCE_RVA);
    ok_access(AS_FILE(Image), 0, 4, STATUS_SUCCESS, 0);
    ok_access(AS_FILE(Image), 0x8000, 4, STATUS_SUCCESS, 0x600);
    ok_access(AS_FILE(Image), 0x81FC, 4, STATUS_SUCCESS, 0x7FC);
    ok_access(AS_FILE(Image), 0x8200, 4, STATUS_RESOURCE_DATA_NOT_FOUND, 0);
    ok_access(AS_FILE(Image), RESOURCE_RVA + RESOURCE_SIZE, 1, STATUS_RESOURCE_DATA_NOT_FOUND, 0);
    ok_access(AS_FILE(Image), IMAGE_SIZE, 0, STATUS_RESOURCE_DATA_NOT_FOUND, 0);
    ok_access(AS_FILE(Image), RESOURCE_RVA, MAXULONG, STATUS_INVALID_IMAGE_FORMAT, 0);

    Entry->OffsetToData = 0x500000;
    Entry->Size = 4;
    ok_hex(LdrAccessResource(Image, Entry, NULL, &Length), STATUS_SUCCESS);
    ok_dec(Length, 4);
    ok_hex(LdrAccessResource(Image, Entry, NULL, NULL), STATUS_SUCCESS);
    ok_hex(LdrAccessResource(Image, Entry, &Resource, NULL), STATUS_INVALID_IMAGE_FORMAT);

    ok_hex(LdrAccessResource(NULL, Entry, &Resource, &Length), STATUS_INVALID_PARAMETER);
    ok_hex(LdrAccessResource(Image, NULL, &Resource, &Length), STATUS_INVALID_PARAMETER);
    ok_hex(LdrAccessResource(Image, &Outside, &Resource, &Length), STATUS_INVALID_IMAGE_FORMAT);
    ok_hex(LdrAccessResource(Image, &Outside, NULL, NULL), STATUS_INVALID_IMAGE_FORMAT);
    ok_hex(LdrAccessResource(Image, (PVOID)(Image + IMAGE_SIZE - 8), NULL, NULL), STATUS_INVALID_IMAGE_FORMAT);
    ok_hex(LdrAccessResource(Image, (PVOID)(Image + IMAGE_SIZE - 16), NULL, NULL), STATUS_SUCCESS);
}

static
VOID
Test_Languages(VOID)
{
    static const struct
    {
        USHORT Present[3];
        USHORT Wanted;
        USHORT Found;
    } Tests[] =
    {
        { { 0x407 }, 0, 0x407 },
        { { 0x407 }, 0x800, 0x407 },
        { { 0x407 }, 0x409, 0 },
        { { 0x407, 0x40C }, 0x400, 0x407 },
        { { 0x409, 0x809 }, 0x809, 0x809 },
        { { 0x409, 0x809 }, 9, 0 },
        { { 7, 9 }, 0x807, 7 },
        { { 7, 9 }, 0x809, 9 },
        { { 9, 0x409 }, 0x809, 9 },
        { { 0x7F }, 0, 0x7F },
        { { 0x7F }, 0x7F, 0x7F },
        { { 0x7F }, 0x407, 0 },
        { { 0x407, 0x1000 }, 0x1000, 0x1000 },
    };
    LDR_RESOURCE_INFO Info = { 5, 1, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    ULONG Index, Count, Position;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        BuildImage();
        for (Count = 0; Count < 3 && Tests[Index].Present[Count] != 0; Count++)
            SetEntry(Languages, Count, Tests[Index].Present[Count], AddData(RESOURCE_RVA + 0x1000, Count));
        Languages->NumberOfIdEntries = (USHORT)Count;

        Info.Language = Tests[Index].Wanted;
        Status = LdrFindResource_U(Image, &Info, 3, &Entry);
        if (Tests[Index].Found == 0)
        {
            ok(Status == STATUS_RESOURCE_LANG_NOT_FOUND, "%lu: Status 0x%lx\n", Index, Status);
            continue;
        }

        ok(Status == STATUS_SUCCESS, "%lu: Status 0x%lx\n", Index, Status);
        if (!NT_SUCCESS(Status))
            continue;
        Position = Entry->Size;
        ok(Position < Count && Tests[Index].Present[Position] == Tests[Index].Found, "%lu: Found entry %lu\n", Index, Position);
    }

    BuildImage();
}

static
VOID
ok_named_(
    _In_ int Line,
    _In_ ULONG_PTR Type,
    _In_ ULONG_PTR Name,
    _In_ ULONG_PTR Language,
    _In_ ULONG Flags,
    _In_ NTSTATUS Expected,
    _In_ ULONG ExpectedSize,
    _In_ PCWSTR ExpectedLanguage)
{
    WCHAR Found[LOCALE_NAME_MAX_LENGTH] = L"?";
    ULONG Length = RTL_NUMBER_OF(Found);
    PVOID Resource = NOT_WRITTEN;
    SIZE_T Size = 0x2222;
    NTSTATUS Status;

    Status = pLdrResFindResource(Image, Type, Name, Language, &Resource, &Size, Found, &Length, Flags);
    ok_(__FILE__, Line)(Status == Expected, "Status 0x%lx, expected 0x%lx\n", Status, Expected);
    if (!NT_SUCCESS(Expected))
    {
        ok_(__FILE__, Line)(Resource == NOT_WRITTEN && Size == 0x2222,
                            "Resource %p, size 0x%Ix\n",
                            Resource,
                            (size_t)Size);
        ok_(__FILE__, Line)(Length == RTL_NUMBER_OF(Found) && Found[0] == L'?', "Language '%ls', length %lu\n", Found, Length);
        return;
    }

    ok_(__FILE__, Line)(Size == ExpectedSize, "Size 0x%Ix, expected 0x%lx\n", (size_t)Size, ExpectedSize);
    ok_(__FILE__, Line)(wcscmp(Found, ExpectedLanguage) == 0, "Language '%ls', expected '%ls'\n", Found, ExpectedLanguage);
    ok_(__FILE__, Line)(Length == wcslen(ExpectedLanguage) + 1, "Length %lu\n", Length);
}
#define ok_named(...) ok_named_(__LINE__, __VA_ARGS__)

static
NTSTATUS
FlagStatus(
    _In_ ULONG Flags,
    _In_ BOOLEAN Directory)
{
    if ((Flags & 0xC00) || (!Directory && (Flags & 2)))
        return STATUS_INVALID_PARAMETER;
    if (Flags & 0xFFF00000)
        return STATUS_INVALID_PARAMETER_4;
    if (Flags & 0x41)
        return STATUS_INVALID_PARAMETER_3;
    if ((Flags & 0x8000) || (Flags & 0x18) == 0x18 || (Flags & 0x300) == 0x300 || (Flags & 0x3000) == 0x3000)
        return STATUS_INVALID_PARAMETER_4;
    if (Flags & 0xA0000)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

static
VOID
Test_Named(VOID)
{
    WCHAR Found[LOCALE_NAME_MAX_LENGTH];
    NTSTATUS Status, Expected;
    ULONG First, Second, Length;
    PVOID Resource;
    SIZE_T Size;

    ok_named(5, 1, 0x409, 0, STATUS_SUCCESS, 2, L"en-US");
    ok_named(5, 1, 0x40C, 0, STATUS_SUCCESS, 3, L"fr-FR");
    ok_named(5, 1, 0x809, 0, STATUS_SUCCESS, 1, L"");
    ok_named(5, 1, 0, 0, STATUS_SUCCESS, 1, L"");
    ok_named(5, 1, 0x409, 0x20, STATUS_SUCCESS, 1, L"");
    ok_named(5, 1, (ULONG_PTR)L"en-US", 0, STATUS_SUCCESS, 2, L"en-US");
    ok_named(5, 1, (ULONG_PTR)L"FR-fr", 0, STATUS_SUCCESS, 3, L"fr-FR");
    ok_named(5, 1, (ULONG_PTR)L"en-GB", 0, STATUS_SUCCESS, 1, L"");
    ok_named(5, 1, (ULONG_PTR)L"", 0, STATUS_SUCCESS, 1, L"");
    ok_named(5, 1, (ULONG_PTR)L"xx-YY", 0, STATUS_INVALID_PARAMETER, 0, NULL);
    ok_named(5, 1, (ULONG_PTR)L"neutral", 0, STATUS_INVALID_PARAMETER, 0, NULL);
    ok_named(5, 1, 0x7F, 0, STATUS_INVALID_PARAMETER, 0, NULL);
    ok_named(5, 1, 0x400, 0, STATUS_INVALID_PARAMETER, 0, NULL);
    ok_named(5, 1, 0x800, 0, STATUS_INVALID_PARAMETER, 0, NULL);
    ok_named(5, 2, 0x409, 0, STATUS_RESOURCE_LANG_NOT_FOUND, 0, NULL);
    ok_named(5, 2, 0x407, 0, STATUS_INVALID_IMAGE_FORMAT, 0, NULL);
    ok_named(5, 99, 0x409, 0, STATUS_RESOURCE_NAME_NOT_FOUND, 0, NULL);
    ok_named(99, 1, 0x409, 0, STATUS_RESOURCE_TYPE_NOT_FOUND, 0, NULL);
    ok_named((ULONG_PTR)L"ABC", 1, 0x409, 0, STATUS_SUCCESS, 2, L"en-US");
    ok_named((ULONG_PTR)L"FOO", 1, 0x409, 0, STATUS_INVALID_IMAGE_FORMAT, 0, NULL);
    ok_named(10, 7, 0x409, 0, STATUS_INVALID_IMAGE_FORMAT, 0, NULL);

    Length = 5;
    Found[0] = L'?';
    Resource = NULL;
    Status = pLdrResFindResource(Image, 5, 1, 0x409, &Resource, &Size, Found, &Length, 0);
    ok_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_dec(Length, 6);
    ok_dec(Found[0], L'?');
    ok_ptr(Resource, Image + RESOURCE_RVA + 0x1100);
    ok_size_t(Size, 2);
    ok_hex(pLdrResFindResource(Image, 5, 1, 0x409, &Resource, &Size, Found, &Length, 0), STATUS_SUCCESS);
    ok_hex(pLdrResFindResource(Image, 5, 1, 0x409, &Resource, &Size, NULL, &Length, 0), STATUS_BUFFER_TOO_SMALL);
    ok_hex(pLdrResFindResource(Image, 5, 1, 0x409, &Resource, &Size, Found, NULL, 0), STATUS_INVALID_PARAMETER);
    ok_hex(pLdrResFindResource(Image, 5, 1, 0x409, NULL, NULL, NULL, NULL, 0), STATUS_SUCCESS);
    ok_hex(pLdrResFindResource(NULL, 5, 1, 0x409, &Resource, NULL, NULL, NULL, 0), STATUS_INVALID_PARAMETER);

    Length = RTL_NUMBER_OF(Found);
    Status = pLdrResFindResourceDirectory(Image, 5, 1, &Resource, Found, &Length, 0);
    ok_hex(Status, STATUS_SUCCESS);
    ok_ptr(Resource, Languages);
    ok_dec(Length, 1);
    ok_dec(Found[0], UNICODE_NULL);
    Length = 0;
    ok_hex(pLdrResFindResourceDirectory(Image, 5, 1, &Resource, Found, &Length, 0), STATUS_BUFFER_TOO_SMALL);
    ok_dec(Length, 1);
    ok_hex(pLdrResFindResourceDirectory(Image, 5, 0, &Resource, NULL, NULL, 0), STATUS_SUCCESS);
    ok_ptr(Resource, Names5);
    ok_hex(pLdrResFindResourceDirectory(Image, 0, 0, &Resource, NULL, NULL, 0), STATUS_INVALID_PARAMETER);
    ok_hex(pLdrResFindResourceDirectory(Image, 0, 1, &Resource, NULL, NULL, 0), STATUS_RESOURCE_TYPE_NOT_FOUND);
    ok_hex(pLdrResFindResourceDirectory(Image, 5, 99, &Resource, NULL, NULL, 0), STATUS_RESOURCE_NAME_NOT_FOUND);
    ok_hex(pLdrResFindResourceDirectory(Image, (ULONG_PTR)L"FOO", 1, &Resource, NULL, NULL, 0), STATUS_INVALID_IMAGE_FORMAT);
    ok_hex(pLdrResFindResourceDirectory(Image, 10, 7, &Resource, NULL, NULL, 0), STATUS_INVALID_IMAGE_FORMAT);
    ok_hex(pLdrResFindResourceDirectory(NULL, 5, 1, &Resource, NULL, NULL, 0), STATUS_INVALID_PARAMETER);

    for (First = 0; First < 32; First++)
    {
        for (Second = First; Second < 32; Second++)
        {
            ULONG Flags = (1UL << First) | (1UL << Second);

            Expected = FlagStatus(Flags, FALSE);
            Status = pLdrResFindResource(Image, 5, 1, 0x409, &Resource, NULL, NULL, NULL, Flags);
            ok(Status == Expected, "Flags 0x%lx: Status 0x%lx, expected 0x%lx\n", Flags, Status, Expected);

            Expected = FlagStatus(Flags, TRUE);
            Status = pLdrResFindResourceDirectory(Image, 5, 1, &Resource, NULL, NULL, Flags);
            ok(Status == Expected, "Flags 0x%lx: Status 0x%lx, expected 0x%lx\n", Flags, Status, Expected);
        }
    }
}

START_TEST(LdrResources)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pLdrResFindResource = (PVOID)GetProcAddress(Ntdll, "LdrResFindResource");
    pLdrResFindResourceDirectory = (PVOID)GetProcAddress(Ntdll, "LdrResFindResourceDirectory");

    Image = VirtualAlloc(NULL, IMAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Image != NULL, "VirtualAlloc failed\n");
    if (Image == NULL)
        return;

    BuildImage();
    SettleImage(Image);
    SettleImage(AS_FILE(Image));

    Test_Find(Image);
    Test_Find(AS_FILE(Image));
    Test_Damaged(FALSE);
    Test_Damaged(TRUE);
    Test_Access();
    Test_Languages();
    Test_Named();

    VirtualFree(Image, 0, MEM_RELEASE);
}
