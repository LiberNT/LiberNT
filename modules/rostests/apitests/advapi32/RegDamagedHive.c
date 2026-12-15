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

static BOOL DamageFile(PCWSTR Path, VOID (*Damage)(PHIVE_FILE Hive))
{
    HIVE_FILE Hive = { 0 };
    ULONG Sum = 0, Index;
    BOOL Ret = FALSE;
    HANDLE File;
    DWORD Done;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Hive.Size = GetFileSize(File, NULL);
    Hive.Data = HeapAlloc(GetProcessHeap(), 0, Hive.Size);
    if (Hive.Data && ReadFile(File, Hive.Data, Hive.Size, &Done, NULL) && Done == Hive.Size && Hive.Size > 2 * HIVE_BLOCK - 1 &&
        !memcmp(Hive.Data, "regf", 4))
    {
        Hive.First = FindKey(&Hive, "First");
        Hive.Second = FindKey(&Hive, "Second");
        if (Hive.First && Hive.Second && CellAt(&Hive, *Field(Hive.First, KEY_SECURITY)))
        {
            Damage(&Hive);
            for (Index = 0; Index < HIVE_CHECKSUM; Index += sizeof(ULONG))
                Sum ^= *Field(Hive.Data, Index);
            *Field(Hive.Data, HIVE_CHECKSUM) = Sum == 0 ? 1 : Sum == 0xFFFFFFFF ? 0xFFFFFFFE : Sum;
            SetFilePointer(File, 0, NULL, FILE_BEGIN);
            Ret = WriteFile(File, Hive.Data, Hive.Size, &Done, NULL) && Done == Hive.Size;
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

START_TEST(RegDamagedHive)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    char **Arguments;
    ULONG Index, Only = ARRAYSIZE(Tests);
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
        if (Only < ARRAYSIZE(Tests) && Index != Only)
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
    ok(RemoveDirectoryW(Directory), "remove the directory: %lu\n", GetLastError());
}
