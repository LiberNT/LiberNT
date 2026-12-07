/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover in-place wide string reversal
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

static void check_reverse(const wchar_t *input, const wchar_t *expected)
{
    wchar_t buffer[16];
    const size_t length = wcslen(input);

    for (size_t i = 0; i < _countof(buffer); ++i)
        buffer[i] = L'#';
    memcpy(buffer + 1, input, (length + 1) * sizeof(*buffer));

    wchar_t *result = _wcsrev(buffer + 1);
    ok(result == buffer + 1, "Expected the original buffer, got %p\n", result);
    ok(!memcmp(buffer + 1, expected, (length + 1) * sizeof(*buffer)), "Unexpected reversed text or terminator\n");
    ok(buffer[0] == L'#', "The character before the input changed\n");
    ok(buffer[length + 2] == L'#', "The character after the terminator changed\n");
}

START_TEST(wcsrev)
{
    check_reverse(L"", L"");
    check_reverse(L"x", L"x");
    check_reverse(L"abcd", L"dcba");
    check_reverse(L"a\x03a9\x4e2d", L"\x4e2d\x03a9" L"a");
}
