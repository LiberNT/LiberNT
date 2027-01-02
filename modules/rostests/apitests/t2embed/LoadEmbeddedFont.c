/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests loading, renaming and deleting embedded fonts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_apitest.h"

static TEST_STREAM Stream;
static HANDLE Reference;
static ULONG PrivStatus, Status;

static LONG Load(PWSTR NewName, TTLOADINFO *Info)
{
    Stream.Position = 0;
    Reference = NULL;
    PrivStatus = 0xDEAD;
    Status = 0xDEAD;
    return TTLoadEmbeddedFont(&Reference, TTLOAD_PRIVATE, &PrivStatus, LICENSE_INSTALLABLE, &Status, ReadStream, &Stream, NewName, NULL, Info);
}

static void CheckLoad(const char *Case, PWSTR NewName, LONG Expected)
{
    LONG Result = Load(NewName, NULL);

    ok(Result == Expected, "%s: returned %#lx, expected %#lx\n", Case, Result, Expected);
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);
}

static void SetUlong(ULONG Offset, ULONG Value)
{
    memcpy(Stream.Data + Offset, &Value, sizeof(Value));
}

static void TestVisibility(void)
{
    WCHAR Name[64];
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    LONG Result;

    InitFontInfo(&Info, L"Load");
    BuildFont(&Font, &Info);

    ok(!GetTestWidth(Info.Family), "The font is already present\n");

    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
    Result = Load(NULL, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(Reference != NULL, "got no reference\n");
    ok(PrivStatus == EMBED_INSTALLABLE && Status == 0, "got privileges %lu, status %#lx\n", PrivStatus, Status);
    ok(GetTestWidth(Info.Family) == TEST_WIDTH, "got width %ld\n", GetTestWidth(Info.Family));

    Result = TTGetNewFontName(&Reference, Name, ARRAYSIZE(Name), NULL, 0);
    ok(Result == E_NONE && !lstrcmpW(Name, Info.Family), "returned %#lx, %ls\n", Result, Name);

    Status = 0xDEAD;
    Result = TTDeleteEmbeddedFont(Reference, 0x2, &Status);
    ok(Result == E_FLAGSINVALID, "returned %#lx\n", Result);
    ok(GetTestWidth(Info.Family) == TEST_WIDTH, "got width %ld\n", GetTestWidth(Info.Family));
    Result = TTDeleteEmbeddedFont(Reference, 0, &Status);
    ok(Result == E_NONE && Status == 0, "returned %#lx, status %#lx\n", Result, Status);
    ok(!GetTestWidth(Info.Family), "The font is still present\n");

    BuildEot(&Stream, &Font, Info.Family, NULL, 0, TTEMBED_XORENCRYPTDATA);
    Result = Load(NULL, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(GetTestWidth(Info.Family) == TEST_WIDTH, "got width %ld\n", GetTestWidth(Info.Family));
    Result = TTDeleteEmbeddedFont(Reference, TTDELETE_DONTREMOVEFONT, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(!GetTestWidth(Info.Family), "The font is still present\n");

    Result = TTDeleteEmbeddedFont(NULL, 0, &Status);
    ok(Result == E_FONTREFERENCEINVALID, "returned %#lx\n", Result);
    Result = TTGetNewFontName(NULL, Name, ARRAYSIZE(Name), NULL, 0);
    ok(Result == E_FONTREFERENCEINVALID, "returned %#lx\n", Result);
    Reference = NULL;
    Result = TTGetNewFontName(&Reference, Name, ARRAYSIZE(Name), NULL, 0);
    ok(Result == E_FONTREFERENCEINVALID, "returned %#lx\n", Result);
}

static void TestParameters(void)
{
    static const ULONG Refused[] = { 1, 2, 3, 5, 6, 9, 0xC, 0x10 };
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    LONG Result;
    ULONG i;

    InitFontInfo(&Info, L"Params");
    BuildFont(&Font, &Info);
    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);

    Result = TTLoadEmbeddedFont(NULL, 0, &PrivStatus, 0, &Status, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_FONTREFERENCEINVALID, "returned %#lx\n", Result);
    Result = TTLoadEmbeddedFont(&Reference, 0, NULL, 0, &Status, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_PRIVSTATUSINVALID, "returned %#lx\n", Result);
    Result = TTLoadEmbeddedFont(&Reference, 0, &PrivStatus, 0, NULL, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_STATUSINVALID, "returned %#lx\n", Result);
    Result = TTLoadEmbeddedFont(&Reference, 0, &PrivStatus, 0, &Status, NULL, &Stream, NULL, NULL, NULL);
    ok(Result == E_STREAMINVALID, "returned %#lx\n", Result);

    PrivStatus = Status = 0xDEAD;
    Result = TTLoadEmbeddedFont(&Reference, 0x4, &PrivStatus, 0, &Status, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_FLAGSINVALID, "returned %#lx\n", Result);
    ok(PrivStatus == 0xDEAD && Status == 0xDEAD && !Stream.Position, "The output or the stream changed\n");

    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        Result = TTLoadEmbeddedFont(&Reference, 0, &PrivStatus, Refused[i], &Status, ReadStream, &Stream, NULL, NULL, NULL);
        ok(Result == E_PRIVSINVALID, "privileges %#lx returned %#lx\n", Refused[i], Result);
        ok(!Stream.Position, "privileges %#lx read %lu bytes\n", Refused[i], Stream.Position);
    }

    Result = TTLoadEmbeddedFont(&Reference, 0, &PrivStatus, LICENSE_PREVIEWPRINT, &Status, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_NONE && PrivStatus == EMBED_PREVIEWPRINT, "returned %#lx, privileges %lu\n", Result, PrivStatus);
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);

    Stream.Position = 0;
    Result = TTGetEmbeddedFontInfo(0, &PrivStatus, LICENSE_EDITABLE, &Status, ReadStream, &Stream, NULL);
    ok(Result == E_NONE && PrivStatus == EMBED_EDITABLE, "returned %#lx, privileges %lu\n", Result, PrivStatus);
    ok(Stream.Position == Stream.Size - Font.Size, "read %lu bytes\n", Stream.Position);
}

static void TestHeader(void)
{
    ULONG HeaderSize, Size;
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    LONG Result;

    InitFontInfo(&Info, L"Header");
    BuildFont(&Font, &Info);

#define CASE(Name, Change, NewName, Expected)                   \
    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);          \
    HeaderSize = Stream.Size - Font.Size;                       \
    Change;                                                     \
    CheckLoad(Name, NewName, Expected)

    CASE("version 3", SetUlong(8, 0x00030000), NULL, E_FONTDATAINVALID);
    CASE("version 2.3", SetUlong(8, 0x00020003), NULL, E_NONE);
    CASE("magic", Stream.Data[34] ^= 1, NULL, E_FONTDATAINVALID);
    CASE("family size", Stream.Data[82] |= 1, NULL, E_FONTDATAINVALID);
    CASE("root string checksum", Stream.Data[HeaderSize - 20] ^= 1, NULL, E_FONTDATAINVALID);
    CASE("total size", SetUlong(0, Stream.Size + 1), NULL, E_READFROMSTREAMFAILED);
    CASE("header only", SetUlong(0, HeaderSize); SetUlong(4, 0); Stream.Size = HeaderSize, L"T2E Renamed", E_NAMECHANGEFAILED);
    CASE("embedding refused", Stream.Data[32] = LICENSE_NOEMBEDDING, NULL, E_FONTNOTEMBEDDABLE);
    ok(PrivStatus == EMBED_NOEMBEDDING, "got privileges %lu\n", PrivStatus);
    CASE("not compressed", SetUlong(12, TTEMBED_TTCOMPRESSED), NULL, E_ERRORDECOMPRESSINGFONTDATA);
    CASE("not encrypted", SetUlong(12, TTEMBED_XORENCRYPTDATA), L"T2E Renamed", E_NAMECHANGEFAILED);
    CASE("font version", Stream.Data[HeaderSize] = 9, NULL, E_ADDFONTFAILED);
    CASE("no tables", Stream.Data[HeaderSize + 5] = 0, NULL, E_ERRORREADINGFONTDATA);
    CASE("table offset", PutBe32(Stream.Data + HeaderSize + 52, 0xFFFFFFF0), NULL, E_ADDFONTFAILED);
    CASE("table size", PutBe32(Stream.Data + HeaderSize + 56, 0xFFFFFFF0), NULL, E_ADDFONTFAILED);
    CASE("table twice", memcpy(Stream.Data + HeaderSize + 156, "name", 4), NULL, E_ADDFONTFAILED);
    CASE("table size, renamed", PutBe32(Stream.Data + HeaderSize + 168, 36), L"T2E Renamed", E_ADDFONTFAILED);
    CASE("other family", Stream.Data[84] = 'Q', NULL, E_FONTNAMEALREADYEXISTS);
#undef CASE

    BuildEot(&Stream, &Font, Info.Family, NULL, 0, TTEMBED_SUBSET);
    Result = Load(NULL, NULL);
    ok(Result == E_NONE && Status == TTLOAD_FONT_SUBSETTED, "returned %#lx, status %#lx\n", Result, Status);
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);

    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
    HeaderSize = Stream.Size - Font.Size;
    memmove(Stream.Data + HeaderSize + 6, Stream.Data + HeaderSize, Font.Size);
    Size = 6;
    memcpy(Stream.Data + HeaderSize - 4, &Size, sizeof(Size));
    Stream.Size += 6;
    SetUlong(0, Stream.Size);
    Result = Load(NULL, NULL);
    ok(Result == E_NONE && Status == TTLOAD_EUDC_SET, "returned %#lx, status %#lx\n", Result, Status);
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);

    for (Size = 0; Size < 3; Size++)
    {
        BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
        HeaderSize = Stream.Size - Font.Size;
        memmove(Stream.Data + HeaderSize - 20 + 4 * Size, Stream.Data + HeaderSize, Font.Size);
        Stream.Size -= 20 - 4 * Size;
        SetUlong(0, Stream.Size);
        SetUlong(8, 0x00020001);
        CheckLoad("version 2.1", NULL, E_NONE);
    }
}

static void TestUrls(void)
{
    static const struct
    {
        PCWSTR RootString;
        ULONG RootStringLength;
        PCWSTR Url;
        LONG Expected;
    } Cases[] =
    {
        { L"http://a.test/", 15, L"http://a.test/", E_NONE },
        { L"http://a.test/", 14, L"http://a.test/", E_NONE },
        { L"http://a.test/", 15, L"HTTP://A.TEST/page.htm", E_NONE },
        { L"http://a.test/", 15, L"http://b.test/", E_SUBSTRING_TEST_FAIL },
        { L"http://a.test/", 15, L"http://a.tes", E_SUBSTRING_TEST_FAIL },
        { L"http://a.test/", 15, L"x http://a.test/", E_SUBSTRING_TEST_FAIL },
        { L"http://a.test/", 15, L"", E_SUBSTRING_TEST_FAIL },
        { L"http://a.test/", 15, NULL, E_NONE },
        { L"http://a.test/\0http://b.test/", 30, L"http://b.test/page.htm", E_NONE },
        { L"http://a.test/\0http://b.test/", 30, L"http://c.test/", E_SUBSTRING_TEST_FAIL },
        { L"", 1, L"http://a.test/", E_SUBSTRING_TEST_FAIL },
        { NULL, 0, L"http://a.test/", E_NONE },
    };
    TTLOADINFO LoadInfo = { sizeof(LoadInfo) };
    TEST_FONT_INFO Info;
    WCHAR Url[64];
    TEST_FONT Font;
    LONG Result;
    ULONG i;

    InitFontInfo(&Info, L"Url");
    BuildFont(&Font, &Info);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        BuildEot(&Stream, &Font, Info.Family, Cases[i].RootString, Cases[i].RootStringLength, 0);

        ZeroMemory(Url, sizeof(Url));
        if (Cases[i].Url)
            lstrcpyW(Url, Cases[i].Url);
        LoadInfo.pusRefStr = Cases[i].Url ? Url : NULL;
        LoadInfo.usRefStrSize = (USHORT)(Cases[i].Url ? lstrlenW(Url) + 1 : 0);
        Result = Load(NULL, &LoadInfo);
        ok(Result == Cases[i].Expected, "%lu: returned %#lx, expected %#lx\n", i, Result, Cases[i].Expected);
        if (!Result)
            TTDeleteEmbeddedFont(Reference, 0, &Status);

        Result = Load(NULL, NULL);
        ok(Result == E_NONE, "%lu: returned %#lx without a URL\n", i, Result);
        if (!Result)
            TTDeleteEmbeddedFont(Reference, 0, &Status);
    }
}

static void CheckNames(PCWSTR Family, PCWSTR Mac, PCWSTR MacFull)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT OldFont = SelectTestFont(Dc, Family, FW_NORMAL, FALSE);
    WCHAR Unique[64], Full[64];
    TEST_FONT Font;
    BYTE *Names;

    _snwprintf(Unique, ARRAYSIZE(Unique), L"%ls:Subset", Family);
    _snwprintf(Full, ARRAYSIZE(Full), L"%ls Full", Family);

    Font.Size = GetFontData(Dc, 0, 0, Font.Data, sizeof(Font.Data));
    ok(Font.Size <= sizeof(Font.Data), "GetFontData returned %#lx\n", Font.Size);
    if (Font.Size <= sizeof(Font.Data))
    {
        ok(GetSum(Font.Data, Font.Size) == 0xB1B0AFBA, "got sum %#lx\n", GetSum(Font.Data, Font.Size));
        Names = FindTable(&Font, "name", NULL);
        ok(HasName(Names, 3, 1, Family), "Wrong family name\n");
        ok(HasName(Names, 3, 2, L"Regular"), "Wrong style name\n");
        ok(HasName(Names, 3, 3, Unique), "Wrong unique name\n");
        ok(HasName(Names, 3, 4, Full), "Wrong full name\n");
        ok(HasName(Names, 3, 5, L"Version 1.0"), "Wrong version name\n");
        if (Mac)
        {
            ok(HasName(Names, 1, 1, Mac), "Wrong Macintosh family name\n");
            ok(HasName(Names, 1, 4, MacFull), "Wrong Macintosh full name\n");
        }
    }
    DeleteObject(SelectObject(Dc, OldFont));
    DeleteDC(Dc);
}

static void TestRename(void)
{
    static WCHAR NewName[] = L"T2E New Name";
    static WCHAR EmptyName[] = L"";
    static CHAR MacName[] = "T2E Mac";
    WCHAR Name[64];
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    LONG Result;

    InitFontInfo(&Info, L"Rename");
    BuildFont(&Font, &Info);
    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
    Result = Load(NewName, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(GetTestWidth(NewName) == TEST_WIDTH, "got width %ld\n", GetTestWidth(NewName));
    ok(!GetTestWidth(Info.Family), "The original name is present\n");
    CheckNames(NewName, NULL, NULL);

    Result = TTGetNewFontName(&Reference, Name, ARRAYSIZE(Name), NULL, 0);
    ok(Result == E_NONE && !lstrcmpW(Name, NewName), "returned %#lx, %ls\n", Result, Name);
    Result = TTGetNewFontName(&Reference, Name, 4, NULL, 0);
    ok(Result == E_NONE && !lstrcmpW(Name, L"T2E"), "returned %#lx, %ls\n", Result, Name);
    lstrcpyW(Name, L"x");
    Result = TTGetNewFontName(&Reference, Name, 0, NULL, 0);
    ok(Result == E_NONE && !lstrcmpW(Name, L"x"), "returned %#lx, %ls\n", Result, Name);
    Result = TTDeleteEmbeddedFont(Reference, 0, &Status);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(!GetTestWidth(NewName), "The font is still present\n");

    CheckLoad("empty name", EmptyName, E_NAMECHANGEFAILED);

    Info.MacNames = TRUE;
    BuildFont(&Font, &Info);
    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
    Result = Load(NewName, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    CheckNames(NewName, Info.Family, Info.Full);
    TTDeleteEmbeddedFont(Reference, 0, &Status);

    Stream.Position = 0;
    Result = TTLoadEmbeddedFont(&Reference, TTLOAD_PRIVATE, &PrivStatus, 0, &Status, ReadStream, &Stream, NewName, MacName, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    CheckNames(NewName, L"T2E Mac", L"T2E Mac Full");
    TTDeleteEmbeddedFont(Reference, 0, &Status);

    Info.MacNames = FALSE;
    lstrcpyW(Info.Full, L"Other");
    BuildFont(&Font, &Info);
    BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
    CheckLoad("full name without the family", NewName, E_NAMECHANGEFAILED);
    CheckLoad("full name without the family, not renamed", NULL, E_NONE);
}

static void TestInstalled(void)
{
    WCHAR InstalledName[64];
    CHAR Directory[MAX_PATH], FileName[MAX_PATH];
    TEST_FONT Font, Other;
    TEST_FONT_INFO Info;
    DWORD Written = 0;
    HANDLE File;
    LONG Result;
    ULONG Adjustment;

    InitFontInfo(&Info, L"Installed");
    BuildFont(&Font, &Info);
    Info.Variant = 7;
    BuildFont(&Other, &Info);

    ok(GetTempPathA(ARRAYSIZE(Directory), Directory), "GetTempPath failed\n");
    Result = GetTempFileNameA(Directory, "t2e", 0, FileName);
    ok(Result != 0, "GetTempFileName failed\n");
    if (!Result)
        return;

    File = CreateFileA(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Font.Data, Font.Size, &Written, NULL);
        CloseHandle(File);
    }
    ok(Written == Font.Size, "wrote %lu bytes\n", Written);

    Result = AddFontResourceExA(FileName, 0, NULL);
    ok(Result == 1, "AddFontResourceEx added %ld fonts\n", Result);
    if (Result == 1)
    {
        BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);
        Adjustment = GetBe32(FindTable(&Font, "head", NULL) + 8);
        SetUlong(60, Adjustment);
        CheckLoad("same font", NULL, E_FONTALREADYEXISTS);
        Stream.Position = 0;
        Result = TTGetEmbeddedFontInfo(0, &PrivStatus, 0, &Status, ReadStream, &Stream, NULL);
        ok(Result == E_FONTALREADYEXISTS, "returned %#lx\n", Result);
        CheckLoad("same font, renamed", L"T2E New Name", E_NONE);

        BuildEot(&Stream, &Other, Info.Family, NULL, 0, 0);
        SetUlong(60, GetBe32(FindTable(&Other, "head", NULL) + 8));
        CheckLoad("other font", NULL, E_FONTNAMEALREADYEXISTS);

        lstrcpyW(InstalledName, Info.Family);
        InitFontInfo(&Info, L"Free");
        BuildFont(&Other, &Info);
        BuildEot(&Stream, &Other, Info.Family, NULL, 0, 0);
        CheckLoad("renamed like an installed font", InstalledName, E_FONTNAMEALREADYEXISTS);
        InitFontInfo(&Info, L"Installed");
        BuildEot(&Stream, &Font, Info.Family, NULL, 0, 0);

        ok(RemoveFontResourceExA(FileName, 0, NULL), "RemoveFontResourceEx failed\n");
        CheckLoad("removed font", NULL, E_NONE);
    }
    ok(DeleteFileA(FileName), "The font file is still open\n");
}

START_TEST(LoadEmbeddedFont)
{
    RUN_CASES(TestVisibility);
    RUN_CASES(TestParameters);
    RUN_CASES(TestHeader);
    RUN_CASES(TestUrls);
    RUN_CASES(TestRename);
    RUN_CASES(TestInstalled);
}
