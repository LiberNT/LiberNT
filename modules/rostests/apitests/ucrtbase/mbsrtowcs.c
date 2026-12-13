/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover resuming multibyte conversion with mbsrtowcs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

START_TEST(mbsrtowcs)
{
    static const char input[] = "ABC";
    const char *cursor = input;
    mbstate_t state = {0};
    wchar_t output[] = {L'#', L'#', L'#', L'#', L'#'};

    size_t count = mbsrtowcs(NULL, &cursor, 0, &state);
    ok(count == 3, "Length query returned %Iu\n", count);
    ok(cursor == input, "Length query advanced the source\n");

    cursor = input;
    state = (mbstate_t){0};
    count = mbsrtowcs(output, &cursor, 0, &state);
    ok(count == 0, "Zero capacity returned %Iu\n", count);
    ok(cursor == input, "Zero capacity advanced the source\n");
    ok(!memcmp(output, L"#####", sizeof(output)), "Zero capacity changed the destination\n");

    cursor = input;
    state = (mbstate_t){0};
    memcpy(output, L"#####", sizeof(output));
    count = mbsrtowcs(output, &cursor, 2, &state);
    ok(count == 2, "Partial conversion returned %Iu\n", count);
    ok(cursor == input + 2, "Partial conversion has an unexpected source position\n");
    ok(!memcmp(output, L"AB###", sizeof(output)), "Partial conversion changed the wrong elements\n");

    if (cursor != input + 2)
        return;

    count = mbsrtowcs(output + 2, &cursor, 2, &state);
    ok(count == 1, "Resumed conversion returned %Iu\n", count);
    ok(cursor == NULL, "Completed conversion still has a source pointer\n");
    ok(!memcmp(output, L"ABC\0#", sizeof(output)), "Completed conversion has unexpected elements\n");
}
