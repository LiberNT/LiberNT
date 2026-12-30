/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check word boundaries in MSXML 6 schema patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "schema_pattern.h"

START_TEST(SchemaWordBoundary)
{
    static const SCHEMA_PATTERN_CASE cases[] = {
        { SCHEMA_BEGIN L"[a-z]+" SCHEMA_END, L"<v>cat</v>", L"<v>1</v>" },
        { SCHEMA_BEGIN L"\\bcat\\b" SCHEMA_END, L"<v>cat</v>", L"<v>scat</v>" },
        { SCHEMA_BEGIN L"a\\Bb" SCHEMA_END, L"<v>ab</v>", L"<v>a-b</v>" },
        { SCHEMA_BEGIN L"a\\b-" SCHEMA_END, L"<v>a-</v>", L"<v>aa</v>" },
        { SCHEMA_BEGIN L"-\\ba" SCHEMA_END, L"<v>-a</v>", L"<v>--</v>" },
        { SCHEMA_BEGIN L"\\b.\\b" SCHEMA_END, L"<v>_</v>", L"<v>-</v>" },
        { SCHEMA_BEGIN L"\\b." SCHEMA_END, L"<v>&#233;</v>", L"<v>&#x301;</v>" },
        { SCHEMA_BEGIN L".\\b" SCHEMA_END, L"<v>&#20013;</v>", L"<v>!</v>" },
        { SCHEMA_BEGIN L"\\B" SCHEMA_END, L"<v></v>", L"<v>a</v>" },
        { SCHEMA_BEGIN L"\\b?" SCHEMA_END, L"<v></v>", L"<v>x</v>" },
        { SCHEMA_BEGIN L"\\bms-resource:.{1,256}" SCHEMA_END, L"<v>ms-resource:item</v>", L"<v>ms-resource:</v>" },
        { SCHEMA_BEGIN L"(\\b)*a" SCHEMA_END, L"<v>a</v>", L"<v>ba</v>" },
        { SCHEMA_BEGIN L"(\\b){2}a" SCHEMA_END, L"<v>a</v>", L"<v>ab</v>" },
        { SCHEMA_BEGIN L"(a|\\b)*" SCHEMA_END, L"<v>aaa</v>", L"<v>a-b</v>" },
        { SCHEMA_BEGIN L"a(\\b|-)b" SCHEMA_END, L"<v>a-b</v>", L"<v>ab</v>" },
        { SCHEMA_BEGIN L"\\B\\B" SCHEMA_END, L"<v></v>", L"<v>a</v>" },
        { SCHEMA_BEGIN L"\\b.\\b" SCHEMA_END, L"<v>&#x660;</v>", L"<v>&#x2164;</v>" },
        { SCHEMA_BEGIN L"\\b.\\b" SCHEMA_END, L"<v>&#x203f;</v>", L"<v>&#x200d;</v>" },
        { SCHEMA_BEGIN L"[\\B]" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"[\\b-b]" SCHEMA_END, L"<v>a</v>", L"<v>z</v>" },
        { SCHEMA_BEGIN L"[a-\\b]" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"[\\bZ]" SCHEMA_END, L"<v>Z</v>", L"<v>b</v>" },
    };

    TestSchemaPatterns(cases, ARRAYSIZE(cases));
}
