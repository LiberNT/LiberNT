/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check zero-width lookahead in MSXML 6 schema patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "schema_pattern.h"

START_TEST(SchemaLookahead)
{
    static const SCHEMA_PATTERN_CASE cases[] = {
        { SCHEMA_BEGIN L"ab" SCHEMA_END, L"<v>ab</v>", L"<v>ba</v>" },
        { SCHEMA_BEGIN L"(?=ab)ab" SCHEMA_END, L"<v>ab</v>", L"<v>aa</v>" },
        { SCHEMA_BEGIN L"(?!ab).." SCHEMA_END, L"<v>ac</v>", L"<v>ab</v>" },
        { SCHEMA_BEGIN L"((?!ab).)*" SCHEMA_END, L"<v>aacb</v>", L"<v>zab</v>" },
        { SCHEMA_BEGIN L"(?!(a|b)c).." SCHEMA_END, L"<v>ab</v>", L"<v>bc</v>" },
        { SCHEMA_BEGIN L"(?=a)a|x" SCHEMA_END, L"<v>x</v>", L"<v>b</v>" },
        { SCHEMA_BEGIN L"(?=a|ab)ab" SCHEMA_END, L"<v>ab</v>", L"<v>ac</v>" },
        { SCHEMA_BEGIN L"(?=a(?=b)).." SCHEMA_END, L"<v>ab</v>", L"<v>ac</v>" },
        { SCHEMA_BEGIN L"(?!(?!b).)." SCHEMA_END, L"<v>b</v>", L"<v>a</v>" },
        { SCHEMA_BEGIN L"a(?!b)" SCHEMA_END, L"<v>a</v>", L"<v>ab</v>" },
        { SCHEMA_BEGIN L"(?=)" SCHEMA_END, L"<v></v>", L"<v>a</v>" },
        { SCHEMA_BEGIN L"(?=.)+a" SCHEMA_END, L"<v>a</v>", L"<v>b</v>" },
        { SCHEMA_BEGIN L"(?=(a|ab))ab" SCHEMA_END, L"<v>ab</v>", L"<v>aa</v>" },
        { SCHEMA_BEGIN L"((?!\\%[Ii].*\\%[Ii]).)*" SCHEMA_END, L"<v>start %I end</v>", L"<v>start %I end %i</v>" },
        { SCHEMA_BEGIN L"(?=ab" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"(?z)a" SCHEMA_END, NULL, NULL },
    };

    TestSchemaPatterns(cases, ARRAYSIZE(cases));
}
