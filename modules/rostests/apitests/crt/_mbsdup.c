/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsdup
 */

#include <apitest.h>
#include <mbstring.h>

static int TestCase;

static void
CheckCopy(const unsigned char *Input, size_t InputLen)
{
    unsigned char *Copy;
    Copy = _mbsdup(Input);
    ok(Copy != NULL, "copy %lu returned NULL\n", (unsigned long)InputLen);
    if (!Copy)
        return;

    ok(Copy != Input, "copy %lu reused the input pointer\n", (unsigned long)InputLen);
    ok(memcmp(Copy, Input, InputLen + 1) == 0,
       "copy %lu bytes differ: copy %02x %02x %02x %02x input %02x %02x %02x %02x\n",
       (unsigned long)InputLen,
       Copy[0], Copy[1], Copy[2], Copy[3],
       Input[0], Input[1], Input[2], Input[3]);
    ok(strlen((const char *)Copy) == InputLen,
       "copy %lu length is %lu, expected %lu\n",
       (unsigned long)InputLen, (unsigned long)strlen((const char *)Copy), (unsigned long)InputLen);
    free(Copy);
    trace("copy case %d done\n", ++TestCase);
}

START_TEST(_mbsdup)
{
    static const unsigned char Ascii[] = "Alpha beta 123";
    static const unsigned char Empty[] = "";
    static const unsigned char Cp932[] = { 'a', 0x82, 0xa0, 0x83, 0x41, 0xa1, 'z', 0 };
    static const unsigned char Invalid[] = { 'x', 0x81, 'A', 0xfd, 0xff, 0 };
    unsigned char *NullCopy;

    CheckCopy(Ascii, sizeof(Ascii) - 1);
    CheckCopy(Empty, 0);
    CheckCopy(Cp932, sizeof(Cp932) - 1);
    CheckCopy(Invalid, sizeof(Invalid) - 1);

    NullCopy = _mbsdup(NULL);
    ok(NullCopy == NULL, "_mbsdup(NULL) returned %p\n", NullCopy);
}
