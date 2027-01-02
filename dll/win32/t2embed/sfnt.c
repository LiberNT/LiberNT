/*
 * PROJECT:     LiberNT Embedded font library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Validation, extraction and renaming of TrueType and OpenType fonts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_private.h"

#define SFNT_VERSION_TRUETYPE 0x00010000
#define SFNT_VERSION_CFF      SFNT_TAG('O', 'T', 'T', 'O')

#define SFNT_HEADER_SIZE     12
#define SFNT_ENTRY_SIZE      16
#define NAME_HEADER_SIZE     6
#define NAME_RECORD_SIZE     12
#define MAX_NAME_TABLE_SIZE  0x20000
#define MAX_NAME_STRING_SIZE 0xFFFF
#define MAX_NAME_RECORDS     ((MAX_NAME_STRING_SIZE - NAME_HEADER_SIZE) / NAME_RECORD_SIZE)
#define MAX_TABLES           256

#define PLATFORM_UNICODE 0
#define PLATFORM_MAC     1
#define PLATFORM_WINDOWS 3

#define NAME_ID_UNIQUE 3

typedef struct
{
    USHORT Platform;
    USHORT Encoding;
    USHORT Language;
    USHORT NameId;
    USHORT Length;
    const BYTE *String;
} NAME_RECORD;

typedef struct
{
    BYTE Table[MAX_NAME_TABLE_SIZE];
    BYTE String[MAX_NAME_TABLE_SIZE];
    struct
    {
        USHORT Offset;
        USHORT Length;
    } Unique[MAX_NAME_RECORDS];
} NAME_BUILDER;

static void PutBe16(BYTE *Data, USHORT Value)
{
    Data[0] = (BYTE)(Value >> 8);
    Data[1] = (BYTE)Value;
}

static void PutBe32(BYTE *Data, ULONG Value)
{
    PutBe16(Data, (USHORT)(Value >> 16));
    PutBe16(Data + 2, (USHORT)Value);
}

static ULONG AlignUp4(ULONG Value)
{
    return (Value + 3) & ~3u;
}

static ULONG GetChecksum(const BYTE *Data, ULONG Size)
{
    ULONG Sum = 0, i;

    for (i = 0; i < Size; i++)
        Sum += (ULONG)Data[i] << (24 - 8 * (i & 3));
    return Sum;
}

static ULONG GetDirectorySize(const BYTE *Font)
{
    return SFNT_HEADER_SIZE + (ULONG)GetBe16(Font + 4) * SFNT_ENTRY_SIZE;
}

BOOL SfntCheckDirectory(const BYTE *Font, ULONG FontSize)
{
    return FontSize >= SFNT_HEADER_SIZE && GetBe16(Font + 4) && GetDirectorySize(Font) <= FontSize;
}

const BYTE *SfntFindTable(const BYTE *Font, ULONG FontSize, ULONG Tag, ULONG MinimumSize, ULONG *TableSize)
{
    ULONG i, Offset, Size;

    if (!SfntCheckDirectory(Font, FontSize))
        return NULL;

    for (i = SFNT_HEADER_SIZE; i < GetDirectorySize(Font); i += SFNT_ENTRY_SIZE)
    {
        if (GetBe32(Font + i) != Tag)
            continue;

        Offset = GetBe32(Font + i + 8);
        Size = GetBe32(Font + i + 12);
        if (Offset > FontSize || Size > FontSize - Offset || Size < MinimumSize)
            return NULL;
        if (TableSize)
            *TableSize = Size;
        return Font + Offset;
    }
    return NULL;
}

BOOL SfntCheckTables(const BYTE *Font, ULONG FontSize)
{
    static const struct
    {
        ULONG Tag;
        ULONG MinimumSize;
    } Required[] =
    {
        { TAG_HEAD, 54 },
        { SFNT_TAG('h', 'h', 'e', 'a'), 36 },
        { SFNT_TAG('m', 'a', 'x', 'p'), 6 },
        { TAG_NAME, NAME_HEADER_SIZE },
    };
    ULONG i, j, Offset;

    if (!SfntCheckDirectory(Font, FontSize))
        return FALSE;
    if (GetBe16(Font + 4) > MAX_TABLES)
        return FALSE;
    if (GetBe32(Font) != SFNT_VERSION_TRUETYPE && GetBe32(Font) != SFNT_VERSION_CFF)
        return FALSE;

    for (i = SFNT_HEADER_SIZE; i < GetDirectorySize(Font); i += SFNT_ENTRY_SIZE)
    {
        Offset = GetBe32(Font + i + 8);
        if ((Offset & 3) || Offset < GetDirectorySize(Font) || Offset > FontSize)
            return FALSE;
        if (GetBe32(Font + i + 12) > FontSize - Offset)
            return FALSE;
        for (j = SFNT_HEADER_SIZE; j < i; j += SFNT_ENTRY_SIZE)
        {
            if (GetBe32(Font + i) == GetBe32(Font + j))
                return FALSE;
        }
    }

    for (i = 0; i < ARRAYSIZE(Required); i++)
    {
        if (!SfntFindTable(Font, FontSize, Required[i].Tag, Required[i].MinimumSize, NULL))
            return FALSE;
    }
    return TRUE;
}

BOOL SfntIsCollection(const BYTE *Font, ULONG FontSize)
{
    return FontSize >= SFNT_HEADER_SIZE && GetBe32(Font) == TAG_TTC;
}

static const BYTE *GetFaceDirectory(const BYTE *Font, ULONG FontSize, ULONG Index)
{
    ULONG Offset;

    if (Index >= GetBe32(Font + 8) || Index >= (FontSize - SFNT_HEADER_SIZE) / 4)
        return NULL;

    Offset = GetBe32(Font + SFNT_HEADER_SIZE + Index * 4);
    if (Offset > FontSize || FontSize - Offset < SFNT_HEADER_SIZE)
        return NULL;
    if (GetDirectorySize(Font + Offset) > FontSize - Offset)
        return NULL;
    return Font + Offset;
}

static BOOL IsSameTable(const BYTE *Font, ULONG FontSize, const BYTE *Directory, ULONG Tag, const BYTE *Table, ULONG TableSize)
{
    ULONG i, Offset;

    for (i = SFNT_HEADER_SIZE; i < GetDirectorySize(Directory); i += SFNT_ENTRY_SIZE)
    {
        if (GetBe32(Directory + i) != Tag)
            continue;

        Offset = GetBe32(Directory + i + 8);
        if (GetBe32(Directory + i + 12) != TableSize || Offset > FontSize || TableSize > FontSize - Offset)
            return FALSE;
        return !memcmp(Font + Offset, Table, TableSize);
    }
    return FALSE;
}

BOOL SfntFindFace(const BYTE *Font, ULONG FontSize, const BYTE *Head, ULONG HeadSize, const BYTE *Name, ULONG NameSize, ULONG *Index)
{
    const BYTE *Directory;
    ULONG i;

    for (i = 0; i < GetBe32(Font + 8); i++)
    {
        Directory = GetFaceDirectory(Font, FontSize, i);
        if (!Directory)
            return FALSE;
        if (IsSameTable(Font, FontSize, Directory, TAG_HEAD, Head, HeadSize) &&
            IsSameTable(Font, FontSize, Directory, TAG_NAME, Name, NameSize))
        {
            *Index = i;
            return TRUE;
        }
    }
    return FALSE;
}

LONG SfntExtractFace(const BYTE *Font, ULONG FontSize, ULONG Index, BYTE **Face, ULONG *FaceSize)
{
    const BYTE *Directory;
    ULONG i, Offset, Size, DirectorySize, Total;
    BYTE *Data;

    if (Index >= GetBe32(Font + 8))
        return E_TTC_INDEX_OUT_OF_RANGE;

    Directory = GetFaceDirectory(Font, FontSize, Index);
    if (!Directory)
        return E_ERRORREADINGFONTDATA;

    DirectorySize = GetDirectorySize(Directory);
    Total = DirectorySize;
    for (i = SFNT_HEADER_SIZE; i < DirectorySize; i += SFNT_ENTRY_SIZE)
    {
        Offset = GetBe32(Directory + i + 8);
        Size = GetBe32(Directory + i + 12);
        if (Offset > FontSize || Size > FontSize - Offset)
            return E_ERRORREADINGFONTDATA;
        if (AlignUp4(Size) > MAX_FONT_SIZE - Total)
            return E_ERRORREADINGFONTDATA;
        Total += AlignUp4(Size);
    }

    Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Total);
    if (!Data)
        return E_T2NOFREEMEMORY;

    memcpy(Data, Directory, DirectorySize);
    Total = DirectorySize;
    for (i = SFNT_HEADER_SIZE; i < DirectorySize; i += SFNT_ENTRY_SIZE)
    {
        Size = GetBe32(Directory + i + 12);
        memcpy(Data + Total, Font + GetBe32(Directory + i + 8), Size);
        PutBe32(Data + i + 8, Total);
        Total += AlignUp4(Size);
    }

    *Face = Data;
    *FaceSize = Total;
    return E_NONE;
}

static const BYTE *FindNameTable(const BYTE *Font, ULONG FontSize, ULONG *TableSize, ULONG *RecordCount)
{
    const BYTE *Table = SfntFindTable(Font, FontSize, TAG_NAME, NAME_HEADER_SIZE, TableSize);

    if (!Table)
        return NULL;

    *RecordCount = GetBe16(Table + 2);
    if (NAME_HEADER_SIZE + *RecordCount * NAME_RECORD_SIZE > *TableSize)
        return NULL;
    return Table;
}

static BOOL GetNameRecord(const BYTE *Table, ULONG TableSize, ULONG Index, NAME_RECORD *Record)
{
    const BYTE *Data = Table + NAME_HEADER_SIZE + Index * NAME_RECORD_SIZE;
    ULONG Offset = (ULONG)GetBe16(Table + 4) + GetBe16(Data + 10);

    Record->Platform = GetBe16(Data);
    Record->Encoding = GetBe16(Data + 2);
    Record->Language = GetBe16(Data + 4);
    Record->NameId = GetBe16(Data + 6);
    Record->Length = GetBe16(Data + 8);
    Record->String = Table + Offset;
    return Offset <= TableSize && Record->Length <= TableSize - Offset;
}

static const BYTE *FindName(const BYTE *Font, ULONG FontSize, USHORT Platform, USHORT Language, USHORT NameId, USHORT *Length)
{
    ULONG TableSize, RecordCount, i;
    const BYTE *Found = NULL, *Table = FindNameTable(Font, FontSize, &TableSize, &RecordCount);
    NAME_RECORD Record;

    if (!Table)
        return NULL;

    for (i = 0; i < RecordCount; i++)
    {
        if (!GetNameRecord(Table, TableSize, i, &Record) || Record.Platform != Platform || Record.NameId != NameId)
            continue;
        if (!Found || Record.Language == Language)
        {
            Found = Record.String;
            *Length = Record.Length;
        }
        if (Record.Language == Language)
            break;
    }
    return Found;
}

const BYTE *SfntFindWinName(const BYTE *Font, ULONG FontSize, USHORT NameId, USHORT *Length)
{
    const BYTE *Name = FindName(Font, FontSize, PLATFORM_WINDOWS, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), NameId, Length);

    if (Name)
        *Length &= ~1;
    return Name;
}

const BYTE *SfntFindMacName(const BYTE *Font, ULONG FontSize, USHORT NameId, USHORT *Length)
{
    return FindName(Font, FontSize, PLATFORM_MAC, 0, NameId, Length);
}

BOOL SfntHasFaceName(const BYTE *Font, ULONG FontSize, LPCWSTR FaceName)
{
    ULONG TableSize, RecordCount, i, j, Length = lstrlenW(FaceName);
    const BYTE *Table = FindNameTable(Font, FontSize, &TableSize, &RecordCount);
    WCHAR Name[LF_FACESIZE];
    NAME_RECORD Record;

    if (!Table || !Length)
        return FALSE;

    Length = min(Length, LF_FACESIZE - 1);
    for (i = 0; i < RecordCount; i++)
    {
        if (!GetNameRecord(Table, TableSize, i, &Record) ||
            (Record.Platform != PLATFORM_UNICODE && Record.Platform != PLATFORM_WINDOWS) ||
            (Record.NameId != NAME_ID_FAMILY && Record.NameId != NAME_ID_FULL))
        {
            continue;
        }

        if (min(Record.Length / sizeof(WCHAR), LF_FACESIZE - 1) != Length)
            continue;
        for (j = 0; j < Length; j++)
            Name[j] = GetBe16(Record.String + j * sizeof(WCHAR));
        if (CompareStringOrdinal(Name, Length, FaceName, Length, TRUE) == CSTR_EQUAL)
            return TRUE;
    }
    return FALSE;
}

static BOOL FindFamily(const BYTE *Table, ULONG TableSize, ULONG RecordCount, const NAME_RECORD *Record, USHORT Language, NAME_RECORD *Family)
{
    ULONG i;

    for (i = 0; i < RecordCount; i++)
    {
        if (GetNameRecord(Table, TableSize, i, Family) && Family->NameId == NAME_ID_FAMILY && Family->Platform == Record->Platform &&
            Family->Encoding == Record->Encoding && Family->Language == Language)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static ULONG AppendNewName(BYTE *String, LPCWSTR WinName, LPCSTR MacName)
{
    ULONG Size = 0;

    if (MacName)
    {
        Size = lstrlenA(MacName);
        memcpy(String, MacName, Size);
        return Size;
    }
    for (; *WinName; WinName++, Size += 2)
        PutBe16(String + Size, *WinName);
    return Size;
}

static LONG GetNewString(const BYTE *Table, ULONG TableSize, ULONG RecordCount, const NAME_RECORD *Record,
                         LPCWSTR WinName, LPCSTR MacName, BYTE *String, ULONG *StringSize)
{
    NAME_RECORD Family;
    ULONG Size;

    if (Record->NameId != NAME_ID_FAMILY && Record->NameId != NAME_ID_UNIQUE && Record->NameId != NAME_ID_FULL)
    {
        memcpy(String, Record->String, Record->Length);
        *StringSize = Record->Length;
        return E_NONE;
    }

    Size = AppendNewName(String, WinName, MacName);
    if (Record->NameId == NAME_ID_UNIQUE)
        Size += AppendNewName(String + Size, L":Subset", MacName ? ":Subset" : NULL);

    if (Record->NameId == NAME_ID_FULL)
    {
        if (!FindFamily(Table, TableSize, RecordCount, Record, Record->Language, &Family) &&
            !FindFamily(Table, TableSize, RecordCount, Record, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), &Family))
        {
            return E_NAMECHANGEFAILED;
        }
        if (Family.Length > Record->Length || memcmp(Family.String, Record->String, Family.Length))
            return E_NAMECHANGEFAILED;
        memcpy(String + Size, Record->String + Family.Length, Record->Length - Family.Length);
        Size += Record->Length - Family.Length;
    }

    *StringSize = Size;
    return Size <= MAX_NAME_STRING_SIZE ? E_NONE : E_NAMECHANGEFAILED;
}

static LONG BuildNameTable(const BYTE *Table, ULONG TableSize, ULONG RecordCount, LPCWSTR WinName, LPCSTR MacName,
                           NAME_BUILDER *Builder, ULONG *NewTableSize)
{
    ULONG i, j, StringSize, UniqueCount = 0, StorageSize = 0;
    BYTE *NewTable = Builder->Table, *String = Builder->String;
    BYTE *Storage = NewTable + NAME_HEADER_SIZE + RecordCount * NAME_RECORD_SIZE, *Data;
    NAME_RECORD Record;
    LONG Result;

    if (RecordCount > MAX_NAME_RECORDS)
        return E_NAMECHANGEFAILED;

    memcpy(NewTable, Table, Storage - NewTable);
    PutBe16(NewTable + 4, (USHORT)(Storage - NewTable));

    for (i = 0; i < RecordCount; i++)
    {
        if (!GetNameRecord(Table, TableSize, i, &Record))
            return E_NAMECHANGEFAILED;

        if (Record.Platform == PLATFORM_WINDOWS || (Record.Platform == PLATFORM_MAC && MacName))
        {
            Result = GetNewString(Table, TableSize, RecordCount, &Record, WinName,
                                  Record.Platform == PLATFORM_MAC ? MacName : NULL, String, &StringSize);
            if (Result)
                return Result;
        }
        else
        {
            memcpy(String, Record.String, Record.Length);
            StringSize = Record.Length;
        }

        for (j = 0; j < UniqueCount; j++)
        {
            if (Builder->Unique[j].Length == StringSize && !memcmp(Storage + Builder->Unique[j].Offset, String, StringSize))
                break;
        }
        if (j == UniqueCount)
        {
            if (StringSize > MAX_NAME_STRING_SIZE - StorageSize)
                return E_NAMECHANGEFAILED;
            memcpy(Storage + StorageSize, String, StringSize);
            Builder->Unique[j].Offset = (USHORT)StorageSize;
            Builder->Unique[j].Length = (USHORT)StringSize;
            UniqueCount++;
            StorageSize += StringSize;
        }

        Data = NewTable + NAME_HEADER_SIZE + i * NAME_RECORD_SIZE;
        PutBe16(Data + 8, (USHORT)StringSize);
        PutBe16(Data + 10, Builder->Unique[j].Offset);
    }

    *NewTableSize = (ULONG)(Storage - NewTable) + StorageSize;
    return E_NONE;
}

LONG SfntRename(BYTE **Font, ULONG *FontSize, LPCWSTR WinName, LPCSTR MacName)
{
    ULONG TableSize, RecordCount, NewTableSize, NewOffset, NewSize, HeadOffset, i;
    const BYTE *Table, *Head;
    NAME_BUILDER *Builder;
    BYTE *NewFont;
    LONG Result;

    if (!*WinName || lstrlenW(WinName) >= LF_FULLFACESIZE * 4 || (MacName && lstrlenA(MacName) >= LF_FULLFACESIZE * 4))
        return E_NAMECHANGEFAILED;

    Table = FindNameTable(*Font, *FontSize, &TableSize, &RecordCount);
    if (!Table || GetBe16(Table))
        return E_NAMECHANGEFAILED;

    Head = SfntFindTable(*Font, *FontSize, TAG_HEAD, 54, NULL);
    if (!Head)
        return E_ERRORREADINGFONTDATA;
    HeadOffset = (ULONG)(Head - *Font);
    if (!SfntCheckTables(*Font, *FontSize))
        return E_ADDFONTFAILED;

    Builder = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Builder));
    if (!Builder)
        return E_T2NOFREEMEMORY;

    Result = BuildNameTable(Table, TableSize, RecordCount, WinName, MacName, Builder, &NewTableSize);
    if (Result)
    {
        HeapFree(GetProcessHeap(), 0, Builder);
        return Result;
    }

    NewOffset = AlignUp4(*FontSize);
    NewSize = NewOffset + AlignUp4(NewTableSize);
    NewFont = NewSize <= MAX_FONT_SIZE ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, *Font, NewSize) : NULL;
    if (!NewFont)
    {
        HeapFree(GetProcessHeap(), 0, Builder);
        return E_T2NOFREEMEMORY;
    }

    memcpy(NewFont + NewOffset, Builder->Table, NewTableSize);
    HeapFree(GetProcessHeap(), 0, Builder);

    for (i = SFNT_HEADER_SIZE; i < GetDirectorySize(NewFont); i += SFNT_ENTRY_SIZE)
    {
        if (GetBe32(NewFont + i) == SFNT_TAG('D', 'S', 'I', 'G'))
            PutBe32(NewFont + i, SFNT_TAG('D', 'S', 'I', 'H'));
        if (GetBe32(NewFont + i) != TAG_NAME)
            continue;

        PutBe32(NewFont + i + 4, GetChecksum(NewFont + NewOffset, NewTableSize));
        PutBe32(NewFont + i + 8, NewOffset);
        PutBe32(NewFont + i + 12, NewTableSize);
    }

    PutBe32(NewFont + HeadOffset + 8, 0);
    PutBe32(NewFont + HeadOffset + 8, 0xB1B0AFBA - GetChecksum(NewFont, NewSize));

    *Font = NewFont;
    *FontSize = NewSize;
    return E_NONE;
}
