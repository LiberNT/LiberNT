/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests MSXML 6 schemas that declare an encoding or use Unicode escapes in patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "schema_pattern.h"

#define DECLARED(Encoding) L"<?xml version='1.0' encoding='" Encoding L"'?>"
#define CONTROLS L"[^&quot;&amp;&lt;&gt;\\u0000-\\u0020\\u007F\\u0080-\\u009F\\u00A0\\u00AD\\u2028-\\u202F\\u3000\\uFEFF]+"

START_TEST(SchemaEncoding)
{
    static const SCHEMA_PATTERN_CASE Cases[] =
    {
        { L"<?xml version='1.0'?>" SCHEMA_BEGIN L"[a-c\u00e9]+" SCHEMA_END, L"<v>ab\u00e9</v>", L"<v>d</v>" },
        { DECLARED(L"utf-16") SCHEMA_BEGIN L"[a-c]+" SCHEMA_END, L"<v>abc</v>", L"<v>d</v>" },
        { DECLARED(L"UTF-16") SCHEMA_BEGIN L"[a-c\u00e9\u4e00]+" SCHEMA_END, L"<v>ab\u00e9\u4e00</v>", L"<v>d</v>" },
        { DECLARED(L"utf-16") L"\r\n<!-- text -->\r\n" SCHEMA_BEGIN L"\u4e00" SCHEMA_END, L"<v>\u4e00</v>", L"<v>\u4e01</v>" },
        { SCHEMA_BEGIN CONTROLS SCHEMA_END, L"<v>name\u00e9</v>", L"<v>a\u00a0b</v>" },
        { SCHEMA_BEGIN CONTROLS SCHEMA_END, L"<v>u0020</v>", L"<v>a b</v>" },
        { SCHEMA_BEGIN CONTROLS SCHEMA_END, L"<v>x</v>", L"<v>a&amp;b</v>" },
        { SCHEMA_BEGIN L"[^\\uFDD0-\\uFDEF\\uFFF9-\\uFFFF\\p{IsPrivateUse}]+" SCHEMA_END, L"<v>text \u4e00</v>", L"<v>a\ue000</v>" },
        { SCHEMA_BEGIN L"[^\\uFDD0-\\uFDEF\\uFFF9-\\uFFFF\\p{IsPrivateUse}]+" SCHEMA_END, L"<v>uF</v>", L"<v>a\ufffd</v>" },
        { SCHEMA_BEGIN L"\\u0041\\u00e9" SCHEMA_END, L"<v>A\u00e9</v>", L"<v>u0041</v>" },
        { SCHEMA_BEGIN L"\\u00412" SCHEMA_END, L"<v>A2</v>", L"<v>A</v>" },
        { SCHEMA_BEGIN L"[^!#$%&apos;\\(\\)\\*\\+,/:;=\\?@\\[\\\\\\]^_`\\|]+" SCHEMA_END, L"<v>name-1.x</v>", L"<v>a^b</v>" },
        { SCHEMA_BEGIN L"[^!#$%&apos;\\(\\)\\*\\+,/:;=\\?@\\[\\\\\\]^_`\\|]+" SCHEMA_END, L"<v>a b</v>", L"<v>a]</v>" },
        { SCHEMA_BEGIN L"[^\\s]|([^\\s].*[^\\s])" SCHEMA_END, L"<v>a b</v>", L"<v> a</v>" },
        { SCHEMA_BEGIN L"[^\\\\]*" SCHEMA_END, L"<v>a</v>", L"<v>a\\b</v>" },
        { SCHEMA_BEGIN L"\\\\[Rr][Ee][Gg]\\\\([^\\\\]+\\\\)*[^\\\\]+\\\\?" SCHEMA_END, L"<v>\\reG\\a b\\c\\</v>", L"<v>\\reg\\</v>" },
        { SCHEMA_BEGIN L"\\{[a-fA-F0-9]{8}-[a-fA-F0-9]{4}\\}|[a-fA-F0-9]{8}-[a-fA-F0-9]{4}" SCHEMA_END, L"<v>{0123abCD-ffff}</v>", L"<v>{0123abCD-ffff</v>" },
        { SCHEMA_BEGIN L"\\u" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"\\u004" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"\\u004G" SCHEMA_END, NULL, NULL },
        { SCHEMA_BEGIN L"[\\u005a-\\u0041]" SCHEMA_END, NULL, NULL },
    };

    TestSchemaPatterns(Cases, ARRAYSIZE(Cases));
}
