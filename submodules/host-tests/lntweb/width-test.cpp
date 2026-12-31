/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Widths of words are kept between drawings of a page
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "textwidths.h"

#include <cstdio>

static int Failures;

#define CHECK(Condition) \
    do \
    { \
        if (!(Condition)) \
        { \
            printf("line %d: %s\n", __LINE__, #Condition); \
            Failures++; \
        } \
    } while (0)

int
main()
{
    lntweb::TextWidths Widths;
    size_t Regular = Widths.Font(L"400 Arial 16"), Bold = Widths.Font(L"700 Arial 16");
    int Width = 0;

    CHECK(Regular != Bold);
    CHECK(Widths.Font(L"400 Arial 16") == Regular);
    CHECK(!Widths.Find(Regular, "word", Width));
    Widths.Add(Regular, "word", 30, Widths.Generation());
    CHECK(Widths.Find(Regular, "word", Width) && Width == 30);
    CHECK(!Widths.Find(Bold, "word", Width));
    Widths.Add(Bold, "word", 34, Widths.Generation());
    CHECK(Widths.Find(Bold, "word", Width) && Width == 34);
    CHECK(Widths.Find(Regular, "word", Width) && Width == 30);

    unsigned Before = Widths.Generation();
    Widths.FontsChanged();
    CHECK(!Widths.Find(Regular, "word", Width));
    Widths.Add(Regular, "word", 30, Before);
    CHECK(!Widths.Find(Regular, "word", Width));
    CHECK(Widths.Font(L"700 Arial 16") == Bold);
    Widths.Add(Regular, "word", 28, Widths.Generation());
    CHECK(Widths.Find(Regular, "word", Width) && Width == 28);

    std::string Long(LNTWEB_WIDTH_LENGTH, 'a');
    Widths.Add(Regular, Long, 500, Widths.Generation());
    CHECK(Widths.Find(Regular, Long, Width) && Width == 500);
    Long += 'a';
    Widths.Add(Regular, Long, 508, Widths.Generation());
    CHECK(!Widths.Find(Regular, Long, Width));

    for (int Index = 0; Index < 3 * LNTWEB_WIDTHS; Index++)
    {
        Widths.Add(Index % 2 ? Regular : Bold, std::to_string(Index), Index, Widths.Generation());
        if (!Widths.Find(Index % 2 ? Regular : Bold, std::to_string(Index), Width) || Width != Index ||
            Widths.Count() > LNTWEB_WIDTHS)
        {
            CHECK(!"a width is lost or too many are kept");
            break;
        }
    }

    printf("lntweb.width: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
