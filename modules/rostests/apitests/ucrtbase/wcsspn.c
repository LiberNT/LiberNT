/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcsspn prefixes and wide characters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsspn)
{
    static const wchar_t Text[] = { L'a', L'a', 0x0161, L'b', 0, L'a', 0 };
    typedef size_t (__cdecl *SpanFn)(const wchar_t *, const wchar_t *);
    SpanFn Span = (SpanFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcsspn");

    ok(Span != NULL, "wcsspn export is missing\n");
    if (!Span)
        return;

    ok_size_t(Span(Text, L"a"), 2);
    ok_size_t(Span(Text, L"\x0161" L"aba"), 4);
    ok_size_t(Span(Text, L"\x0161" L"a"), 3);
    ok_size_t(Span(Text, L"b"), 0);
    ok_size_t(Span(Text, L""), 0);
    ok_size_t(Span(L"", L"a"), 0);
    ok_size_t(Span(Text + 2, L"a"), 0);
}
