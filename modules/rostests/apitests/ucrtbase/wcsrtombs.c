/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover resuming wide string conversion with wcsrtombs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsrtombs)
{
    static const wchar_t input[] = L"XYZ";
    const wchar_t *cursor = input;
    mbstate_t state = {0};
    char output[] = {'#', '#', '#', '#', '#'};

    size_t count = wcsrtombs(NULL, &cursor, 0, &state);
    ok(count == 3, "Length query returned %Iu\n", count);
    ok(cursor == input, "Length query advanced the source\n");

    cursor = input;
    state = (mbstate_t){0};
    count = wcsrtombs(output, &cursor, 0, &state);
    ok(count == 0, "Zero capacity returned %Iu\n", count);
    ok(cursor == input, "Zero capacity advanced the source\n");
    ok(!memcmp(output, "#####", sizeof(output)), "Zero capacity changed the destination\n");

    cursor = input;
    state = (mbstate_t){0};
    memcpy(output, "#####", sizeof(output));
    count = wcsrtombs(output, &cursor, 2, &state);
    ok(count == 2, "Partial conversion returned %Iu\n", count);
    ok(cursor == input + 2, "Partial conversion has an unexpected source position\n");
    ok(!memcmp(output, "XY###", sizeof(output)), "Partial conversion changed the wrong bytes\n");

    if (cursor != input + 2)
        return;

    count = wcsrtombs(output + 2, &cursor, 2, &state);
    ok(count == 1, "Resumed conversion returned %Iu\n", count);
    ok(cursor == NULL, "Completed conversion still has a source pointer\n");
    ok(!memcmp(output, "XYZ\0#", sizeof(output)), "Completed conversion has unexpected bytes\n");
}
