/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests writing embedded fonts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_apitest.h"

static TEST_STREAM Stream;

static LONG Embed(HDC Dc, ULONG Flags, ULONG CharSet, ULONG *PrivStatus, ULONG *Status, TTEMBEDINFO *Info)
{
    *PrivStatus = 0xDEAD;
    *Status = 0xDEAD;
    Stream.Size = 0;
    return TTEmbedFont(Dc, Flags, CharSet, PrivStatus, Status, WriteStream, &Stream, NULL, 0, 0, Info);
}

static ULONG GetUlong(ULONG Offset)
{
    ULONG Value;

    memcpy(&Value, Stream.Data + Offset, sizeof(Value));
    return Value;
}

static USHORT GetUshort(ULONG Offset)
{
    USHORT Value;

    memcpy(&Value, Stream.Data + Offset, sizeof(Value));
    return Value;
}

static ULONG CheckName(ULONG Offset, PCWSTR Name, BOOL Terminated)
{
    ULONG Size = (lstrlenW(Name) + (Terminated ? 1 : 0)) * sizeof(WCHAR);

    ok(GetUshort(Offset) == 0, "%ls: padding %#x\n", Name, GetUshort(Offset));
    ok(GetUshort(Offset + 2) == Size, "%ls: got size %u, expected %lu\n", Name, GetUshort(Offset + 2), Size);
    ok(!memcmp(Stream.Data + Offset + 4, Name, Size), "%ls: got %.*ls\n", Name, (int)(Size / sizeof(WCHAR)), (PCWSTR)(Stream.Data + Offset + 4));
    return Offset + 4 + GetUshort(Offset + 2);
}

static void CheckFontData(const TEST_FONT *Font, ULONG Offset)
{
    ULONG i;

    ok(Stream.Size == Offset + Font->Size, "got size %lu, expected %lu\n", Stream.Size, Offset + Font->Size);
    for (i = 0; i < Font->Size && (BYTE)(Stream.Data[Offset + i] ^ 0x50) == Font->Data[i]; i++);
    ok(i == Font->Size, "The font data differs at %lu\n", i);
}

static void TestHeader(HDC Dc, TEST_FONT *Font, const TEST_FONT_INFO *Info)
{
    static const BYTE Panose[] = { 2, 11, 5, 2, 4, 3, 4, 2, 2, 3 };
    static WCHAR RootString[] = L"http://a.test/";
    TTEMBEDINFO EmbedInfo = { sizeof(EmbedInfo), ARRAYSIZE(RootString), RootString };
    ULONG PrivStatus, Status, Offset, Checksum = 0, i;
    LONG Result;

    Result = Embed(Dc, TTEMBED_RAW, CHARSET_UNICODE, &PrivStatus, &Status, &EmbedInfo);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(PrivStatus == EMBED_INSTALLABLE, "got privileges %lu\n", PrivStatus);
    ok(Status == 0, "got status %#lx\n", Status);

    ok(GetUlong(0) == Stream.Size, "got size %lu, wrote %lu\n", GetUlong(0), Stream.Size);
    ok(GetUlong(4) == Font->Size, "got font size %lu\n", GetUlong(4));
    ok(GetUlong(8) == 0x00020002, "got version %#lx\n", GetUlong(8));
    ok(GetUlong(12) == TTEMBED_XORENCRYPTDATA, "got flags %#lx\n", GetUlong(12));
    ok(!memcmp(Stream.Data + 16, Panose, sizeof(Panose)), "Wrong PANOSE\n");
    ok(Stream.Data[27] == 0, "got italic %#x\n", Stream.Data[27]);
    ok(GetUlong(28) == FW_NORMAL, "got weight %lu\n", GetUlong(28));
    ok(GetUshort(32) == 0, "got fsType %#x\n", GetUshort(32));
    ok(GetUshort(34) == 0x504C, "got magic %#x\n", GetUshort(34));
    ok(GetUlong(36) == 0x11 && GetUlong(40) == 0x22 && GetUlong(44) == 0x44 && GetUlong(48) == 0x88,
       "got Unicode ranges %#lx %#lx %#lx %#lx\n", GetUlong(36), GetUlong(40), GetUlong(44), GetUlong(48));
    ok(GetUlong(52) == 1 && GetUlong(56) == 0x40000000, "got code pages %#lx %#lx\n", GetUlong(52), GetUlong(56));
    ok(GetUlong(60) == GetBe32(FindTable(Font, "head", NULL) + 8), "got checksum adjustment %#lx\n", GetUlong(60));

    Offset = CheckName(80, Info->Family, TRUE);
    Offset = CheckName(Offset, L"Regular", TRUE);
    Offset = CheckName(Offset, L"Version 1.0", FALSE);
    Offset = CheckName(Offset, Info->Full, FALSE);
    ok(GetUshort(Offset + 2) == sizeof(RootString), "got root string size %u\n", GetUshort(Offset + 2));
    ok(!memcmp(Stream.Data + Offset + 4, RootString, sizeof(RootString)), "Wrong root string\n");
    for (i = 0; i < sizeof(RootString); i++)
        Checksum += ((const BYTE *)RootString)[i];
    Offset += 4 + sizeof(RootString);
    ok(GetUlong(Offset) == (Checksum ^ 0x50475342), "got root string checksum %#lx\n", GetUlong(Offset));
    ok(GetUlong(Offset + 4) == 1252, "got code page %lu\n", GetUlong(Offset + 4));
    ok(!GetUlong(Offset + 8) && !GetUlong(Offset + 12) && !GetUlong(Offset + 16), "The signature or EUDC fields are set\n");
    CheckFontData(Font, Offset + 20);
}

static void TestParameters(HDC Dc)
{
    static const ULONG Accepted[] = { TTEMBED_FAILIFVARIATIONSIMULATED, TTEMBED_EMBEDEUDC, TTEMBED_VALIDATIONTESTS, TTEMBED_WEBOBJECT };
    static const ULONG Refused[] = { 0x2, 0x8, 0x100, 0x10000, 0x40000000, 0x80000000 };
    ULONG PrivStatus, Status, i, Full;
    LONG Result;

    for (i = 0; i < ARRAYSIZE(Accepted); i++)
    {
        Result = Embed(Dc, Accepted[i], CHARSET_UNICODE, &PrivStatus, &Status, NULL);
        ok(Result == E_NONE, "flags %#lx returned %#lx\n", Accepted[i], Result);
        ok(GetUlong(12) == (Accepted[i] | TTEMBED_XORENCRYPTDATA), "flags %#lx: wrote %#lx\n", Accepted[i], GetUlong(12));
    }
    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        Result = Embed(Dc, Refused[i], CHARSET_UNICODE, &PrivStatus, &Status, NULL);
        ok(Result == E_FLAGSINVALID, "flags %#lx returned %#lx\n", Refused[i], Result);
        ok(PrivStatus == 0xDEAD && Status == 0xDEAD && !Stream.Size, "flags %#lx changed the output\n", Refused[i]);
    }

    Result = Embed(Dc, 0, CHARSET_SYMBOL, &PrivStatus, &Status, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    Result = Embed(Dc, 0, CHARSET_GLYPHIDX, &PrivStatus, &Status, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(GetUlong(12) == (TTEMBED_XORENCRYPTDATA | 0x20000000), "wrote flags %#lx\n", GetUlong(12));
    Full = Stream.Size;
    Result = Embed(Dc, 0, 0, &PrivStatus, &Status, NULL);
    ok(Result == E_CHARSETINVALID, "returned %#lx\n", Result);
    Result = Embed(Dc, 0, 4, &PrivStatus, &Status, NULL);
    ok(Result == E_CHARSETINVALID, "returned %#lx\n", Result);

    Result = Embed(NULL, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_HDCINVALID, "returned %#lx\n", Result);
    Result = TTEmbedFont(Dc, 0, CHARSET_UNICODE, NULL, &Status, WriteStream, &Stream, NULL, 0, 0, NULL);
    ok(Result == E_PRIVSTATUSINVALID, "returned %#lx\n", Result);
    Result = TTEmbedFont(Dc, 0, CHARSET_UNICODE, &PrivStatus, NULL, WriteStream, &Stream, NULL, 0, 0, NULL);
    ok(Result == E_STATUSINVALID, "returned %#lx\n", Result);
    Result = TTEmbedFont(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL, &Stream, NULL, 0, 0, NULL);
    ok(Result == E_STREAMINVALID, "returned %#lx\n", Result);

    Stream.Size = 0;
    Result = TTEmbedFontEx(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, WriteStream, &Stream, NULL, 0, 0, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(Stream.Size == Full, "wrote %lu bytes, expected %lu\n", Stream.Size, Full);

    Stream.Limit = 1;
    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_SAVETOSTREAMFAILED, "returned %#lx\n", Result);
    Stream.Limit = Full - 1;
    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_SAVETOSTREAMFAILED, "returned %#lx\n", Result);
    Stream.Limit = 0;
}

static void TestReload(HDC Dc, HANDLE Memory, PCWSTR Family)
{
    ULONG PrivStatus, Status;
    HANDLE Reference = NULL;
    LONG Result;

    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    RemoveFontMemResourceEx(Memory);
    ok(!GetTestWidth(Family), "The font is still present\n");

    Stream.Position = 0;
    Result = TTLoadEmbeddedFont(&Reference, TTLOAD_PRIVATE, &PrivStatus, LICENSE_INSTALLABLE, &Status, ReadStream, &Stream, NULL, NULL, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(GetTestWidth(Family) == TEST_WIDTH, "got width %ld\n", GetTestWidth(Family));
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);
}

static void TestReducedFont(HDC Dc, const TEST_FONT_INFO *Info)
{
    static USHORT Characters[] = { 'A' };
    ULONG PrivStatus, Status;
    HANDLE Reference = NULL;
    LONG Result;

    Stream.Size = 0;
    Stream.Position = 0;
    Result = TTEmbedFont(Dc, TTEMBED_SUBSET, CHARSET_UNICODE, &PrivStatus, &Status, WriteStream, &Stream, Characters,
                         ARRAYSIZE(Characters), 0, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(!(GetUlong(12) & TTEMBED_SUBSET) == !!(Status & TTEMBED_SUBSETCANCEL), "flags %#lx do not match status %#lx\n", GetUlong(12), Status);

    Result = TTLoadEmbeddedFont(&Reference, TTLOAD_PRIVATE, &PrivStatus, LICENSE_INSTALLABLE, &Status, ReadStream, &Stream,
                                L"T2E Reduced", NULL, NULL);
    ok(Result == E_NONE, "%ls: returned %#lx\n", Info->Family, Result);
    if (!Result)
        TTDeleteEmbeddedFont(Reference, 0, &Status);
}

static void TestSimulated(PCWSTR Family)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT OldFont = SelectTestFont(Dc, Family, FW_BOLD, TRUE);
    ULONG PrivStatus, Status;
    LONG Result;

    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(Status == TTEMBED_VARIATIONSIMULATED, "got status %#lx\n", Status);
    ok(Stream.Data[27] == 0 && GetUlong(28) == FW_NORMAL, "got italic %#x, weight %lu\n", Stream.Data[27], GetUlong(28));

    Result = Embed(Dc, TTEMBED_FAILIFVARIATIONSIMULATED, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_FONTVARIATIONSIMULATED, "returned %#lx\n", Result);
    ok(!Stream.Size, "wrote %lu bytes\n", Stream.Size);

    DeleteObject(SelectObject(Dc, OldFont));
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_NOTATRUETYPEFONT, "returned %#lx\n", Result);
    DeleteDC(Dc);
}

static void TestEmbed(void)
{
    HDC Dc = CreateCompatibleDC(NULL);
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    HFONT OldFont;
    HANDLE Memory;
    DWORD Count;

    InitFontInfo(&Info, L"Embed");
    BuildFont(&Font, &Info);
    Memory = AddFontMemResourceEx(Font.Data, Font.Size, NULL, &Count);
    ok(Memory != NULL, "AddFontMemResourceEx failed\n");
    OldFont = SelectTestFont(Dc, Info.Family, FW_NORMAL, FALSE);

    TestHeader(Dc, &Font, &Info);
    TestParameters(Dc);
    TestReducedFont(Dc, &Info);
    TestSimulated(Info.Family);
    TestReload(Dc, Memory, Info.Family);

    DeleteObject(SelectObject(Dc, OldFont));
    DeleteDC(Dc);
}

static void TestPrivileges(void)
{
    static const struct
    {
        USHORT Type;
        ULONG Privileges;
    } Cases[] =
    {
        { 0x0000, EMBED_INSTALLABLE },
        { 0x0001, EMBED_INSTALLABLE },
        { 0x0002, EMBED_NOEMBEDDING },
        { 0x0004, EMBED_PREVIEWPRINT },
        { 0x0006, EMBED_PREVIEWPRINT },
        { 0x0008, EMBED_EDITABLE },
        { 0x000C, EMBED_EDITABLE },
        { 0x0010, EMBED_NOEMBEDDING },
        { 0x0080, EMBED_NOEMBEDDING },
        { 0x0014, EMBED_PREVIEWPRINT },
        { 0x0200, EMBED_INSTALLABLE },
        { 0x0202, EMBED_NOEMBEDDING },
    };
    ULONG PrivStatus, Status, i;
    TEST_FONT_INFO Info;
    WCHAR Name[16];
    TEST_FONT Font;
    HFONT OldFont;
    HANDLE Memory;
    DWORD Count;
    LONG Result;
    HDC Dc;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        _snwprintf(Name, ARRAYSIZE(Name), L"Type%x", Cases[i].Type);
        InitFontInfo(&Info, Name);
        Info.Type = Cases[i].Type;
        BuildFont(&Font, &Info);
        Memory = AddFontMemResourceEx(Font.Data, Font.Size, NULL, &Count);
        ok(Memory != NULL, "AddFontMemResourceEx failed\n");
        Dc = CreateCompatibleDC(NULL);
        OldFont = SelectTestFont(Dc, Info.Family, FW_NORMAL, FALSE);

        Result = TTGetEmbeddingType(Dc, &PrivStatus);
        ok(Result == E_NONE, "%#x: returned %#lx\n", Cases[i].Type, Result);
        ok(PrivStatus == Cases[i].Privileges, "%#x: got type %lu\n", Cases[i].Type, PrivStatus);

        Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
        ok(PrivStatus == Cases[i].Privileges, "%#x: got privileges %lu\n", Cases[i].Type, PrivStatus);
        if (Cases[i].Privileges == EMBED_NOEMBEDDING)
        {
            ok(Result == E_FONTNOTEMBEDDABLE, "%#x: returned %#lx\n", Cases[i].Type, Result);
            ok(!Stream.Size, "%#x: wrote %lu bytes\n", Cases[i].Type, Stream.Size);
        }
        else
        {
            ok(Result == E_NONE, "%#x: returned %#lx\n", Cases[i].Type, Result);
            ok(GetUshort(32) == Cases[i].Type, "%#x: wrote type %#x\n", Cases[i].Type, GetUshort(32));
        }

        DeleteObject(SelectObject(Dc, OldFont));
        DeleteDC(Dc);
        RemoveFontMemResourceEx(Memory);
    }
}

static void CheckCollectionFace(const TEST_FONT *Font)
{
    TEST_FONT Written;
    ULONG HeaderSize = GetUlong(0) - GetUlong(4), ExpectedSize, Size, i;
    BYTE *Table, *Expected;

    ok(GetUlong(0) == Stream.Size && GetUlong(4) <= sizeof(Written.Data), "got sizes %lu and %lu\n", GetUlong(0), GetUlong(4));
    if (GetUlong(0) != Stream.Size || GetUlong(4) > sizeof(Written.Data))
        return;

    Written.Size = GetUlong(4);
    for (i = 0; i < Written.Size; i++)
        Written.Data[i] = Stream.Data[HeaderSize + i] ^ 0x50;

    ok(GetBe32(Written.Data) == 0x00010000, "got font version %#lx\n", GetBe32(Written.Data));
    Expected = FindTable((TEST_FONT *)Font, "name", &ExpectedSize);
    Table = FindTable(&Written, "name", &Size);
    ok(Table != NULL, "The name table is missing\n");
    if (!Table)
        return;
    ok(Table + Size <= Written.Data + Written.Size, "The name table is outside the font\n");
    ok(Size == ExpectedSize && !memcmp(Table, Expected, Size), "The name table is not the one of the face\n");
}

static BOOL WriteFontFile(PCSTR FileName, const BYTE *Data, ULONG Size)
{
    HANDLE File = CreateFileA(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static LONG EmbedFile(HDC Dc, PCSTR FileName, USHORT Index, ULONG *PrivStatus, ULONG *Status)
{
    *PrivStatus = 0xDEAD;
    *Status = 0xDEAD;
    Stream.Size = 0;
    return TTEmbedFontFromFileA(Dc, FileName, Index, 0, CHARSET_UNICODE, PrivStatus, Status, WriteStream, &Stream, NULL, 0, 0, NULL);
}

static void TestCollectionAndFile(void)
{
    CHAR Directory[MAX_PATH], FileName[MAX_PATH];
    TEST_FONT First, Second, Collection;
    TEST_FONT_INFO FirstInfo, SecondInfo;
    HDC Dc = CreateCompatibleDC(NULL);
    ULONG PrivStatus, Status;
    HFONT OldFont;
    HANDLE Memory;
    DWORD Count;
    LONG Result;

    InitFontInfo(&FirstInfo, L"First");
    InitFontInfo(&SecondInfo, L"Second");
    SecondInfo.Type = LICENSE_EDITABLE;
    BuildFont(&First, &FirstInfo);
    BuildFont(&Second, &SecondInfo);
    BuildCollection(&Collection, &First, &Second);

    Memory = AddFontMemResourceEx(Collection.Data, Collection.Size, NULL, &Count);
    ok(Memory != NULL && Count == 2, "AddFontMemResourceEx added %lu fonts\n", Count);
    OldFont = SelectTestFont(Dc, SecondInfo.Family, FW_NORMAL, FALSE);
    Result = Embed(Dc, 0, CHARSET_UNICODE, &PrivStatus, &Status, NULL);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(PrivStatus == EMBED_EDITABLE, "got privileges %lu\n", PrivStatus);
    if (!Result)
        CheckCollectionFace(&Second);

    ok(GetTempPathA(ARRAYSIZE(Directory), Directory), "GetTempPath failed\n");
    Result = GetTempFileNameA(Directory, "t2e", 0, FileName);
    ok(Result != 0, "GetTempFileName failed\n");
    if (!Result)
        goto Exit;

    Result = EmbedFile(Dc, FileName, 0, &PrivStatus, &Status);
    ok(Result == E_FILE_NOT_FOUND, "empty file: returned %#lx\n", Result);

    ok(WriteFontFile(FileName, Collection.Data, Collection.Size), "Could not write the font file\n");
    Result = EmbedFile(Dc, FileName, 0, &PrivStatus, &Status);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(PrivStatus == EMBED_INSTALLABLE, "got privileges %lu\n", PrivStatus);
    CheckName(80, SecondInfo.Family, TRUE);
    if (!Result)
        CheckCollectionFace(&First);
    Result = EmbedFile(Dc, FileName, 1, &PrivStatus, &Status);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(PrivStatus == EMBED_EDITABLE, "got privileges %lu\n", PrivStatus);
    Result = EmbedFile(Dc, FileName, 2, &PrivStatus, &Status);
    ok(Result == E_TTC_INDEX_OUT_OF_RANGE, "returned %#lx\n", Result);

    ok(WriteFontFile(FileName, First.Data, First.Size), "Could not write the font file\n");
    Result = EmbedFile(Dc, FileName, 5, &PrivStatus, &Status);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    if (!Result)
        CheckFontData(&First, GetUlong(0) - GetUlong(4));
    Result = EmbedFile(NULL, FileName, 0, &PrivStatus, &Status);
    ok(Result == E_HDCINVALID, "returned %#lx\n", Result);

    ok(WriteFontFile(FileName, First.Data, 300), "Could not write the font file\n");
    Result = EmbedFile(Dc, FileName, 0, &PrivStatus, &Status);
    ok(Result == E_ERRORREADINGFONTDATA, "truncated file: returned %#lx\n", Result);

    ok(DeleteFileA(FileName), "The font file is still open\n");
    Result = EmbedFile(Dc, FileName, 0, &PrivStatus, &Status);
    ok(Result == E_FILE_NOT_FOUND, "missing file: returned %#lx\n", Result);
    Result = EmbedFile(Dc, NULL, 0, &PrivStatus, &Status);
    ok(Result == E_FILE_NOT_FOUND, "returned %#lx\n", Result);

Exit:
    DeleteObject(SelectObject(Dc, OldFont));
    DeleteDC(Dc);
    RemoveFontMemResourceEx(Memory);
}

START_TEST(EmbedFont)
{
    RUN_CASES(TestEmbed);
    RUN_CASES(TestPrivileges);
    RUN_CASES(TestCollectionAndFile);
}
