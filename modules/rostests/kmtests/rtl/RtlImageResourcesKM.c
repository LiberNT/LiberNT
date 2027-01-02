/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the resource lookup of images in the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntimage.h>
#include <ndk/ldrtypes.h>

#define NDEBUG
#include <debug.h>

#define IMAGE_SIZE 0x4000
#define RESOURCE_RVA 0x1000
#define DIRECTORY_FLAG 0x80000000

typedef NTSTATUS (NTAPI *PFIND_RESOURCE)(PVOID, PLDR_RESOURCE_INFO, ULONG, PVOID *);
typedef NTSTATUS (NTAPI *PACCESS_RESOURCE)(PVOID, PVOID, PVOID *, PULONG);

static PFIND_RESOURCE FindResource, FindDirectory;
static PACCESS_RESOURCE AccessResource;
static PUCHAR Image, Resources;
static ULONG Top;

static
PIMAGE_RESOURCE_DIRECTORY
AddDirectory(
    _In_ USHORT Ids)
{
    PIMAGE_RESOURCE_DIRECTORY Directory = (PIMAGE_RESOURCE_DIRECTORY)(Resources + Top);

    Directory->NumberOfIdEntries = Ids;
    Top += sizeof(*Directory) + Ids * sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY);
    return Directory;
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

/* Every data entry has its language as its size. */
static
PIMAGE_RESOURCE_DIRECTORY
BuildImage(
    _In_reads_(Count) const USHORT *LanguageIds,
    _In_ ULONG Count)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Image;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Image + 0x80);
    PIMAGE_RESOURCE_DIRECTORY Types, Names, Languages;
    PIMAGE_RESOURCE_DATA_ENTRY Data;
    PIMAGE_SECTION_HEADER Section;
    ULONG Index;

    RtlZeroMemory(Image, IMAGE_SIZE);
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.SectionAlignment = 0x1000;
    Nt->OptionalHeader.FileAlignment = 0x200;
    Nt->OptionalHeader.SizeOfImage = IMAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeaders = 0x400;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].VirtualAddress = RESOURCE_RVA;
    Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE].Size = 0x1000;
    Section = IMAGE_FIRST_SECTION(Nt);
    Section->VirtualAddress = RESOURCE_RVA;
    Section->Misc.VirtualSize = 0x3000;
    Section->PointerToRawData = RESOURCE_RVA;
    Section->SizeOfRawData = 0x3000;

    Resources = Image + RESOURCE_RVA;
    Top = 0;
    Types = AddDirectory(2);
    Names = AddDirectory(1);
    Languages = AddDirectory((USHORT)Count);
    Data = (PIMAGE_RESOURCE_DATA_ENTRY)(Resources + Top);

    SetEntry(Types, 0, 5, ToDirectory(Names));
    SetEntry(Types, 1, 6, (ULONG)((PUCHAR)Data - Resources));
    SetEntry(Names, 0, 1, ToDirectory(Languages));
    for (Index = 0; Index < Count; Index++)
    {
        SetEntry(Languages, Index, LanguageIds[Index], (ULONG)((PUCHAR)&Data[Index] - Resources));
        Data[Index].OffsetToData = RESOURCE_RVA + 0x1000;
        Data[Index].Size = LanguageIds[Index];
    }

    return Languages;
}

static
VOID
Test_Languages(VOID)
{
    static const struct
    {
        USHORT Present[3];
        USHORT Count;
        USHORT Wanted;
        USHORT Found;
    } Tests[] =
    {
        { { 0x409, 0x40C }, 2, 0x40C, 0x40C },
        { { 0x407, 0x409, 0x40C }, 3, 0, 0x409 },
        { { 0x407, 0x40C }, 2, 0, 0x407 },
        { { 0x40C }, 1, 0x400, 0x40C },
        { { 0x407, 0x409 }, 2, 0x800, 0x409 },
        { { 7, 9 }, 2, 0x407, 7 },
        { { 7, 9 }, 2, 0, 7 },
        { { 0x407, 0x409 }, 2, 0x40C, 0xFFFF },
        { { 0x407 }, 1, 0x409, 0xFFFF },
        { { 0, 0x407 }, 2, 0x40C, 0 },
        { { 0, 0x409 }, 2, 0, 0 },
    };
    LDR_RESOURCE_INFO Info = { 5, 1, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        BuildImage(Tests[Index].Present, Tests[Index].Count);
        Info.Language = Tests[Index].Wanted;
        Entry = NULL;
        Status = FindResource(Image, &Info, 3, (PVOID *)&Entry);
        if (Tests[Index].Found == 0xFFFF)
        {
            ok(Status == STATUS_RESOURCE_LANG_NOT_FOUND, "%lu: Status 0x%lx\n", Index, Status);
            continue;
        }

        ok(Status == STATUS_SUCCESS, "%lu: Status 0x%lx\n", Index, Status);
        if (NT_SUCCESS(Status))
            ok(Entry->Size == Tests[Index].Found, "%lu: Found language 0x%lx, expected 0x%x\n", Index, Entry->Size, Tests[Index].Found);
    }
}

static
VOID
Test_Limits(VOID)
{
    static const USHORT Ids[] = { 0x407, 0x409 };
    LDR_RESOURCE_INFO Info = { 5, 1, 0x409 };
    PIMAGE_RESOURCE_DIRECTORY Languages, Directory;
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    PVOID Data;
    ULONG Size;

    Languages = BuildImage(Ids, RTL_NUMBER_OF(Ids));

    ok_eq_hex(FindResource(Image, &Info, 0, (PVOID *)&Entry), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(FindResource(Image, &Info, 2, (PVOID *)&Entry), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(FindResource(Image, &Info, 4, (PVOID *)&Entry), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(FindDirectory(Image, &Info, 4, (PVOID *)&Directory), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(FindDirectory(Image, &Info, 2, (PVOID *)&Directory), STATUS_SUCCESS);
    ok_eq_pointer(Directory, Languages);
    ok_eq_hex(FindDirectory(Image, &Info, 3, (PVOID *)&Directory), STATUS_RESOURCE_LANG_NOT_FOUND);

    ok_eq_hex(FindResource(Image, &Info, 3, (PVOID *)&Entry), STATUS_SUCCESS);
    ok_eq_hex(AccessResource(Image, Entry, &Data, &Size), STATUS_SUCCESS);
    ok_eq_pointer(Data, Image + RESOURCE_RVA + 0x1000);
    ok_eq_ulong(Size, 0x409);
    Entry->OffsetToData = 0x500000;
    ok_eq_hex(AccessResource(Image, Entry, &Data, &Size), STATUS_INVALID_IMAGE_FORMAT);
    Entry->OffsetToData = IMAGE_SIZE - 0x408;
    ok_eq_hex(AccessResource(Image, Entry, &Data, &Size), STATUS_INVALID_IMAGE_FORMAT);
    Entry->OffsetToData = IMAGE_SIZE - 0x409;
    ok_eq_hex(AccessResource(Image, Entry, &Data, &Size), STATUS_SUCCESS);
    ok_eq_hex(AccessResource(NULL, Entry, &Data, &Size), STATUS_INVALID_PARAMETER);
    ok_eq_hex(AccessResource(Image, NULL, &Data, &Size), STATUS_INVALID_PARAMETER);

    Info.Type = 6;
    ok_eq_hex(FindResource(Image, &Info, 3, (PVOID *)&Entry), STATUS_SUCCESS);
    ok_eq_hex(FindDirectory(Image, &Info, 1, (PVOID *)&Directory), STATUS_RESOURCE_TYPE_NOT_FOUND);
    Info.Type = 7;
    ok_eq_hex(FindResource(Image, &Info, 3, (PVOID *)&Entry), STATUS_RESOURCE_TYPE_NOT_FOUND);
    Info.Type = 5;
    Info.Name = 2;
    ok_eq_hex(FindResource(Image, &Info, 3, (PVOID *)&Entry), STATUS_RESOURCE_NAME_NOT_FOUND);
}

START_TEST(RtlImageResourcesKM)
{
    UNICODE_STRING FindName = RTL_CONSTANT_STRING(L"LdrFindResource_U");
    UNICODE_STRING DirectoryName = RTL_CONSTANT_STRING(L"LdrFindResourceDirectory_U");
    UNICODE_STRING AccessName = RTL_CONSTANT_STRING(L"LdrAccessResource");

    FindResource = (PFIND_RESOURCE)MmGetSystemRoutineAddress(&FindName);
    FindDirectory = (PFIND_RESOURCE)MmGetSystemRoutineAddress(&DirectoryName);
    AccessResource = (PACCESS_RESOURCE)MmGetSystemRoutineAddress(&AccessName);
    ok(FindResource != NULL && FindDirectory != NULL && AccessResource != NULL, "Missing routines\n");
    if (skip(FindResource && FindDirectory && AccessResource, "Missing routines\n"))
        return;

    Image = ExAllocatePoolWithTag(NonPagedPoolNx, IMAGE_SIZE, 'seRI');
    if (skip(Image != NULL, "No memory\n"))
        return;

    Test_Languages();
    Test_Limits();

    ExFreePoolWithTag(Image, 'seRI');
}
