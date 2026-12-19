/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Match UTF-16 code units in MSXML 6 schema patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "schema_pattern.h"

START_TEST(SchemaUtf16Patterns)
{
    static const SCHEMA_PATTERN_CASE cases[] = {
        { SCHEMA_BEGIN L"." SCHEMA_END, L"<v>a</v>", L"<v>&#x10400;</v>" },
        { SCHEMA_BEGIN L".{2}" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>a</v>" },
        { SCHEMA_BEGIN L".." SCHEMA_END, L"<v>&#x1f642;</v>", L"<v>&#x4e2d;</v>" },
        { SCHEMA_BEGIN L"&#x10400;" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>&#x10401;</v>" },
        { SCHEMA_BEGIN L"&#x10400;+" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>&#x10400;&#x10400;</v>" },
        { SCHEMA_BEGIN L"[&#x10400;]{2}" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>&#x10401;</v>" },
        { SCHEMA_BEGIN L"\\uD801\\uDC00" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>&#x10401;</v>" },
        { SCHEMA_BEGIN L"\\uD801.?" SCHEMA_END, L"<v>&#x10401;</v>", L"<v>&#x10800;</v>" },
        { SCHEMA_BEGIN L".\\uDC00" SCHEMA_END, L"<v>&#x10800;</v>", L"<v>&#x10401;</v>" },
        { SCHEMA_BEGIN L"[\\uD800-\\uDBFF][\\uDC00-\\uDFFF]" SCHEMA_END, L"<v>&#xf0001;</v>", L"<v>aa</v>" },
        { SCHEMA_BEGIN L"\\P{Lo}\\P{Lo}" SCHEMA_END, L"<v>&#x10400;</v>", L"<v>&#x4e2d;</v>" },
        { SCHEMA_BEGIN L"\\p{C}\\p{C}" SCHEMA_END, L"<v>&#xe123;&#xe123;</v>", L"<v>&#x10400;</v>" },
    };

    TestSchemaPatterns(cases, ARRAYSIZE(cases));
}
