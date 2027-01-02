/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests loading damaged embedded fonts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_apitest.h"

#define ROUNDS          300
#define LAST_LOAD_ERROR 0x204

static TEST_STREAM Source, Damaged;
static ULONG Seed, Loaded, Refused;

static ULONG GetRandom(ULONG Limit)
{
    ULONG High;

    Seed = Seed * 1103515245 + 12345;
    High = (Seed >> 16) & 0x7FFF;
    Seed = Seed * 1103515245 + 12345;
    return ((High << 15) | ((Seed >> 16) & 0x7FFF)) % Limit;
}

static void DrawFont(void)
{
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateBitmap(128, 64, 1, 32, NULL), OldBitmap = SelectObject(Dc, Bitmap);
    HFONT OldFont = SelectTestFont(Dc, L"T2E Damaged", FW_NORMAL, FALSE);

    TextOutW(Dc, 0, 0, L"ABC", 3);
    DeleteObject(SelectObject(Dc, OldFont));
    DeleteObject(SelectObject(Dc, OldBitmap));
    DeleteDC(Dc);
}

static void LoadDamaged(const char *Case, ULONG Round)
{
    ULONG PrivStatus, Status;
    HANDLE Reference = NULL;
    LONG Result;

    Result = TTLoadEmbeddedFont(&Reference, TTLOAD_PRIVATE, &PrivStatus, LICENSE_INSTALLABLE, &Status, ReadStream, &Damaged,
                                L"T2E Damaged", NULL, NULL);
    if (Result)
    {
        Refused++;
        ok(Result > E_API_NOTIMPL && Result <= LAST_LOAD_ERROR, "%s %lu: returned %#lx\n", Case, Round, Result);
        ok(!Reference, "%s %lu: reference %p after error %#lx\n", Case, Round, Reference, Result);
        return;
    }

    Loaded++;
    DrawFont();
    Result = TTDeleteEmbeddedFont(Reference, 0, &Status);
    ok(Result == E_NONE, "%s %lu: delete returned %#lx\n", Case, Round, Result);
}

static void ChangeBytes(ULONG Start, ULONG Size, ULONG Count)
{
    for (; Count; Count--)
        Damaged.Data[Start + GetRandom(Size)] ^= (BYTE)(1 + GetRandom(255));
}

static void TestDamaged(void)
{
    TEST_FONT_INFO Info;
    TEST_FONT Font;
    ULONG HeaderSize, Size, i;

    InitFontInfo(&Info, L"Source");
    BuildFont(&Font, &Info);
    BuildEot(&Source, &Font, Info.Family, NULL, 0, 0);
    HeaderSize = Source.Size - Font.Size;
    Seed = 1;
    Loaded = 0;
    Refused = 0;

    Damaged = Source;
    LoadDamaged("intact", 0);
    ok(Loaded == 1, "The intact font was not loaded\n");

    for (i = 0; i < ROUNDS; i++)
    {
        Damaged = Source;
        ChangeBytes(HeaderSize, Font.Size, 3);
        LoadDamaged("font", i);

        Damaged = Source;
        ChangeBytes(HeaderSize, 12 + 16 * GetBe16(Font.Data + 4), 2);
        LoadDamaged("directory", i);

        Damaged = Source;
        ChangeBytes(0, HeaderSize, 2);
        LoadDamaged("header", i);
    }
    ok(Loaded > 1 && Refused > 0, "%lu fonts were loaded and %lu refused\n", Loaded, Refused);

    Refused = 0;
    for (i = 0; i < Font.Size; i += 12)
    {
        Damaged = Source;
        Damaged.Size = HeaderSize + i;
        memcpy(Damaged.Data, &Damaged.Size, sizeof(ULONG));
        memcpy(Damaged.Data + 4, &i, sizeof(ULONG));
        LoadDamaged("truncated", i);
    }
    ok(Refused == (Font.Size + 11) / 12, "%lu truncated fonts were refused\n", Refused);

    Refused = 0;
    for (Size = 0; Size < Source.Size; Size += 12)
    {
        Damaged = Source;
        Damaged.Size = Size;
        LoadDamaged("short", Size);
    }
    ok(Refused == (Source.Size + 11) / 12, "%lu short streams were refused\n", Refused);
}

START_TEST(DamagedFonts)
{
    RUN_CASES(TestDamaged);
}
