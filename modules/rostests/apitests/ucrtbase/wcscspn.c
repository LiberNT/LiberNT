/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcscspn and wide-character rejection
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcscspn)
{
    static const wchar_t Text[] = { L'a', 0x0161, L'c', L'b', 0, L'z', 0 };
    typedef size_t (__cdecl *SpanFn)(const wchar_t *, const wchar_t *);
    SpanFn Span = (SpanFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcscspn");

    ok(Span != NULL, "wcscspn export is missing\n");
    if (!Span)
        return;

    ok_size_t(Span(Text, L"a"), 0);
    ok_size_t(Span(Text, L"\x0161"), 1);
    ok_size_t(Span(Text, L"bc"), 2);
    ok_size_t(Span(Text + 1, L"a"), 3);
    ok_size_t(Span(Text, L"z"), 4);
    ok_size_t(Span(Text, L""), 4);
    ok_size_t(Span(L"", L"a"), 0);
}
