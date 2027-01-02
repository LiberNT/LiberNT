/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Synthetic TrueType font and stream helpers of the t2embed tests
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_apitest.h"

static const BYTE Os2[] =
{
    0x00, 0x04, 0x03, 0x20, 0x01, 0x90, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x0B, 0x05, 0x02, 0x04, 0x03, 0x04, 0x02, 0x02, 0x03, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00,
    0x00, 0x22, 0x00, 0x00, 0x00, 0x44, 0x00, 0x00, 0x00, 0x88, 0x5A, 0x5A, 0x5A, 0x5A, 0x00, 0x40,
    0x00, 0x41, 0x00, 0x42, 0x03, 0x84, 0xFF, 0x38, 0x00, 0x00, 0x03, 0x84, 0x00, 0xC8, 0x00, 0x00,
    0x00, 0x01, 0x40, 0x00, 0x00, 0x00, 0x01, 0xF4, 0x02, 0xBC, 0x00, 0x00, 0x00, 0x20, 0x00, 0x01,
};

static const BYTE Cmap[] =
{
    0x00, 0x00, 0x00, 0x01, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x04, 0x00, 0x20,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x42, 0xFF, 0xFF, 0x00, 0x00,
    0x00, 0x41, 0xFF, 0xFF, 0xFF, 0xC0, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
};

static const BYTE Glyf[] =
{
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xBC, 0x02, 0xBC, 0x00, 0x03, 0x00, 0x00, 0x01, 0x01,
    0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0xBC, 0x00, 0x00, 0x00, 0x00, 0x02, 0xBC, 0x00, 0x00,
    0xFD, 0x44, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xF4, 0x02, 0xBC, 0x00, 0x03,
    0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01, 0xF4, 0x00, 0x00, 0x00, 0x00,
    0x02, 0xBC, 0x00, 0x00, 0xFD, 0x44, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x03, 0x84,
    0x02, 0xBC, 0x00, 0x03, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x03, 0x84,
    0x00, 0x00, 0x00, 0x00, 0x02, 0xBC, 0x00, 0x00, 0xFD, 0x44, 0x00, 0x00,
};

static const BYTE Head[] =
{
    0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5F, 0x0F, 0x3C, 0xF5,
    0x00, 0x03, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x84, 0x02, 0xBC, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
};

static const BYTE Hhea[] =
{
    0x00, 0x01, 0x00, 0x00, 0x03, 0x84, 0xFF, 0x38, 0x00, 0x00, 0x03, 0xE8, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x84, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03,
};

static const BYTE Hmtx[] =
{
    0x03, 0x20, 0x00, 0x00, 0x02, 0x58, 0x00, 0x00, 0x03, 0xE8, 0x00, 0x00,
};

static const BYTE Loca[] =
{
    0x00, 0x00, 0x00, 0x12, 0x00, 0x24, 0x00, 0x36,
};

static const BYTE Maxp[] =
{
    0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const BYTE Post[] =
{
    0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const struct
{
    PCSTR Tag;
    const BYTE *Data;
    ULONG Size;
} Tables[] =
{
    { "OS/2", Os2, sizeof(Os2) },
    { "cmap", Cmap, sizeof(Cmap) },
    { "glyf", Glyf, sizeof(Glyf) },
    { "head", Head, sizeof(Head) },
    { "hhea", Hhea, sizeof(Hhea) },
    { "hmtx", Hmtx, sizeof(Hmtx) },
    { "loca", Loca, sizeof(Loca) },
    { "maxp", Maxp, sizeof(Maxp) },
    { "name", NULL, 0 },
    { "post", Post, sizeof(Post) },
};

USHORT GetBe16(const BYTE *Data)
{
    return (USHORT)((Data[0] << 8) | Data[1]);
}

ULONG GetBe32(const BYTE *Data)
{
    return ((ULONG)GetBe16(Data) << 16) | GetBe16(Data + 2);
}

void PutBe16(BYTE *Data, USHORT Value)
{
    Data[0] = (BYTE)(Value >> 8);
    Data[1] = (BYTE)Value;
}

void PutBe32(BYTE *Data, ULONG Value)
{
    PutBe16(Data, (USHORT)(Value >> 16));
    PutBe16(Data + 2, (USHORT)Value);
}

ULONG GetSum(const BYTE *Data, ULONG Size)
{
    ULONG Sum = 0, i;

    for (i = 0; i < Size; i++)
        Sum += (ULONG)Data[i] << (24 - 8 * (i & 3));
    return Sum;
}

void InitFontInfo(TEST_FONT_INFO *Info, PCWSTR Name)
{
    ZeroMemory(Info, sizeof(*Info));
    _snwprintf(Info->Family, ARRAYSIZE(Info->Family) - 1, L"T2E %ls %lx", Name, GetCurrentProcessId());
    _snwprintf(Info->Full, ARRAYSIZE(Info->Full) - 1, L"%ls Full", Info->Family);
}

static ULONG BuildNames(BYTE *Table, const TEST_FONT_INFO *Info)
{
    PCWSTR Names[6];
    ULONG Count = Info->MacNames ? 12 : 6, Offset = 0, i, j, Length;
    BYTE *Record = Table + 6, *Storage = Table + 6 + 12 * Count;
    BOOL Mac;

    Names[0] = Info->Family;
    Names[1] = L"Regular";
    Names[2] = L"T2E unique";
    Names[3] = Info->Full;
    Names[4] = L"Version 1.0";
    Names[5] = L"T2E";

    PutBe16(Table, 0);
    PutBe16(Table + 2, (USHORT)Count);
    PutBe16(Table + 4, (USHORT)(6 + 12 * Count));

    for (i = 0; i < Count; i++, Record += 12)
    {
        Mac = Info->MacNames && i < 6;
        Length = lstrlenW(Names[i % 6]);
        PutBe16(Record, Mac ? 1 : 3);
        PutBe16(Record + 2, Mac ? 0 : 1);
        PutBe16(Record + 4, Mac ? 0 : 0x409);
        PutBe16(Record + 6, (USHORT)(i % 6 + 1));
        PutBe16(Record + 8, (USHORT)(Mac ? Length : Length * 2));
        PutBe16(Record + 10, (USHORT)Offset);
        for (j = 0; j < Length; j++)
        {
            if (Mac)
            {
                Storage[Offset++] = (BYTE)Names[i % 6][j];
                continue;
            }
            PutBe16(Storage + Offset, Names[i % 6][j]);
            Offset += 2;
        }
    }
    return 6 + 12 * Count + Offset;
}

void BuildFont(TEST_FONT *Font, const TEST_FONT_INFO *Info)
{
    ULONG Offset = 12 + 16 * ARRAYSIZE(Tables), HeadOffset = 0, Size, i;
    BYTE *Entry, *Table;

    ZeroMemory(Font, sizeof(*Font));
    PutBe32(Font->Data, 0x00010000);
    PutBe16(Font->Data + 4, ARRAYSIZE(Tables));
    PutBe16(Font->Data + 6, 128);
    PutBe16(Font->Data + 8, 3);
    PutBe16(Font->Data + 10, 16 * ARRAYSIZE(Tables) - 128);

    for (i = 0; i < ARRAYSIZE(Tables); i++)
    {
        Entry = Font->Data + 12 + 16 * i;
        Table = Font->Data + Offset;
        Size = Tables[i].Size;
        if (Tables[i].Data)
            memcpy(Table, Tables[i].Data, Size);
        else
            Size = BuildNames(Table, Info);

        if (!memcmp(Tables[i].Tag, "OS/2", 4))
            PutBe16(Table + 8, Info->Type);
        if (!memcmp(Tables[i].Tag, "head", 4))
            HeadOffset = Offset;
        if (!memcmp(Tables[i].Tag, "post", 4))
            Table[20] = Info->Variant;

        memcpy(Entry, Tables[i].Tag, 4);
        PutBe32(Entry + 4, GetSum(Table, Size));
        PutBe32(Entry + 8, Offset);
        PutBe32(Entry + 12, Size);
        Offset += (Size + 3) & ~3;
    }

    Font->Size = Offset;
    PutBe32(Font->Data + HeadOffset + 8, 0xB1B0AFBA - GetSum(Font->Data, Font->Size));
}

void BuildCollection(TEST_FONT *Collection, const TEST_FONT *First, const TEST_FONT *Second)
{
    const TEST_FONT *Fonts[2] = { First, Second };
    ULONG Offset = TTC_HEADER_SIZE, i, j;
    BYTE *Entry;

    ZeroMemory(Collection, sizeof(*Collection));
    memcpy(Collection->Data, "ttcf", 4);
    PutBe32(Collection->Data + 4, 0x00010000);
    PutBe32(Collection->Data + 8, ARRAYSIZE(Fonts));

    for (i = 0; i < ARRAYSIZE(Fonts); i++)
    {
        PutBe32(Collection->Data + 12 + 4 * i, Offset);
        memcpy(Collection->Data + Offset, Fonts[i]->Data, Fonts[i]->Size);
        for (j = 0; j < ARRAYSIZE(Tables); j++)
        {
            Entry = Collection->Data + Offset + 12 + 16 * j;
            PutBe32(Entry + 8, GetBe32(Entry + 8) + Offset);
        }
        Offset += Fonts[i]->Size;
    }
    Collection->Size = Offset;
}

BYTE *FindTable(TEST_FONT *Font, const char *Tag, ULONG *Size)
{
    ULONG i;
    BYTE *Entry;

    for (i = 0; i < GetBe16(Font->Data + 4); i++)
    {
        Entry = Font->Data + 12 + 16 * i;
        if (memcmp(Entry, Tag, 4))
            continue;
        if (Size)
            *Size = GetBe32(Entry + 12);
        return Font->Data + GetBe32(Entry + 8);
    }
    return NULL;
}

BOOL HasName(const BYTE *Names, USHORT Platform, USHORT NameId, PCWSTR Expected)
{
    ULONG i, j, Length = lstrlenW(Expected);
    const BYTE *Record, *String;

    for (i = 0; i < GetBe16(Names + 2); i++)
    {
        Record = Names + 6 + 12 * i;
        if (GetBe16(Record) != Platform || GetBe16(Record + 6) != NameId)
            continue;
        if (GetBe16(Record + 8) != (Platform == 1 ? Length : Length * 2))
            return FALSE;

        String = Names + GetBe16(Names + 4) + GetBe16(Record + 10);
        for (j = 0; j < Length; j++)
        {
            if ((Platform == 1 ? String[j] : GetBe16(String + 2 * j)) != Expected[j])
                return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

unsigned long WINAPIV ReadStream(void *Stream, void *Buffer, const unsigned long Size)
{
    TEST_STREAM *Test = Stream;
    ULONG Read = min(Size, Test->Size - Test->Position);

    memcpy(Buffer, Test->Data + Test->Position, Read);
    Test->Position += Read;
    return Read;
}

unsigned long WINAPIV WriteStream(void *Stream, const void *Buffer, const unsigned long Size)
{
    TEST_STREAM *Test = Stream;
    ULONG Written = min(Size, (Test->Limit ? Test->Limit : sizeof(Test->Data)) - Test->Size);

    memcpy(Test->Data + Test->Size, Buffer, Written);
    Test->Size += Written;
    return Written;
}

static void AddBytes(TEST_STREAM *Stream, const void *Data, ULONG Size)
{
    memcpy(Stream->Data + Stream->Size, Data, Size);
    Stream->Size += Size;
}

static void AddUshort(TEST_STREAM *Stream, USHORT Value)
{
    AddBytes(Stream, &Value, sizeof(Value));
}

static void AddUlong(TEST_STREAM *Stream, ULONG Value)
{
    AddBytes(Stream, &Value, sizeof(Value));
}

void BuildEot(TEST_STREAM *Stream, const TEST_FONT *Font, PCWSTR Family, PCWSTR RootString, ULONG RootStringLength, ULONG Flags)
{
    const BYTE *RootBytes = (const BYTE *)RootString;
    ULONG Checksum = 0, i;

    ZeroMemory(Stream, sizeof(*Stream));
    AddUlong(Stream, 0);
    AddUlong(Stream, Font->Size);
    AddUlong(Stream, 0x00020002);
    AddUlong(Stream, Flags);
    Stream->Size += 10;
    AddBytes(Stream, "\1", 2);
    AddUlong(Stream, FW_NORMAL);
    AddUshort(Stream, LICENSE_INSTALLABLE);
    AddUshort(Stream, 0x504C);
    Stream->Size += 24;
    AddUlong(Stream, 0);
    Stream->Size += 16;
    AddUshort(Stream, 0);
    AddUshort(Stream, (USHORT)(lstrlenW(Family) * sizeof(WCHAR)));
    AddBytes(Stream, Family, lstrlenW(Family) * sizeof(WCHAR));
    for (i = 0; i < 3; i++)
        AddUlong(Stream, 0);
    AddUshort(Stream, 0);
    AddUshort(Stream, (USHORT)(RootStringLength * sizeof(WCHAR)));
    AddBytes(Stream, RootString, RootStringLength * sizeof(WCHAR));
    for (i = 0; i < RootStringLength * sizeof(WCHAR); i++)
        Checksum += RootBytes[i];
    AddUlong(Stream, Checksum ^ 0x50475342);
    AddUlong(Stream, 1252);
    AddUlong(Stream, 0);
    AddUlong(Stream, 0);
    AddUlong(Stream, 0);

    AddBytes(Stream, Font->Data, Font->Size);
    if (Flags & TTEMBED_XORENCRYPTDATA)
    {
        for (i = Stream->Size - Font->Size; i < Stream->Size; i++)
            Stream->Data[i] ^= 0x50;
    }
    memcpy(Stream->Data, &Stream->Size, sizeof(ULONG));
}

HFONT SelectTestFont(HDC Dc, PCWSTR Family, LONG Weight, BOOL Italic)
{
    LOGFONTW LogFont = { 0 };

    LogFont.lfHeight = -64;
    LogFont.lfWeight = Weight;
    LogFont.lfItalic = (BYTE)Italic;
    LogFont.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(LogFont.lfFaceName, Family, LF_FACESIZE);
    return SelectObject(Dc, CreateFontIndirectW(&LogFont));
}

LONG GetTestWidth(PCWSTR Family)
{
    WCHAR FaceName[LF_FACESIZE] = L"";
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT OldFont = SelectTestFont(Dc, Family, FW_NORMAL, FALSE);
    SIZE Size = { 0 };

    GetTextFaceW(Dc, ARRAYSIZE(FaceName), FaceName);
    GetTextExtentPoint32W(Dc, L"AB", 2, &Size);
    DeleteObject(SelectObject(Dc, OldFont));
    DeleteDC(Dc);
    return lstrcmpiW(FaceName, Family) ? 0 : Size.cx;
}
