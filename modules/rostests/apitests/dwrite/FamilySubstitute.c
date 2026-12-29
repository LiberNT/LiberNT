/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     DirectWrite families that lack the regular face
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>
#include <strsafe.h>

#define FONTS_KEY   L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts"
#define FONTS_VALUE L"LntSemilight (TrueType)"
#define OS2_WWS     0x0100

static void Put16(BYTE *Data, UINT Value)
{
    Data[0] = (BYTE)(Value >> 8);
    Data[1] = (BYTE)Value;
}

static void Put32(BYTE *Data, UINT Value)
{
    Put16(Data, Value >> 16);
    Put16(Data + 2, Value & 0xffff);
}

static BYTE *LoadFace(const WCHAR *Name, DWORD *Size)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT Font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, 0, 0, Name);
    HGDIOBJ Old = SelectObject(Dc, Font);
    BYTE *Data = NULL;

    *Size = GetFontData(Dc, 0, 0, NULL, 0);
    if (*Size != GDI_ERROR && (Data = calloc(1, *Size + 1024)))
        ok(GetFontData(Dc, 0, 0, Data, *Size) == *Size, "short font data\n");
    SelectObject(Dc, Old);
    DeleteObject(Font);
    DeleteDC(Dc);
    return Data;
}

static DWORD Rename(BYTE *Data, DWORD Size, const WCHAR *const *Names, UINT Weight)
{
    static const BYTE Ids[] = { 1, 2, 4, 6, 16, 17 };
    UINT Tables = (Data[4] << 8) | Data[5], i, j, Offset = 0, Length;
    DWORD Start = (Size + 3) & ~3;
    BYTE *Name = Data + Start, *Strings = Name + 6 + 12 * ARRAYSIZE(Ids);

    memset(Data + Size, 0, Start - Size);
    Put16(Name, 0);
    Put16(Name + 2, ARRAYSIZE(Ids));
    Put16(Name + 4, 6 + 12 * ARRAYSIZE(Ids));
    for (i = 0; i < ARRAYSIZE(Ids); i++)
    {
        BYTE *Record = Name + 6 + 12 * i;

        Length = 2 * lstrlenW(Names[i]);
        Put16(Record, 3);
        Put16(Record + 2, 1);
        Put16(Record + 4, 0x409);
        Put16(Record + 6, Ids[i]);
        Put16(Record + 8, Length);
        Put16(Record + 10, Offset);
        for (j = 0; j < Length / 2; j++)
            Put16(Strings + Offset + 2 * j, Names[i][j]);
        Offset += Length;
    }
    Length = (UINT)(Strings - Name) + Offset;

    for (i = 0; i < Tables; i++)
    {
        BYTE *Entry = Data + 12 + 16 * i;
        DWORD Table = (Entry[8] << 24) | (Entry[9] << 16) | (Entry[10] << 8) | Entry[11];

        if (!memcmp(Entry, "name", 4))
        {
            Put32(Entry + 8, Start);
            Put32(Entry + 12, Length);
        }
        else if (!memcmp(Entry, "OS/2", 4))
        {
            Put16(Data + Table + 4, Weight);
            Put16(Data + Table + 62, OS2_WWS);
        }
    }
    return Start + Length;
}

static BOOL WriteFont(const WCHAR *Path, const BYTE *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static BOOL HasRegularSegoe(void)
{
    static const WCHAR Root[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\";
    static const WCHAR *const Values[][2] = { { L"Fonts", L"Segoe UI (TrueType)" }, { L"FontSubstitutes", L"Segoe UI" } };
    WCHAR Key[128], Data[MAX_PATH];
    DWORD Size;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Size = sizeof(Data);
        StringCchPrintfW(Key, ARRAYSIZE(Key), L"%ls%ls", Root, Values[i][0]);
        if (!RegGetValueW(HKEY_LOCAL_MACHINE, Key, Values[i][1], RRF_RT_REG_SZ, NULL, Data, &Size))
            return TRUE;
    }
    return FALSE;
}

/* Installs a family that has only the given face and looks the family up in the system collection */
static void TestSystemCollection(const WCHAR *Path, const WCHAR *Name, const WCHAR *Substitute,
                                 DWRITE_FONT_WEIGHT Weight)
{
    IDWriteFontCollection *Collection;
    IDWriteFactory *Factory;
    UINT32 Index;
    BOOL Exists = FALSE;
    HRESULT hr;
    LONG Error;

    Error = RegSetKeyValueW(HKEY_CURRENT_USER, FONTS_KEY, FONTS_VALUE, REG_SZ, Path,
                            (lstrlenW(Path) + 1) * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "RegSetKeyValueW %ld\n", Error);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFactory_GetSystemFontCollection(Factory, &Collection, TRUE);
        ok(hr == S_OK, "GetSystemFontCollection %08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontCollection_FindFamilyName(Collection, Name, &Index, &Exists);
            ok(hr == S_OK && Exists, "%ls: %08lx, exists %d\n", Name, hr, Exists);
            if (Exists)
            {
                IDWriteLocalizedStrings *Names;
                IDWriteFontFamily *Family;
                IDWriteFont *Font;
                WCHAR Found[64] = L"";

                IDWriteFontCollection_GetFontFamily(Collection, Index, &Family);
                IDWriteFontFamily_GetFamilyNames(Family, &Names);
                IDWriteLocalizedStrings_GetString(Names, 0, Found, ARRAYSIZE(Found));
                ok(!lstrcmpW(Found, Name) || (Substitute && !lstrcmpW(Found, Substitute)), "%ls gave %ls\n",
                   Name, Found);
                IDWriteLocalizedStrings_Release(Names);
                hr = IDWriteFontFamily_GetFirstMatchingFont(Family, DWRITE_FONT_WEIGHT_NORMAL,
                                                            DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &Font);
                ok(hr == S_OK, "%ls: no font, %08lx\n", Name, hr);
                if (SUCCEEDED(hr))
                {
                    if (Weight)
                        ok(IDWriteFont_GetWeight(Font) == Weight, "%ls: weight %d, expected %d\n", Name,
                           IDWriteFont_GetWeight(Font), Weight);
                    IDWriteFont_Release(Font);
                }
                IDWriteFontFamily_Release(Family);
            }
            IDWriteFontCollection_Release(Collection);
        }
        IDWriteFactory_Release(Factory);
    }
    RegDeleteKeyValueW(HKEY_CURRENT_USER, FONTS_KEY, FONTS_VALUE);
}

static void TestCustomCollection(const WCHAR *const *Paths, const WCHAR *const *Families, UINT Count,
                                 const WCHAR *Name, BOOL Expected)
{
    IDWriteFontCollection1 *Collection = NULL;
    IDWriteFontSetBuilder1 *Builder = NULL;
    IDWriteFactory5 *Factory;
    IDWriteFontSet *Set = NULL;
    UINT32 Index = 0;
    BOOL Exists;
    HRESULT hr;
    UINT i;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory5, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory5_CreateFontSetBuilder(Factory, &Builder);
    ok(hr == S_OK, "CreateFontSetBuilder %08lx\n", hr);
    for (i = 0; SUCCEEDED(hr) && i < Count; i++)
    {
        IDWriteFontFile *File = NULL;

        hr = IDWriteFactory5_CreateFontFileReference(Factory, Paths[i], NULL, &File);
        ok(hr == S_OK, "CreateFontFileReference %08lx\n", hr);
        if (File)
        {
            hr = IDWriteFontSetBuilder1_AddFontFile(Builder, File);
            ok(hr == S_OK, "AddFontFile %08lx\n", hr);
            IDWriteFontFile_Release(File);
        }
    }
    if (SUCCEEDED(hr))
        hr = IDWriteFontSetBuilder1_CreateFontSet(Builder, &Set);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory5_CreateFontCollectionFromFontSet(Factory, Set, &Collection);
    ok(hr == S_OK, "no collection, %08lx\n", hr);
    if (Collection)
    {
        ok(IDWriteFontCollection1_GetFontFamilyCount(Collection) == Count, "%u families\n",
           IDWriteFontCollection1_GetFontFamilyCount(Collection));
        for (i = 0; i < Count; i++)
        {
            hr = IDWriteFontCollection1_FindFamilyName(Collection, Families[i], &Index, &Exists);
            ok(hr == S_OK && Exists, "%ls: %08lx, exists %d\n", Families[i], hr, Exists);
        }
        Exists = !Expected;
        hr = IDWriteFontCollection1_FindFamilyName(Collection, Name, &Index, &Exists);
        ok(hr == S_OK && Exists == Expected, "%ls: %08lx, exists %d\n", Name, hr, Exists);
        if (Expected && Exists)
        {
            IDWriteLocalizedStrings *Names;
            IDWriteFontFamily *Family;
            WCHAR Found[64] = L"";

            IDWriteFontCollection_GetFontFamily((IDWriteFontCollection *)Collection, Index, &Family);
            IDWriteFontFamily_GetFamilyNames(Family, &Names);
            IDWriteLocalizedStrings_GetString(Names, 0, Found, ARRAYSIZE(Found));
            ok(!lstrcmpW(Found, Name), "%ls gave %ls\n", Name, Found);
            IDWriteLocalizedStrings_Release(Names);
            IDWriteFontFamily_Release(Family);
        }
        IDWriteFontCollection1_Release(Collection);
    }
    if (Set)
        IDWriteFontSet_Release(Set);
    if (Builder)
        IDWriteFontSetBuilder1_Release(Builder);
    IDWriteFactory5_Release(Factory);
}

static BOOL MakeFont(const WCHAR *Path, const WCHAR *Source, const WCHAR *const *Names, UINT Weight)
{
    DWORD Size;
    BYTE *Data = LoadFace(Source, &Size);
    BOOL Result;

    if (!Data)
        return FALSE;
    Size = Rename(Data, Size, Names, Weight);
    Result = WriteFont(Path, Data, Size);
    free(Data);
    return Result;
}

START_TEST(FamilySubstitute)
{
    static const WCHAR *const Semilight[] = { L"Segoe UI Semilight", L"Regular", L"Segoe UI Semilight",
                                              L"SegoeUI-Semilight", L"Segoe UI", L"Semilight" };
    static const WCHAR *const Light[] = { L"Calibri Light", L"Regular", L"Calibri Light", L"Calibri-Light",
                                          L"Calibri", L"Light" };
    static const WCHAR *const Regular[] = { L"Selawik", L"Regular", L"Selawik", L"Selawik", L"Selawik", L"Regular" };
    static const WCHAR *const Families[] = { L"Segoe UI", L"Selawik" };
    WCHAR Folder[MAX_PATH], Paths[3][MAX_PATH];
    const WCHAR *List[2] = { Paths[0], Paths[1] };

    GetTempPathW(ARRAYSIZE(Folder), Folder);
    StringCchPrintfW(Paths[0], MAX_PATH, L"%lslntsemi.ttf", Folder);
    StringCchPrintfW(Paths[1], MAX_PATH, L"%lslntregu.ttf", Folder);
    StringCchPrintfW(Paths[2], MAX_PATH, L"%lslntlight.ttf", Folder);
    ok(MakeFont(Paths[0], L"Segoe UI", Semilight, DWRITE_FONT_WEIGHT_SEMI_LIGHT), "no %ls\n", Paths[0]);
    ok(MakeFont(Paths[1], L"Segoe UI", Regular, DWRITE_FONT_WEIGHT_NORMAL), "no %ls\n", Paths[1]);
    ok(MakeFont(Paths[2], L"Tahoma", Light, DWRITE_FONT_WEIGHT_LIGHT), "no %ls\n", Paths[2]);

    if (HasRegularSegoe())
        TestSystemCollection(Paths[0], L"Segoe UI", L"Selawik", DWRITE_FONT_WEIGHT_NORMAL);
    else
        skip("no regular Segoe UI\n");
    TestSystemCollection(Paths[2], L"Calibri", NULL, 0);
    TestCustomCollection(List, Families, 2, L"Segoe UI", TRUE);
    TestCustomCollection(List + 1, Families + 1, 1, L"Segoe UI", FALSE);

    DeleteFileW(Paths[0]);
    DeleteFileW(Paths[1]);
    DeleteFileW(Paths[2]);
}
