/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for RtlFindMessage and FormatMessageW with different message block orders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>

#define TEST_LANGUAGE MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
#define MAX_BLOCKS 4
#define MAX_ENTRIES 8
#define NOT_FOUND MAX_ENTRIES

typedef struct _TEST_ENTRY
{
    USHORT Length;
    USHORT Flags;
    WCHAR Text[6];
} TEST_ENTRY;

typedef struct _TEST_IMAGE
{
    IMAGE_DOS_HEADER DosHeader;
    IMAGE_NT_HEADERS NtHeaders;
    IMAGE_SECTION_HEADER SectionHeader;
    struct
    {
        IMAGE_RESOURCE_DIRECTORY TypeDirectory;
        IMAGE_RESOURCE_DIRECTORY_ENTRY TypeEntry;
        IMAGE_RESOURCE_DIRECTORY NameDirectory;
        IMAGE_RESOURCE_DIRECTORY_ENTRY NameEntry;
        IMAGE_RESOURCE_DIRECTORY LanguageDirectory;
        IMAGE_RESOURCE_DIRECTORY_ENTRY LanguageEntry;
        IMAGE_RESOURCE_DATA_ENTRY DataEntry;
        struct
        {
            ULONG NumberOfBlocks;
            MESSAGE_RESOURCE_BLOCK Blocks[MAX_BLOCKS];
            TEST_ENTRY Entries[MAX_ENTRIES];
        } Table;
    } Resources;
} TEST_IMAGE, *PTEST_IMAGE;

typedef struct _TEST_RANGE
{
    ULONG LowId;
    ULONG HighId;
} TEST_RANGE;

typedef struct _TEST_LOOKUP
{
    ULONG MessageId;
    ULONG Entry;
} TEST_LOOKUP;

static const struct
{
    PCSTR Name;
    ULONG BlockCount;
    TEST_RANGE Ranges[MAX_BLOCKS];
    ULONG LookupCount;
    TEST_LOOKUP Lookups[10];
} Tests[] =
{
    {
        "ascending", 3, { { 10, 11 }, { 20, 21 }, { 30, 30 } },
        8, { { 9, NOT_FOUND }, { 10, 0 }, { 11, 1 }, { 12, NOT_FOUND }, { 20, 2 }, { 21, 3 }, { 30, 4 }, { 31, NOT_FOUND } }
    },
    {
        "descending", 3, { { 30, 30 }, { 20, 21 }, { 10, 11 } },
        8, { { 9, NOT_FOUND }, { 10, 3 }, { 11, 4 }, { 12, NOT_FOUND }, { 20, 1 }, { 21, 2 }, { 30, 0 }, { 31, NOT_FOUND } }
    },
    {
        "mixed severities", 4,
        { { 0x60000001, 0x60000002 }, { 0xE0000001, 0xE0000001 }, { 0x61000001, 0x61000002 }, { 0xE1000001, 0xE1000001 } },
        9, { { 0x60000001, 0 }, { 0x60000002, 1 }, { 0x60000003, NOT_FOUND }, { 0xE0000001, 2 }, { 0x61000001, 3 },
             { 0x61000002, 4 }, { 0x61000003, NOT_FOUND }, { 0xE1000001, 5 }, { 0xE1000002, NOT_FOUND } }
    },
    {
        "overlapping, lower block first", 2, { { 10, 12 }, { 11, 14 } },
        6, { { 10, 0 }, { 11, 1 }, { 12, 2 }, { 13, 5 }, { 14, 6 }, { 15, NOT_FOUND } }
    },
    {
        "overlapping, higher block first", 2, { { 11, 14 }, { 10, 12 } },
        6, { { 10, 4 }, { 11, 0 }, { 12, 1 }, { 13, 2 }, { 14, 3 }, { 15, NOT_FOUND } }
    },
    {
        "empty", 0, { { 0, 0 } },
        3, { { 0, NOT_FOUND }, { 1, NOT_FOUND }, { 0xFFFFFFFF, NOT_FOUND } }
    },
};

static
VOID
InitializeDirectory(
    _Out_ PIMAGE_RESOURCE_DIRECTORY Directory,
    _Out_ PIMAGE_RESOURCE_DIRECTORY_ENTRY Entry,
    _In_ USHORT Id,
    _In_ ULONG Offset,
    _In_ BOOLEAN IsDirectory)
{
    Directory->NumberOfIdEntries = 1;
    Entry->Name = Id;
    Entry->OffsetToData = Offset;
    if (IsDirectory)
        Entry->DataIsDirectory = 1;
}

static
VOID
InitializeImage(
    _Out_ PTEST_IMAGE Image,
    _In_ ULONG BlockCount,
    _In_reads_(BlockCount) const TEST_RANGE *Ranges)
{
    const ULONG ResourceOffset = FIELD_OFFSET(TEST_IMAGE, Resources);
    const ULONG TableOffset = FIELD_OFFSET(TEST_IMAGE, Resources.Table);
    PIMAGE_DATA_DIRECTORY DataDirectory;
    ULONG i, FirstEntry;

    RtlZeroMemory(Image, sizeof(*Image));

    Image->DosHeader.e_magic = IMAGE_DOS_SIGNATURE;
    Image->DosHeader.e_lfanew = FIELD_OFFSET(TEST_IMAGE, NtHeaders);
    Image->NtHeaders.Signature = IMAGE_NT_SIGNATURE;
    Image->NtHeaders.FileHeader.Machine = IMAGE_FILE_MACHINE_NATIVE;
    Image->NtHeaders.FileHeader.NumberOfSections = 1;
    Image->NtHeaders.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER);
    Image->NtHeaders.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Image->NtHeaders.OptionalHeader.ImageBase = (ULONG_PTR)Image;
    Image->NtHeaders.OptionalHeader.SizeOfImage = sizeof(*Image);
    Image->NtHeaders.OptionalHeader.SizeOfHeaders = ResourceOffset;
    Image->NtHeaders.OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    DataDirectory = &Image->NtHeaders.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE];
    DataDirectory->VirtualAddress = ResourceOffset;
    DataDirectory->Size = sizeof(Image->Resources);

    RtlCopyMemory(Image->SectionHeader.Name, ".rsrc", sizeof(".rsrc"));
    Image->SectionHeader.Misc.VirtualSize = sizeof(Image->Resources);
    Image->SectionHeader.VirtualAddress = ResourceOffset;
    Image->SectionHeader.SizeOfRawData = sizeof(Image->Resources);
    Image->SectionHeader.PointerToRawData = ResourceOffset;

    InitializeDirectory(&Image->Resources.TypeDirectory, &Image->Resources.TypeEntry, PtrToUshort(RT_MESSAGETABLE),
                        FIELD_OFFSET(TEST_IMAGE, Resources.NameDirectory) - ResourceOffset, TRUE);
    InitializeDirectory(&Image->Resources.NameDirectory, &Image->Resources.NameEntry, 1,
                        FIELD_OFFSET(TEST_IMAGE, Resources.LanguageDirectory) - ResourceOffset, TRUE);
    InitializeDirectory(&Image->Resources.LanguageDirectory, &Image->Resources.LanguageEntry, TEST_LANGUAGE,
                        FIELD_OFFSET(TEST_IMAGE, Resources.DataEntry) - ResourceOffset, FALSE);
    Image->Resources.DataEntry.OffsetToData = TableOffset;
    Image->Resources.DataEntry.Size = sizeof(Image->Resources.Table);

    for (i = 0; i < MAX_ENTRIES; i++)
    {
        TEST_ENTRY *Entry = &Image->Resources.Table.Entries[i];

        Entry->Length = sizeof(*Entry);
        Entry->Flags = MESSAGE_RESOURCE_UNICODE;
        StringCchPrintfW(Entry->Text, ARRAYSIZE(Entry->Text), L"Text%lu", i);
    }

    Image->Resources.Table.NumberOfBlocks = BlockCount;
    for (i = 0, FirstEntry = 0; i < BlockCount; i++)
    {
        Image->Resources.Table.Blocks[i].LowId = Ranges[i].LowId;
        Image->Resources.Table.Blocks[i].HighId = Ranges[i].HighId;
        Image->Resources.Table.Blocks[i].OffsetToEntries = FIELD_OFFSET(TEST_IMAGE, Resources.Table.Entries) - TableOffset +
                                                           FirstEntry * sizeof(TEST_ENTRY);
        FirstEntry += Ranges[i].HighId - Ranges[i].LowId + 1;
    }
    ok(FirstEntry <= MAX_ENTRIES, "Too many messages: %lu\n", FirstEntry);
}

static
VOID
TestLookup(
    _In_ PTEST_IMAGE Image,
    _In_ PCSTR Name,
    _In_ const TEST_LOOKUP *Lookup)
{
    PMESSAGE_RESOURCE_ENTRY Entry = NULL;
    WCHAR Buffer[16];
    NTSTATUS Status;
    DWORD Length, Error;

    Status = RtlFindMessage(Image, PtrToUlong(RT_MESSAGETABLE), TEST_LANGUAGE, Lookup->MessageId, &Entry);

    Buffer[0] = UNICODE_NULL;
    SetLastError(0xdeadbeef);
    Length = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, Image, Lookup->MessageId,
                            TEST_LANGUAGE, Buffer, ARRAYSIZE(Buffer), NULL);
    Error = GetLastError();

    if (Lookup->Entry == NOT_FOUND)
    {
        ok(Status == STATUS_MESSAGE_NOT_FOUND, "%s, %#lx: status %#lx\n", Name, Lookup->MessageId, Status);
        ok(Entry == NULL, "%s, %#lx: entry %p\n", Name, Lookup->MessageId, Entry);
        ok(Length == 0, "%s, %#lx: length %lu\n", Name, Lookup->MessageId, Length);
        ok(Error == ERROR_MR_MID_NOT_FOUND, "%s, %#lx: error %lu\n", Name, Lookup->MessageId, Error);
    }
    else
    {
        PWSTR Text = Image->Resources.Table.Entries[Lookup->Entry].Text;

        ok(Status == STATUS_SUCCESS, "%s, %#lx: status %#lx\n", Name, Lookup->MessageId, Status);
        ok((PVOID)Entry == (PVOID)&Image->Resources.Table.Entries[Lookup->Entry], "%s, %#lx: entry %p, expected %p\n",
           Name, Lookup->MessageId, Entry, &Image->Resources.Table.Entries[Lookup->Entry]);
        ok(Length == wcslen(Text), "%s, %#lx: length %lu, error %lu\n", Name, Lookup->MessageId, Length, Error);
        ok(!wcscmp(Buffer, Text), "%s, %#lx: text %S, expected %S\n", Name, Lookup->MessageId, Buffer, Text);
    }
}

START_TEST(RtlFindMessage)
{
    PTEST_IMAGE Image;
    ULONG i, j;

    Image = VirtualAlloc(NULL, sizeof(*Image), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Image != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!Image)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        InitializeImage(Image, Tests[i].BlockCount, Tests[i].Ranges);
        for (j = 0; j < Tests[i].LookupCount; j++)
            TestLookup(Image, Tests[i].Name, &Tests[i].Lookups[j]);
    }

    VirtualFree(Image, 0, MEM_RELEASE);
}
