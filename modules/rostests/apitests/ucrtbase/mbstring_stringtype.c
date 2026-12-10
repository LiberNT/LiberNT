/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test multibyte string byte types
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <stddef.h>

typedef struct { unsigned char Bytes[10]; size_t Count; const char *Name; } SCase;
static const SCase SCases[] =
{
    { { 'A', 'b', 'c', 0 }, 0, "ascii0" }, { { 'A', 'b', 'c', 0 }, 1, "ascii1" },
    { { 'A', 'b', 'c', 0 }, 2, "ascii2" }, { { 'A', 'b', 'c', 0 }, 3, "ascii3" },
    { { 0x81, 0x40, 0 }, 0, "dbcs0" }, { { 0x81, 0x40, 0 }, 1, "dbcs1" }, { { 0x81, 0x40, 0 }, 2, "dbcs2" },
    { { 'A', 0x81, 0x40, 'Z', 0 }, 1, "mix1" }, { { 'A', 0x81, 0x40, 'Z', 0 }, 2, "mix2" },
    { { 'A', 0x81, 0x40, 'Z', 0 }, 3, "mix3" }, { { 'A', 0x81, 0x40, 'Z', 0 }, 4, "mix4" },
    { { 0x81, 0x81, 0x81, 0 }, 0, "amb0" }, { { 0x81, 0x81, 0x81, 0 }, 1, "amb1" },
    { { 0x81, 0x81, 0x81, 0 }, 2, "amb2" }, { { 0x81, 0x81, 0x81, 0 }, 3, "amb3" },
    { { 0x81, 0x20, 'A', 0 }, 0, "badlo0" }, { { 0x81, 0x20, 'A', 0 }, 1, "badlo1" }, { { 0x81, 0x20, 'A', 0 }, 2, "badlo2" },
    { { 0x81, 0x00, 'A', 0 }, 0, "badnul0" }, { { 0x81, 0x00, 'A', 0 }, 1, "badnul1" }, { { 0x81, 0x00, 'A', 0 }, 2, "badnul2" },
    { { 0xa1, 0xb1, 0 }, 0, "half0" }, { { 0xa1, 0xb1, 0 }, 1, "half1" },
    { { 'A', 0, 0x81, 0x40, 0 }, 0, "enul0" }, { { 'A', 0, 0x81, 0x40, 0 }, 1, "enul1" },
    { { 'A', 0, 0x81, 0x40, 0 }, 2, "enul2" }, { { 'A', 0, 0x81, 0x40, 0 }, 3, "enul3" },
    { { 0x40, 0x7e, 0x80, 0xfc, 0 }, 0, "trb0" }, { { 0x40, 0x7e, 0x80, 0xfc, 0 }, 1, "trb1" },
    { { 0x40, 0x7e, 0x80, 0xfc, 0 }, 2, "trb2" }, { { 0x40, 0x7e, 0x80, 0xfc, 0 }, 3, "trb3" },
    { { 0x20, 0x7e, 0xa1, 0xdf, 0 }, 0, "valids0" }, { { 0x20, 0x7e, 0xa1, 0xdf, 0 }, 1, "valids1" },
    { { 0x20, 0x7e, 0xa1, 0xdf, 0 }, 2, "valids2" }, { { 0x20, 0x7e, 0xa1, 0xdf, 0 }, 3, "valids3" },
    { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 0, "inv0" }, { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 1, "inv1" },
    { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 2, "inv2" }, { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 3, "inv3" },
    { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 4, "inv4" }, { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 5, "inv5" },
    { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 6, "inv6" }, { { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0 }, 7, "inv7" },
    { { 0x81, 0x9f, 0xe0, 0xfc, 0 }, 0, "leads0" }, { { 0x81, 0x9f, 0xe0, 0xfc, 0 }, 1, "leads1" },
    { { 0x81, 0x9f, 0xe0, 0xfc, 0 }, 2, "leads2" }, { { 0x81, 0x9f, 0xe0, 0xfc, 0 }, 3, "leads3" }
};
typedef struct { unsigned int Locale; unsigned int CaseIndex; size_t Count; int Result; int Error; } SB_ROW;
static const SB_ROW Rows[] =
{
    { 0, 0, 0, 0, 7 },
    { 0, 1, 1, 0, 7 },
    { 0, 2, 2, 0, 7 },
    { 0, 3, 3, 0, 7 },
    { 0, 4, 0, 0, 7 },
    { 0, 5, 1, 0, 7 },
    { 0, 6, 2, 0, 7 },
    { 0, 7, 1, 0, 7 },
    { 0, 8, 2, 0, 7 },
    { 0, 9, 3, 0, 7 },
    { 0, 10, 4, 0, 7 },
    { 0, 11, 0, 0, 7 },
    { 0, 12, 1, 0, 7 },
    { 0, 13, 2, 0, 7 },
    { 0, 14, 3, 0, 7 },
    { 0, 15, 0, 0, 7 },
    { 0, 16, 1, 0, 7 },
    { 0, 17, 2, 0, 7 },
    { 0, 18, 0, 0, 7 },
    { 0, 19, 1, 0, 7 },
    { 0, 20, 2, 0, 7 },
    { 0, 21, 0, 0, 7 },
    { 0, 22, 1, 0, 7 },
    { 0, 23, 0, 0, 7 },
    { 0, 24, 1, 0, 7 },
    { 0, 25, 2, 0, 7 },
    { 0, 26, 3, 0, 7 },
    { 0, 27, 0, 0, 7 },
    { 0, 28, 1, 0, 7 },
    { 0, 29, 2, 0, 7 },
    { 0, 30, 3, 0, 7 },
    { 0, 31, 0, 0, 7 },
    { 0, 32, 1, 0, 7 },
    { 0, 33, 2, 0, 7 },
    { 0, 34, 3, 0, 7 },
    { 0, 35, 0, 0, 7 },
    { 0, 36, 1, 0, 7 },
    { 0, 37, 2, 0, 7 },
    { 0, 38, 3, 0, 7 },
    { 0, 39, 4, 0, 7 },
    { 0, 40, 5, 0, 7 },
    { 0, 41, 6, 0, 7 },
    { 0, 42, 7, 0, 7 },
    { 0, 43, 0, 0, 7 },
    { 0, 44, 1, 0, 7 },
    { 0, 45, 2, 0, 7 },
    { 0, 46, 3, 0, 7 },
    { 1, 0, 0, 0, 7 },
    { 1, 1, 1, 0, 7 },
    { 1, 2, 2, 0, 7 },
    { 1, 3, 3, -1, 7 },
    { 1, 4, 0, 1, 7 },
    { 1, 5, 1, 2, 7 },
    { 1, 6, 2, -1, 7 },
    { 1, 7, 1, 1, 7 },
    { 1, 8, 2, 2, 7 },
    { 1, 9, 3, 0, 7 },
    { 1, 10, 4, -1, 7 },
    { 1, 11, 0, 1, 7 },
    { 1, 12, 1, 2, 7 },
    { 1, 13, 2, 1, 7 },
    { 1, 14, 3, -1, 7 },
    { 1, 15, 0, 1, 7 },
    { 1, 16, 1, -1, 7 },
    { 1, 17, 2, 0, 7 },
    { 1, 18, 0, 1, 7 },
    { 1, 19, 1, -1, 7 },
    { 1, 21, 0, 0, 7 },
    { 1, 22, 1, 0, 7 },
    { 1, 23, 0, 0, 7 },
    { 1, 24, 1, -1, 7 },
    { 1, 27, 0, 0, 7 },
    { 1, 28, 1, 0, 7 },
    { 1, 29, 2, -1, 7 },
    { 1, 30, 3, 1, 7 },
    { 1, 31, 0, 0, 7 },
    { 1, 32, 1, 0, 7 },
    { 1, 33, 2, 0, 7 },
    { 1, 34, 3, 0, 7 },
    { 1, 35, 0, -1, 7 },
    { 1, 36, 1, -1, 7 },
    { 1, 37, 2, -1, 7 },
    { 1, 38, 3, -1, 7 },
    { 1, 39, 4, -1, 7 },
    { 1, 40, 5, -1, 7 },
    { 1, 41, 6, -1, 7 },
    { 1, 42, 7, -1, 7 },
    { 1, 43, 0, 1, 7 },
    { 1, 44, 1, 2, 7 },
    { 1, 45, 2, 1, 7 },
    { 1, 46, 3, 2, 7 },
};

START_TEST(mbstring_stringtype)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");
    _locale_t Locales[2] = { CLocale, Japanese };
    unsigned int Index;

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        const unsigned char *String;
        int Result;
        int Error;

        String = Rows[Index].CaseIndex == 0xff ? NULL : SCases[Rows[Index].CaseIndex].Bytes;
        errno = 7;
        Result = _mbsbtype_l(String, Rows[Index].Count, Locales[Rows[Index].Locale]);
        Error = errno;
        ok(Result == Rows[Index].Result, "Row %u: expected result %d, got %d\n", Index, Rows[Index].Result, Result);
        ok(Error == Rows[Index].Error, "Row %u: expected errno %d, got %d\n", Index, Rows[Index].Error, Error);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
