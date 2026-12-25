/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that an application hive with a damaged cell is repaired or refused
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/setypes.h>

#define SOURCE_KEY L"Software\\LiberNTDamagedSource"

/* The file starts with a block of 4096 bytes, and cells are named by their offset after it ("regf" format) */
#define HIVE_BLOCK 4096
#define HIVE_MINOR 0x18
#define HIVE_ROOT 0x24
#define HIVE_CHECKSUM 0x1FC

/* Offsets in a key cell, after the size of the cell */
#define KEY_FLAGS 0x02
#define KEY_SUBKEY_LIST 0x1C
#define KEY_VALUE_COUNT 0x24
#define KEY_VALUE_LIST 0x28
#define KEY_SECURITY 0x2C
#define KEY_CLASS 0x30
#define KEY_CLASS_LENGTH 0x4A

#define SECURITY_REFERENCES 0x0C
#define SECURITY_LENGTH 0x10

#define KEY_HIVE_EXIT_FLAG 0x0002

typedef struct _HIVE_FILE
{
    PUCHAR Data;
    DWORD Size;
    PUCHAR First;
    PUCHAR Second;
} HIVE_FILE, *PHIVE_FILE;

static ULONG *Field(PUCHAR Cell, ULONG Offset)
{
    return (ULONG *)(Cell + Offset);
}

static PUCHAR CellAt(PHIVE_FILE Hive, ULONG Index)
{
    return Index < Hive->Size - HIVE_BLOCK ? Hive->Data + HIVE_BLOCK + Index + sizeof(LONG) : NULL;
}

static VOID NoDamage(PHIVE_FILE Hive)
{
}

static VOID ValueListOutside(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_LIST) = 0x00400020;
}

static VOID ValueListIsKey(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_LIST) = (ULONG)(Hive->First - Hive->Data) - HIVE_BLOCK - sizeof(LONG);
}

static VOID ValueListInsideCell(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_LIST) += 4;
}

static VOID ValueListShared(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_LIST) = *Field(Hive->Second, KEY_VALUE_LIST);
}

static VOID ValueCountWraps(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_COUNT) = 0x40000001;
}

static VOID ValueListUncounted(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_VALUE_COUNT) = 0;
    *Field(Hive->First, KEY_VALUE_LIST) = 0x21;
}

static VOID SubkeyListOutside(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_SUBKEY_LIST) = 0x00400020;
}

static VOID ClassOutside(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_CLASS) = 0x00400020;
}

static VOID ClassTooLong(PHIVE_FILE Hive)
{
    *(USHORT *)(Hive->First + KEY_CLASS_LENGTH) = 0x7000;
}

static VOID SecurityOutside(PHIVE_FILE Hive)
{
    *Field(Hive->First, KEY_SECURITY) = 0x00400020;
}

static VOID SecurityTooLong(PHIVE_FILE Hive)
{
    *Field(CellAt(Hive, *Field(Hive->First, KEY_SECURITY)), SECURITY_LENGTH) = 0x10000;
}

static VOID SecurityUncounted(PHIVE_FILE Hive)
{
    *Field(CellAt(Hive, *Field(Hive->First, KEY_SECURITY)), SECURITY_REFERENCES) = 1;
}

static VOID LeadsElsewhere(PHIVE_FILE Hive)
{
    *(USHORT *)(Hive->First + KEY_FLAGS) |= KEY_HIVE_EXIT_FLAG;
}

/* A value of LARGE_SIZE bytes in three segments, from minor version 4 on ("db" format) */
#define VALUE_LENGTH 0x04
#define VALUE_DATA 0x08
#define VALUE_NAME 0x14
#define LARGE_SIZE 40000
#define SEGMENT_SIZE 16344
#define SEGMENT_COUNT 3
#define SEGMENT_CELL (SEGMENT_SIZE + 8)
#define SAVED_SIZE 70000

typedef struct _LARGE_VALUE
{
    PHIVE_FILE Hive;
    PUCHAR Big;
    PUCHAR List;
    PUCHAR Segments[SEGMENT_COUNT];
} LARGE_VALUE, *PLARGE_VALUE;

static ULONG IndexOf(PLARGE_VALUE Value, PUCHAR Cell)
{
    return (ULONG)(Cell - Value->Hive->Data) - HIVE_BLOCK - sizeof(LONG);
}

static VOID SplitCell(PUCHAR Cell, LONG Size)
{
    LONG *Header = (LONG *)Cell - 1;
    LONG Total = abs(*Header);

    *Header = -Size;
    *(LONG *)((PUCHAR)Header + Size) = Total - Size;
}

static VOID LargeWhole(PLARGE_VALUE Value)
{
}

static VOID LargeSignature(PLARGE_VALUE Value)
{
    Value->Big[0] = 'x';
}

static VOID LargeNoSegments(PLARGE_VALUE Value)
{
    *(USHORT *)(Value->Big + 2) = 0;
}

static VOID LargeFewSegments(PLARGE_VALUE Value)
{
    *(USHORT *)(Value->Big + 2) = SEGMENT_COUNT - 1;
}

static VOID LargeManySegments(PLARGE_VALUE Value)
{
    *(USHORT *)(Value->Big + 2) = 1000;
}

static VOID LargeSpareSegment(PLARGE_VALUE Value)
{
    PUCHAR Spare = Value->Segments[SEGMENT_COUNT - 1] + SEGMENT_CELL;

    SplitCell(Spare, SEGMENT_CELL);
    *Field(Value->List, SEGMENT_COUNT * sizeof(ULONG)) = IndexOf(Value, Spare);
    *(USHORT *)(Value->Big + 2) = SEGMENT_COUNT + 1;
}

static VOID LargeListOutside(PLARGE_VALUE Value)
{
    *Field(Value->Big, 4) = 0x00400020;
}

static VOID LargeListIsBig(PLARGE_VALUE Value)
{
    *Field(Value->Big, 4) = IndexOf(Value, Value->Big);
}

static VOID LargeListShort(PLARGE_VALUE Value)
{
    SplitCell(Value->List, 8);
}

static VOID LargeSegmentNone(PLARGE_VALUE Value)
{
    *Field(Value->List, sizeof(ULONG)) = 0xFFFFFFFF;
}

static VOID LargeSegmentOutside(PLARGE_VALUE Value)
{
    *Field(Value->List, sizeof(ULONG)) = 0x00400020;
}

static VOID LargeSegmentTwice(PLARGE_VALUE Value)
{
    *Field(Value->List, sizeof(ULONG)) = *Field(Value->List, 0);
}

static VOID LargeSegmentShort(PLARGE_VALUE Value)
{
    SplitCell(Value->Segments[1], 4096);
}

static const struct
{
    PCSTR Name;
    VOID (*Damage)(PLARGE_VALUE Value);
    BOOL Kept;
} LargeTests[] =
{
    { "large value", LargeWhole, TRUE },
    { "large value without its signature", LargeSignature, FALSE },
    { "large value without segments", LargeNoSegments, FALSE },
    { "large value with too few segments", LargeFewSegments, FALSE },
    { "large value with more segments than its list", LargeManySegments, FALSE },
    { "large value with a spare segment", LargeSpareSegment, FALSE },
    { "large value with a list outside of the hive", LargeListOutside, FALSE },
    { "large value with itself as its list", LargeListIsBig, FALSE },
    { "large value with a short list", LargeListShort, FALSE },
    { "large value with an empty segment", LargeSegmentNone, FALSE },
    { "large value with a segment outside of the hive", LargeSegmentOutside, FALSE },
    { "large value with a segment used twice", LargeSegmentTwice, FALSE },
    { "large value with a short segment", LargeSegmentShort, FALSE },
};

/* What a key still has after the repair */
typedef struct _KEY_LEFT
{
    DWORD Class;
    DWORD Subkeys;
    DWORD Values;
} KEY_LEFT;

#define WHOLE { 7, 1, 4 }

static const struct
{
    PCSTR Name;
    VOID (*Damage)(PHIVE_FILE Hive);
    LONG Load;
    KEY_LEFT First;
    KEY_LEFT Second;
} Tests[] =
{
    { "no damage", NoDamage, ERROR_SUCCESS, WHOLE, WHOLE },
    { "value list outside of the hive", ValueListOutside, ERROR_SUCCESS, { 7, 1, 0 }, WHOLE },
    { "value list is the key itself", ValueListIsKey, ERROR_SUCCESS, { 7, 1, 0 }, WHOLE },
    { "value list inside of a cell", ValueListInsideCell, ERROR_SUCCESS, { 7, 1, 0 }, WHOLE },
    { "value list of another key", ValueListShared, ERROR_SUCCESS, WHOLE, { 7, 1, 0 } },
    { "value count that wraps", ValueCountWraps, ERROR_SUCCESS, { 7, 1, 0 }, WHOLE },
    { "value list without values", ValueListUncounted, ERROR_SUCCESS, { 7, 1, 0 }, WHOLE },
    { "subkey list outside of the hive", SubkeyListOutside, ERROR_SUCCESS, { 7, 0, 4 }, WHOLE },
    { "class outside of the hive", ClassOutside, ERROR_SUCCESS, { 0, 1, 4 }, WHOLE },
    { "class longer than its cell", ClassTooLong, ERROR_SUCCESS, { 0, 1, 4 }, WHOLE },
    { "security outside of the hive", SecurityOutside, ERROR_SUCCESS, WHOLE, WHOLE },
    /* All keys share this one, and the root has no parent that could give it another */
    { "security longer than its cell", SecurityTooLong, ERROR_BADDB, WHOLE, WHOLE },
    { "security with too few references", SecurityUncounted, ERROR_SUCCESS, WHOLE, WHOLE },
    { "key that leads into another hive", LeadsElsewhere, ERROR_SUCCESS, WHOLE, WHOLE },
};

/* First and Second have a class, values, and a subkey each */
static BOOL SaveTestHive(PCWSTR Path)
{
    static const PCWSTR Names[] = { L"First", L"Second" };
    WCHAR Class[] = L"A class", Text[] = L"Some text that does not fit into the value";
    BOOLEAN WasEnabled, Ignored;
    HKEY Source, Key, Sub;
    DWORD Index, Value;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SOURCE_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Source, NULL);
    ok(Error == ERROR_SUCCESS, "create the source: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        Error = RegCreateKeyExW(Source, Names[Index], 0, Class, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
        ok(Error == ERROR_SUCCESS, "create a key: %ld\n", Error);
        if (Error != ERROR_SUCCESS)
            continue;
        for (Value = 0; Value < 4; Value++)
        {
            WCHAR Name[] = L"Value0";

            Name[5] += (WCHAR)Value;
            RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, sizeof(Text));
        }
        if (RegCreateKeyExW(Key, L"Sub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Sub, NULL) == ERROR_SUCCESS)
            RegCloseKey(Sub);
        RegCloseKey(Key);
    }

    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &WasEnabled);
    Error = RegSaveKeyW(Source, Path, NULL);
    ok(Error == ERROR_SUCCESS, "save the source: %ld\n", Error);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, WasEnabled, FALSE, &Ignored);
    RegDeleteTreeW(Source, NULL);
    RegCloseKey(Source);
    RegDeleteKeyW(HKEY_CURRENT_USER, SOURCE_KEY);
    return Error == ERROR_SUCCESS;
}

static PUCHAR FindKey(PHIVE_FILE Hive, PCSTR Name)
{
    ULONG Offset, Length = (ULONG)strlen(Name);

    for (Offset = 0; Offset + 0x60 < Hive->Size - HIVE_BLOCK; Offset += 8)
    {
        PUCHAR Cell = CellAt(Hive, Offset);

        if (*(LONG *)(Cell - sizeof(LONG)) < 0 && !memcmp(Cell, "nk", 2) && *(USHORT *)(Cell + 0x48) == Length &&
            !memcmp(Cell + 0x4C, Name, Length))
        {
            return Cell;
        }
    }
    return NULL;
}

static BOOL ReadHiveFile(HANDLE File, PHIVE_FILE Hive)
{
    DWORD Done;

    Hive->Size = GetFileSize(File, NULL);
    Hive->Data = HeapAlloc(GetProcessHeap(), 0, Hive->Size);
    return Hive->Data && ReadFile(File, Hive->Data, Hive->Size, &Done, NULL) && Done == Hive->Size &&
           Hive->Size > 2 * HIVE_BLOCK - 1 && !memcmp(Hive->Data, "regf", 4);
}

static BOOL WriteHiveFile(HANDLE File, PHIVE_FILE Hive)
{
    ULONG Sum = 0, Index;
    DWORD Done;

    for (Index = 0; Index < HIVE_CHECKSUM; Index += sizeof(ULONG))
        Sum ^= *Field(Hive->Data, Index);
    *Field(Hive->Data, HIVE_CHECKSUM) = Sum == 0 ? 1 : Sum == 0xFFFFFFFF ? 0xFFFFFFFE : Sum;
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    return WriteFile(File, Hive->Data, Hive->Size, &Done, NULL) && Done == Hive->Size;
}

static BOOL DamageFile(PCWSTR Path, VOID (*Damage)(PHIVE_FILE Hive))
{
    HIVE_FILE Hive = { 0 };
    BOOL Ret = FALSE;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (ReadHiveFile(File, &Hive))
    {
        Hive.First = FindKey(&Hive, "First");
        Hive.Second = FindKey(&Hive, "Second");
        if (Hive.First && Hive.Second && CellAt(&Hive, *Field(Hive.First, KEY_SECURITY)))
        {
            Damage(&Hive);
            Ret = WriteHiveFile(File, &Hive);
        }
    }
    HeapFree(GetProcessHeap(), 0, Hive.Data);
    CloseHandle(File);
    return Ret;
}

static VOID FillLarge(PUCHAR Data, ULONG Size)
{
    ULONG Index;

    for (Index = 0; Index < Size; Index++)
        Data[Index] = (UCHAR)(Index / 251 + Index % 251);
}

/* A value saved in one cell is laid out again in the same place as a list of segments */
static BOOL MakeLargeFile(PCWSTR Path, VOID (*Damage)(PLARGE_VALUE Value))
{
    HIVE_FILE Hive = { 0 };
    LARGE_VALUE Value = { &Hive };
    PUCHAR Cell = NULL, Data = NULL;
    BOOL Ret = FALSE;
    HANDLE File;
    ULONG Index;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (ReadHiveFile(File, &Hive))
    {
        for (Index = 0; !Cell && Index + 0x40 < Hive.Size - HIVE_BLOCK; Index += 8)
        {
            Cell = CellAt(&Hive, Index);
            if (*(LONG *)(Cell - sizeof(LONG)) >= 0 || memcmp(Cell, "vk", 2) || memcmp(Cell + VALUE_NAME, "Large", 5))
                Cell = NULL;
        }
        if (Cell)
            Data = CellAt(&Hive, *Field(Cell, VALUE_DATA));
        if (Data && *(LONG *)(Data - sizeof(LONG)) <= -SAVED_SIZE)
        {
            *Field(Hive.Data, HIVE_MINOR) = 5;
            *Field(Cell, VALUE_LENGTH) = LARGE_SIZE;
            Value.Big = Data;
            SplitCell(Value.Big, 16);
            Value.List = Value.Big + 16;
            SplitCell(Value.List, 32);
            Value.Segments[0] = Value.List + 32;
            for (Index = 0; Index < SEGMENT_COUNT; Index++)
            {
                if (Index != 0)
                    Value.Segments[Index] = Value.Segments[Index - 1] + SEGMENT_CELL;
                SplitCell(Value.Segments[Index], SEGMENT_CELL);
            }
            memcpy(Value.Big, "db", 2);
            *(USHORT *)(Value.Big + 2) = SEGMENT_COUNT;
            *Field(Value.Big, 4) = IndexOf(&Value, Value.List);
            for (Index = 0; Index < SEGMENT_COUNT; Index++)
                *Field(Value.List, Index * sizeof(ULONG)) = IndexOf(&Value, Value.Segments[Index]);
            Data = HeapAlloc(GetProcessHeap(), 0, LARGE_SIZE);
            if (Data)
            {
                FillLarge(Data, LARGE_SIZE);
                for (Index = 0; Index < SEGMENT_COUNT; Index++)
                    memcpy(Value.Segments[Index], Data + Index * SEGMENT_SIZE,
                           Index == SEGMENT_COUNT - 1 ? LARGE_SIZE % SEGMENT_SIZE : SEGMENT_SIZE);
                HeapFree(GetProcessHeap(), 0, Data);
                Damage(&Value);
                Ret = WriteHiveFile(File, &Hive);
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Hive.Data);
    CloseHandle(File);
    return Ret;
}

static VOID DeleteHive(PCWSTR Path)
{
    static const PCWSTR Suffixes[] = { L"", L".LOG", L".LOG1", L".LOG2" };
    WCHAR Name[MAX_PATH];
    ULONG Index, Attempt;

    for (Index = 0; Index < ARRAYSIZE(Suffixes); Index++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s%s", Path, Suffixes[Index]);
        SetFileAttributesW(Name, FILE_ATTRIBUTE_NORMAL);
        for (Attempt = 0; Attempt < 20 && !DeleteFileW(Name) && GetLastError() != ERROR_FILE_NOT_FOUND; Attempt++)
            Sleep(100);
    }
}

/* Reads what is left, adds something, and deletes it all */
static VOID UseKey(HKEY Root, PCWSTR Name, const KEY_LEFT *Left, PCSTR Test)
{
    static const WCHAR Written[] = L"written";
    static UCHAR Buffer[0x10000];
    WCHAR Class[MAX_PATH], Value[MAX_PATH];
    DWORD Size, ClassLength = ARRAYSIZE(Class), Subkeys = 0, Values = 0, Index = 0, Length;
    HKEY Key, Sub;
    LONG Error;

    Error = RegOpenKeyExW(Root, Name, 0, KEY_ALL_ACCESS, &Key);
    ok(Error == ERROR_SUCCESS, "%s: open %ls: %ld\n", Test, Name, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegQueryInfoKeyW(Key, Class, &ClassLength, NULL, &Subkeys, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s: query %ls: %ld\n", Test, Name, Error);
    ok(ClassLength == Left->Class && Subkeys == Left->Subkeys && Values == Left->Values,
       "%s: %ls has a class of %lu characters, %lu subkeys and %lu values\n", Test, Name, ClassLength, Subkeys, Values);
    do
    {
        Length = ARRAYSIZE(Value);
        Size = sizeof(Buffer);
        Error = RegEnumValueW(Key, Index, Value, &Length, NULL, NULL, Buffer, &Size);
    } while (Error == ERROR_SUCCESS && ++Index < 100);
    ok(Error == ERROR_NO_MORE_ITEMS && Index == Left->Values, "%s: %ls gave %lu values: %ld\n", Test, Name, Index, Error);

    Size = sizeof(Buffer);
    Error = RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Buffer, &Size);
    ok(Error == ERROR_SUCCESS && IsValidSecurityDescriptor(Buffer), "%s: security of %ls: %ld\n", Test, Name, Error);

    Error = RegSetValueExW(Key, L"New", 0, REG_SZ, (const BYTE *)Written, sizeof(Written));
    ok(Error == ERROR_SUCCESS, "%s: set a value of %ls: %ld\n", Test, Name, Error);
    Error = RegCreateKeyExW(Key, L"NewSub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Sub, NULL);
    ok(Error == ERROR_SUCCESS, "%s: create a key in %ls: %ld\n", Test, Name, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Sub);
    RegCloseKey(Key);
    Error = RegDeleteTreeW(Root, Name);
    ok(Error == ERROR_SUCCESS, "%s: delete %ls: %ld\n", Test, Name, Error);
}

static BOOL SaveKey(HKEY Key, PCWSTR Path)
{
    BOOLEAN WasEnabled, Ignored;
    LONG Error;

    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &WasEnabled);
    Error = RegSaveKeyW(Key, Path, NULL);
    ok(Error == ERROR_SUCCESS, "save the key: %ld\n", Error);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, WasEnabled, FALSE, &Ignored);
    return Error == ERROR_SUCCESS;
}

static BOOL SaveLargeHive(PCWSTR Path)
{
    static UCHAR Data[SAVED_SIZE];
    BOOL Ret = FALSE;
    HKEY Source;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SOURCE_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Source, NULL);
    ok(Error == ERROR_SUCCESS, "create the source: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = RegSetValueExW(Source, L"Large", 0, REG_BINARY, Data, sizeof(Data));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Source, L"Other", 0, REG_BINARY, Data, 16);
    ok(Error == ERROR_SUCCESS, "set the values: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        Ret = SaveKey(Source, Path);
    RegCloseKey(Source);
    RegDeleteKeyW(HKEY_CURRENT_USER, SOURCE_KEY);
    return Ret;
}

static VOID CheckLarge(HKEY Key, BOOL Kept, PCSTR Test, PCSTR When)
{
    static UCHAR Data[LARGE_SIZE + 1], Expected[LARGE_SIZE];
    DWORD Size = sizeof(Data), Type;
    LONG Error;

    FillLarge(Expected, sizeof(Expected));
    Error = RegQueryValueExW(Key, L"Large", NULL, &Type, Data, &Size);
    ok(Error == (Kept ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND), "%s: %s, read the value: %ld\n", Test, When, Error);
    if (Error == ERROR_SUCCESS)
        ok(Size == LARGE_SIZE && !memcmp(Data, Expected, LARGE_SIZE), "%s: %s, got other data (%lu bytes)\n", Test, When, Size);
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"Other", NULL, &Type, Data, &Size);
    ok(Error == ERROR_SUCCESS && Size == 16, "%s: %s, read the other value: %ld, %lu bytes\n", Test, When, Error, Size);
}

static VOID TestLargeValue(PCWSTR Path, PCWSTR SavedPath, ULONG Index)
{
    static UCHAR Data[LARGE_SIZE];
    PCSTR Test = LargeTests[Index].Name;
    HKEY Root = NULL, Saved = NULL;
    LONG Error;

    DeleteHive(Path);
    DeleteHive(SavedPath);
    if (!SaveLargeHive(Path) || !MakeLargeFile(Path, LargeTests[Index].Damage))
    {
        ok(FALSE, "%s: could not make the hive\n", Test);
        DeleteHive(Path);
        return;
    }

    Error = RegLoadAppKeyW(Path, &Root, KEY_ALL_ACCESS, 0, 0);
    ok(Error == ERROR_SUCCESS, "%s: load: %ld\n", Test, Error);
    if (Error == ERROR_SUCCESS)
    {
        CheckLarge(Root, LargeTests[Index].Kept, Test, "loaded");
        if (SaveKey(Root, SavedPath))
        {
            Error = RegLoadAppKeyW(SavedPath, &Saved, KEY_ALL_ACCESS, 0, 0);
            ok(Error == ERROR_SUCCESS, "%s: load the saved hive: %ld\n", Test, Error);
            if (Error == ERROR_SUCCESS)
            {
                CheckLarge(Saved, LargeTests[Index].Kept, Test, "saved");
                RegCloseKey(Saved);
            }
        }

        FillLarge(Data, sizeof(Data));
        Error = RegSetValueExW(Root, L"Large", 0, REG_BINARY, Data, sizeof(Data));
        ok(Error == ERROR_SUCCESS, "%s: write the value: %ld\n", Test, Error);
        CheckLarge(Root, TRUE, Test, "written");
        Error = RegDeleteValueW(Root, L"Large");
        ok(Error == ERROR_SUCCESS, "%s: delete the value: %ld\n", Test, Error);
        CheckLarge(Root, FALSE, Test, "deleted");
        RegCloseKey(Root);
    }
    DeleteHive(Path);
    DeleteHive(SavedPath);
}

START_TEST(RegDamagedHive)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], SavedPath[MAX_PATH];
    char **Arguments;
    ULONG Index, Only = ARRAYSIZE(Tests) + ARRAYSIZE(LargeTests);
    HKEY Root;
    LONG Error;

    /* One case can be named by its number */
    if (winetest_get_mainargs(&Arguments) > 2)
        Only = atoi(Arguments[2]);

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchCatW(Directory, ARRAYSIZE(Directory), L"LiberNTDamagedHive");
    CreateDirectoryW(Directory, NULL);
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        if (Only < ARRAYSIZE(Tests) + ARRAYSIZE(LargeTests) && Index != Only)
            continue;
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%lu.hiv", Directory, Index);
        DeleteHive(Path);
        if (!SaveTestHive(Path) || !DamageFile(Path, Tests[Index].Damage))
        {
            ok(FALSE, "%s: could not make the hive\n", Tests[Index].Name);
            DeleteHive(Path);
            continue;
        }

        Root = NULL;
        Error = RegLoadAppKeyW(Path, &Root, KEY_ALL_ACCESS, 0, 0);
        ok(Error == Tests[Index].Load, "%s: load: %ld\n", Tests[Index].Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            UseKey(Root, L"First", &Tests[Index].First, Tests[Index].Name);
            UseKey(Root, L"Second", &Tests[Index].Second, Tests[Index].Name);
            RegCloseKey(Root);
        }
        DeleteHive(Path);
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\large.hiv", Directory);
    StringCchPrintfW(SavedPath, ARRAYSIZE(SavedPath), L"%s\\saved.hiv", Directory);
    for (Index = 0; Index < ARRAYSIZE(LargeTests); Index++)
    {
        if (Only >= ARRAYSIZE(Tests) + ARRAYSIZE(LargeTests) || Index + ARRAYSIZE(Tests) == Only)
            TestLargeValue(Path, SavedPath, Index);
    }
    ok(RemoveDirectoryW(Directory), "remove the directory: %lu\n", GetLastError());
}
