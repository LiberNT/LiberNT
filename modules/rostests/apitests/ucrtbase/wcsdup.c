/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover independent wide string duplication with _wcsdup
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void check_duplicate(const wchar_t *source)
{
    const size_t length = wcslen(source);
    wchar_t *copy = _wcsdup(source);

    ok(copy != NULL, "Could not duplicate the input\n");
    if (!copy)
        return;
    ok(copy != source, "Expected a separate allocation\n");
    if (copy == source)
        return;

    ok(!memcmp(copy, source, (length + 1) * sizeof(*copy)), "Unexpected copy or terminator\n");
    free(copy);
}

START_TEST(wcsdup)
{
    check_duplicate(L"");
    check_duplicate(L"a\x03a9\x4e2d");
}
