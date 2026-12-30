/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test fonts whose second family name is long
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define BE16(p) ((USHORT)((p)[0] << 8 | (p)[1]))
#define BE32(p) ((ULONG)BE16(p) << 16 | BE16((p) + 2))

static VOID Put16(PUCHAR p, ULONG Value)
{
    p[0] = (UCHAR)(Value >> 8);
    p[1] = (UCHAR)Value;
}

static VOID Put32(PUCHAR p, ULONG Value)
{
    Put16(p, Value >> 16);
    Put16(p + 2, Value);
}

static ULONG Sum(const UCHAR *p, ULONG Size)
{
    ULONG Total = 0, i;

    for (i = 0; i < Size; i += 4)
        Total += BE32(p + i);
    return Total;
}

/* ExampleFont.ttf is EnglishFamilyName and has another family name for Japanese. Give that one another length. */
static BOOL WriteFontFile(PCWSTR Path, const UCHAR *Example, ULONG ExampleSize, ULONG NameBytes)
{
    ULONG NameAt = (ExampleSize + 3) & ~3, Size, i, j, Table, Old, OldSize, Records, Strings;
    PUCHAR Font, Entry;
    HANDLE File;
    DWORD Written = 0;

    Font = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, NameAt + ExampleSize + NameBytes + 4);
    if (!Font)
        return FALSE;
    CopyMemory(Font, Example, ExampleSize);
    Size = NameAt;
    for (i = 0; i < BE16(Font + 4); i++)
    {
        Entry = Font + 12 + i * 16;
        if (memcmp(Entry, "name", 4))
            continue;
        Old = BE32(Entry + 8);
        OldSize = BE32(Entry + 12);
        CopyMemory(Font + NameAt, Font + Old, OldSize);
        Records = BE16(Font + NameAt + 2);
        Strings = BE16(Font + NameAt + 4);
        for (j = 0; j < Records; j++)
        {
            PUCHAR Record = Font + NameAt + 6 + j * 12;

            if (BE16(Record) == 3 && BE16(Record + 4) == MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT) && BE16(Record + 6) == 1)
            {
                Put16(Record + 8, NameBytes);
                Put16(Record + 10, OldSize - Strings);
            }
        }
        for (j = 0; j < NameBytes; j++)
            Font[NameAt + OldSize + j] = (j & 1) ? 'A' + (j / 2) % 26 : 0;
        Put32(Entry + 8, NameAt);
        Put32(Entry + 12, OldSize + NameBytes);
        Size = (NameAt + OldSize + NameBytes + 3) & ~3;
        Put32(Entry + 4, Sum(Font + NameAt, Size - NameAt));
    }
    for (i = 0; i < BE16(Font + 4); i++)
    {
        Entry = Font + 12 + i * 16;
        if (memcmp(Entry, "head", 4))
            continue;
        Table = BE32(Entry + 8);
        Put32(Font + Table + 8, 0);
        Put32(Font + Table + 8, 0xB1B0AFBA - Sum(Font, Size));
    }

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Font, Size, &Written, NULL);
        CloseHandle(File);
    }
    HeapFree(GetProcessHeap(), 0, Font);
    return Written == Size;
}

static INT CALLBACK CountFont(const LOGFONTW *LogFont, const TEXTMETRICW *Metric, DWORD Type, LPARAM Param)
{
    if (!lstrcmpW(LogFont->lfFaceName, L"EnglishFamilyName"))
        ++*(PULONG)Param;
    return 1;
}

static ULONG CountFonts(HDC Dc, PCWSTR Name)
{
    LOGFONTW LogFont = { 0 };
    ULONG Count = 0;

    LogFont.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(LogFont.lfFaceName, Name, LF_FACESIZE);
    EnumFontFamiliesExW(Dc, &LogFont, CountFont, (LPARAM)&Count, 0);
    return Count;
}

static VOID TestLength(HDC Dc, PCWSTR Folder, const UCHAR *Example, ULONG ExampleSize, ULONG NameBytes)
{
    WCHAR Path[MAX_PATH], Second[LF_FACESIZE];
    ULONG Chars = min(NameBytes / 2, LF_FACESIZE - 1), i, Count;
    INT Faces;

    wsprintfW(Path, L"%sLongFamilyName%lu.ttf", Folder, NameBytes);
    ok(WriteFontFile(Path, Example, ExampleSize, NameBytes), "%lu bytes: no font file\n", NameBytes);
    Faces = AddFontResourceExW(Path, 0, NULL);
    ok(Faces == 1, "%lu bytes: %d faces\n", NameBytes, Faces);

    Count = CountFonts(Dc, L"EnglishFamilyName");
    ok(Count == 1, "%lu bytes: the first name finds %lu fonts\n", NameBytes, Count);

    /* A face name has room for 31 characters. A longer family name is found by the first 31 of its own. */
    for (i = 0; i < Chars; i++)
        Second[i] = L'A' + i % 26;
    Second[i] = 0;
    Count = CountFonts(Dc, Second);
    ok(Count == 1, "%lu bytes: the second name finds %lu fonts\n", NameBytes, Count);

    if (Chars > 1)
    {
        Second[Chars - 1] = 0;
        Count = CountFonts(Dc, Second);
        ok(Count == 0, "%lu bytes: a part of the second name finds %lu fonts\n", NameBytes, Count);
    }

    for (i = 0; i < 20; i++)
        Count = CountFonts(Dc, L"NoFontHasThisName");
    ok(Count == 0, "%lu bytes: an unknown name finds %lu fonts\n", NameBytes, Count);

    ok(RemoveFontResourceExW(Path, 0, NULL), "%lu bytes: the font is not removed\n", NameBytes);
    DeleteFileW(Path);
}

START_TEST(LongFamilyName)
{
    static const ULONG Sizes[] = { 2, 34, 60, 62, 64, 66, 1000, 32768, 65530, 65532, 65533, 65534, 65535 };
    WCHAR Folder[MAX_PATH];
    const UCHAR *Example;
    HRSRC Resource;
    ULONG i;
    HDC Dc;

    Resource = FindResourceW(NULL, L"ExampleFont.ttf", (PCWSTR)RT_RCDATA);
    Example = Resource ? LockResource(LoadResource(NULL, Resource)) : NULL;
    Dc = CreateCompatibleDC(NULL);
    ok(Example && Dc, "no example font or no device context\n");
    if (Example && Dc)
    {
        GetTempPathW(MAX_PATH, Folder);
        for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
            TestLength(Dc, Folder, Example, SizeofResource(NULL, Resource), Sizes[i]);
    }
    DeleteDC(Dc);
}
