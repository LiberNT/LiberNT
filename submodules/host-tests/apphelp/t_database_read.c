/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tags of a damaged database in the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include "dll/appcompat/apphelp/sdbread.c"
#include <pseh/pseh2.h>
#include <sys/mman.h>
#include "hostcheck.h"

#define PAGE 4096
#define MAX_STEPS 1000

BOOL WINAPI SdbReadStringTag(PDB pdb, TAGID tagid, LPWSTR buffer, DWORD size);
WORD WINAPI SdbReadWORDTag(PDB pdb, TAGID tagid, WORD ret);
PVOID WINAPI SdbGetBinaryTagData(PDB pdb, TAGID tagid);

ULONG g_ShimDebugLevel;

static BYTE Image[PAGE];
static ULONG ImageSize;
static PBYTE View;
static DB Database;

BOOL WINAPIV ShimDbgPrint(SHIM_LOG_LEVEL Level, PCSTR FunctionName, PCSTR Format, ...) { return TRUE; }
BOOL WINAPI SdbpCheckTagType(TAG tag, WORD type) { return (tag & TAG_TYPE_MASK) == type; }
BOOL WINAPI SdbIsNullGUID(CONST GUID *Guid) { return !Guid || IsEqualGUID(Guid, &GUID_NULL); }

BOOL WINAPI SdbpCheckTagIDType(PDB pdb, TAGID tagid, WORD type)
{
    TAG Tag = SdbGetTagFromTagID(pdb, tagid);

    return Tag != TAG_NULL && SdbpCheckTagType(Tag, type);
}

static void Put(const void *Data, ULONG Size)
{
    memcpy(Image + ImageSize, Data, Size);
    ImageSize += Size;
}

static TAGID PutTag(TAG Tag)
{
    TAGID Start = ImageSize;

    Put(&Tag, sizeof(Tag));
    return Start;
}

static TAGID PutDword(TAG Tag, DWORD Value)
{
    TAGID Start = PutTag(Tag);

    Put(&Value, sizeof(Value));
    return Start;
}

static TAGID PutString(TAG Tag, PCWSTR Text)
{
    TAGID Start = PutDword(Tag, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));

    Put(Text, (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR));
    return Start;
}

static void SetSize(TAGID Tag, DWORD Size) { memcpy(Image + Tag + sizeof(TAG), &Size, sizeof(Size)); }
static void End(TAGID List) { SetSize(List, ImageSize - List - sizeof(TAG) - sizeof(DWORD)); }

static void Begin(DWORD Major)
{
    DWORD Minor = 0;

    ImageSize = 0;
    memset(Image, 0, sizeof(Image));
    Put(&Major, sizeof(Major));
    Put(&Minor, sizeof(Minor));
    Put("sdbf", 4);
    memset(&Database, 0, sizeof(Database));
    Database.major = Major;
}

static void Load(void)
{
    memcpy(View + PAGE - ImageSize, Image, ImageSize);
    Database.data = View + PAGE - ImageSize;
    Database.size = ImageSize;
}

static BOOL Count(TAGID Parent, ULONG *Children)
{
    volatile BOOL Fault = FALSE;
    volatile ULONG Steps = 0;

    _SEH2_TRY
    {
        for (TAGID Child = SdbGetFirstChild(&Database, Parent); Child && Steps < MAX_STEPS;
             Child = SdbGetNextChild(&Database, Parent, Child))
        {
            ++Steps;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    *Children = Steps;
    return !Fault;
}

static void TestIntact(void)
{
    static const BYTE Data[] = { 1, 2, 3, 4 };
    TAGID List, Reference, String, Binary, Empty, Word, Item;
    WCHAR Text[8];
    BYTE Buffer[4] = { 0 };
    WORD Value = 77;
    ULONG Children;
    PWSTR Pointer;

    Begin(3);
    List = PutDword(TAG_DATABASE, 0);
    Reference = PutDword(TAG_NAME, 6);
    String = PutString(TAG_STRINGTABLE_ITEM, L"own");
    Binary = PutDword(TAG_EXE_ID, sizeof(Data));
    Put(Data, sizeof(Data));
    Empty = PutDword(TAG_EXE_ID, 0);
    Word = PutTag(TAG_TAG);
    Put(&Value, sizeof(Value));
    End(List);
    Database.stringtable = PutDword(TAG_STRINGTABLE, 0);
    Item = PutString(TAG_STRINGTABLE_ITEM, L"text");
    End(Database.stringtable);
    Load();

    HOST_CHECK(Count(TAGID_ROOT, &Children) && Children == 2);
    HOST_CHECK(Count(List, &Children) && Children == 5);
    HOST_CHECK(SdbFindFirstTag(&Database, List, TAG_EXE_ID) == Binary);
    HOST_CHECK(SdbFindNextTag(&Database, List, Binary) == Empty && !SdbFindNextTag(&Database, List, Empty));

    Pointer = SdbGetStringTagPtr(&Database, Reference);
    HOST_CHECK(Pointer == (PWSTR)(Database.data + Item + 6) && !wcscmp(Pointer, L"text"));
    Pointer = SdbGetStringTagPtr(&Database, String);
    HOST_CHECK(Pointer && !wcscmp(Pointer, L"own"));
    HOST_CHECK(!SdbGetStringTagPtr(&Database, Binary) && !SdbGetStringTagPtr(&Database, TAGID_NULL));
    HOST_CHECK(SdbReadStringTag(&Database, Reference, Text, 5) && !wcscmp(Text, L"text"));
    HOST_CHECK(SdbReadStringTag(&Database, String, Text, 8) && !wcscmp(Text, L"own"));
    HOST_CHECK(!SdbReadStringTag(&Database, Reference, Text, 4));

    HOST_CHECK(SdbReadBinaryTag(&Database, Binary, Buffer, sizeof(Buffer)) && !memcmp(Buffer, Data, sizeof(Data)));
    HOST_CHECK(!SdbReadBinaryTag(&Database, Binary, Buffer, 3) && !SdbReadBinaryTag(&Database, String, Buffer, 4));
    HOST_CHECK(SdbGetBinaryTagData(&Database, Binary) == Database.data + Binary + 6);
    HOST_CHECK_MSG(SdbReadBinaryTag(&Database, Empty, Buffer, sizeof(Buffer)), "empty data cannot be read");
    HOST_CHECK(SdbReadWORDTag(&Database, Word, 5) == 77 && SdbReadWORDTag(&Database, Binary, 5) == 5);
    HOST_CHECK(SdbReadDWORDTag(&Database, Word, 5) == 5);
}

static void CheckNoString(PCSTR What, TAGID Tag)
{
    volatile BOOL Fault = FALSE;
    volatile BOOL Read = FALSE;
    PWSTR Pointer = SdbGetStringTagPtr(&Database, Tag);
    WCHAR Text[PAGE];

    HOST_CHECK_MSG(!Pointer, "%s: pointer at offset %lld of %u", What, (long long)((PBYTE)Pointer - Database.data), ImageSize);
    _SEH2_TRY
    {
        Read = SdbReadStringTag(&Database, Tag, Text, _countof(Text));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault && !Read, "%s: read %d, memory fault %d", What, Read, Fault);
}

static void TestStrings(void)
{
    static const DWORD Offsets[] = { 0x10000000, 0x7fffffff, 0xfffffff0, 0xffffffff, 4096, 28, 22 };
    volatile BOOL Fault = FALSE;
    volatile BOOL Read = FALSE;
    WCHAR Text[PAGE];
    TAGID References[_countof(Offsets) + 1], Item, Broken;

    Begin(3);
    for (ULONG n = 0; n < _countof(Offsets); ++n)
        References[n] = PutDword(TAG_NAME, Offsets[n]);
    References[_countof(Offsets)] = PutDword(TAG_NAME, 0);
    Database.stringtable = PutDword(TAG_STRINGTABLE, 0);
    Item = PutString(TAG_STRINGTABLE_ITEM, L"text");
    PutDword(TAG_SIZE, 1);
    PutTag(TAG_STRINGTABLE_ITEM);
    Put("\2\0", 2);
    End(Database.stringtable);
    Load();
    HOST_CHECK(Item == Database.stringtable + 6);
    for (ULONG n = 0; n < _countof(References); ++n)
    {
        CHAR What[32];

        sprintf(What, "reference %#x", n < _countof(Offsets) ? Offsets[n] : 0);
        CheckNoString(What, References[n]);
    }
    Database.stringtable = 0;
    CheckNoString("no string table", References[0]);

    Begin(3);
    Broken = PutString(TAG_STRINGTABLE_ITEM, L"text");
    SetSize(Broken, 2 * PAGE - 2);
    Load();
    _SEH2_TRY
    {
        Read = SdbReadStringTag(&Database, Broken, Text, _countof(Text));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault && !Read, "string longer than the file: read %d, memory fault %d", Read, Fault);
}

static void TestBinary(void)
{
    TAGID Binary;
    BYTE Buffer[8];
    PBYTE Data;

    Begin(3);
    Binary = PutTag(TAG_EXE_ID);
    Load();
    Data = SdbGetBinaryTagData(&Database, Binary);
    HOST_CHECK_MSG(!Data, "binary data: pointer at offset %lld of %u", (long long)(Data - Database.data), ImageSize);
    HOST_CHECK(!SdbReadBinaryTag(&Database, Binary, Buffer, sizeof(Buffer)));

    Begin(3);
    Binary = PutDword(TAG_EXE_ID, 8);
    Put("1234", 4);
    Load();
    HOST_CHECK(!SdbReadBinaryTag(&Database, Binary, Buffer, sizeof(Buffer)));
}

static void TestChildren(void)
{
    static const DWORD Sizes[] = { 0xfffffffa, 0xffffffff, 0xfffffff9, 0xfffffff4, 0xfffffff0, 0x7fffffff, 1000 };
    ULONG Children;
    TAGID List, Child, Value;

    for (ULONG n = 0; n < _countof(Sizes); ++n)
    {
        Begin(3);
        List = PutDword(TAG_DATABASE, 0);
        PutDword(TAG_SIZE, 1);
        Child = PutDword(TAG_LAYER, 0);
        PutDword(TAG_SIZE, 1);
        End(List);
        SetSize(Child, Sizes[n]);
        Load();
        HOST_CHECK_MSG(Count(List, &Children) && Children == 2, "child of size %#x: %u children", Sizes[n], Children);
        HOST_CHECK_MSG(!SdbFindNextTag(&Database, List, Child), "child of size %#x: found another", Sizes[n]);
    }

    for (DWORD Extra = 0; Extra <= 7; ++Extra)
    {
        Begin(3);
        List = PutDword(TAG_LAYER, 0);
        PutDword(TAG_SIZE, 1);
        PutDword(TAG_SIZE, 2);
        SetSize(List, 12 + Extra);
        Load();
        HOST_CHECK_MSG(Count(List, &Children) && Children == 2, "list %u bytes longer than the file: %u children", Extra, Children);
    }

    Begin(3);
    List = PutDword(TAG_LAYER, 0);
    PutDword(TAG_SIZE, 1);
    Value = PutDword(TAG_SIZE, 2);
    Load();
    HOST_CHECK_MSG(Count(List, &Children) && Children == 0, "empty list: %u children", Children);
    HOST_CHECK(Count(TAGID_ROOT, &Children) && Children == 3);
    HOST_CHECK(!SdbGetFirstChild(&Database, Value));
    HOST_CHECK_MSG(!SdbGetNextChild(&Database, Value, List), "a number has children");

    Begin(3);
    Load();
    HOST_CHECK(Count(TAGID_ROOT, &Children) && Children == 0);
}

static void TestPadding(void)
{
    for (DWORD Major = 1; Major <= 3; ++Major)
    {
        TAGID Last;
        ULONG Children;

        Begin(Major);
        PutDword(TAG_EXE_ID, 3);
        Put("123", Major == 1 ? 3 : 4);
        Last = PutDword(TAG_SIZE, 9);
        Load();
        HOST_CHECK_MSG(Count(TAGID_ROOT, &Children) && Children == 2 &&
                       SdbFindFirstTag(&Database, TAGID_ROOT, TAG_SIZE) == Last,
                       "version %u, data of 3 bytes: %u children", Major, Children);
    }
}

int main(void)
{
    View = mmap(NULL, 2 * PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(View + PAGE, PAGE, PROT_NONE);
    TestIntact();
    TestStrings();
    TestBinary();
    TestChildren();
    TestPadding();
    return HOST_CHECK_DONE();
}
