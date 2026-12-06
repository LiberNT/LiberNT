/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check restartable UTF-8 to UTF-16 conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <uchar.h>

START_TEST(mbrtoc16)
{
    const char Encoded[] = "\xf0\x9f\x99\x82";
    const char Next[] = "X";
    mbstate_t State = {0};
    char16_t Output = 0;
    size_t Count;

    Count = mbrtoc16(&Output, Encoded, 2, &State);
    ok(Count == (size_t)-2, "Incomplete UTF-8 returned %Iu\n", Count);

    Count = mbrtoc16(&Output, Encoded + 2, 2, &State);
    ok(Count == 2, "Continuation returned %Iu\n", Count);
    ok(Output == 0xd83d, "First UTF-16 unit was %#x\n", (unsigned int)Output);

    Count = mbrtoc16(&Output, Next, 1, &State);
    ok(Count == (size_t)-3, "Pending UTF-16 unit returned %Iu\n", Count);
    ok(Output == 0xde42, "Second UTF-16 unit was %#x\n", (unsigned int)Output);

    Count = mbrtoc16(&Output, Next, 1, &State);
    ok(Count == 1 && Output == L'X', "Following ASCII returned %Iu and %#x\n", Count, (unsigned int)Output);

    Count = mbrtoc16(&Output, Next + 1, 1, &State);
    ok(Count == 0 && Output == 0, "NUL returned %Iu and %#x\n", Count, (unsigned int)Output);
}
