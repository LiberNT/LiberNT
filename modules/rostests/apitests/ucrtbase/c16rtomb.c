/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check restartable UTF-16 to UTF-8 conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <uchar.h>

START_TEST(c16rtomb)
{
    const unsigned char Encoded[] = {0xf0, 0x9f, 0x99, 0x82};
    unsigned char Output[8] = {0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55};
    mbstate_t State = {0};
    size_t Count;

    Count = c16rtomb((char *)Output, 0xd83d, &State);
    ok(Count == 0, "First UTF-16 unit returned %Iu\n", Count);
    ok(Output[0] == 0x55, "First UTF-16 unit changed output to %#x\n", (unsigned int)Output[0]);

    Count = c16rtomb((char *)Output, 0xde42, &State);
    ok(Count == sizeof(Encoded), "Second UTF-16 unit returned %Iu\n", Count);
    ok(memcmp(Output, Encoded, sizeof(Encoded)) == 0, "Unexpected UTF-8 bytes\n");
    ok(Output[sizeof(Encoded)] == 0x55, "Conversion overwrote the next byte\n");

    Count = c16rtomb((char *)Output, L'X', &State);
    ok(Count == 1 && Output[0] == 'X', "Following ASCII returned %Iu and %#x\n", Count, (unsigned int)Output[0]);

    Count = c16rtomb((char *)Output, 0, &State);
    ok(Count == 1 && Output[0] == 0, "NUL returned %Iu and %#x\n", Count, (unsigned int)Output[0]);
}
