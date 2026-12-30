/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check restartable UTF-8 to UTF-32 conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <uchar.h>

START_TEST(mbrtoc32split)
{
    const char Input[] = "\xf0\x9f\x99\x82" "X";
    mbstate_t State = {0};
    char32_t Output = 0;
    size_t Count;

    Count = mbrtoc32(&Output, Input, 3, &State);
    ok(Count == (size_t)-2, "Incomplete UTF-8 returned %Iu\n", Count);
    Count = mbrtoc32(&Output, Input + 3, 1, &State);
    ok(Count == 1, "Continuation returned %Iu\n", Count);
    ok(Output == 0x1f642, "Expected one UTF-32 scalar, got %#lx\n", (unsigned long)Output);
    Count = mbrtoc32(&Output, Input + 4, 1, &State);
    ok(Count == 1 && Output == L'X', "Following ASCII returned %Iu and %#lx\n", Count, (unsigned long)Output);
    Count = mbrtoc32(&Output, Input + 5, 1, &State);
    ok(Count == 0 && Output == 0, "NUL returned %Iu and %#lx\n", Count, (unsigned long)Output);
}
