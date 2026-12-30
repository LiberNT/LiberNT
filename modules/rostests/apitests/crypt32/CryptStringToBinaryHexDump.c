/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CryptStringToBinary hex dump formats, expectations measured on Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wincrypt.h>

typedef struct
{
    DWORD Fmt;
    BOOL Ok;
    DWORD Error;
    DWORD Length;
    DWORD Flags;
    BOOL SizeOk;
    DWORD SizeLength;
    DWORD Sum;
} HEX_DUMP_RESULT;

typedef struct
{
    PCSTR Label;
    PCSTR Text;
    HEX_DUMP_RESULT Results[6];
} HEX_DUMP_CASE;

typedef struct
{
    PCSTR Label;
    DWORD EncodeFmt;
    HEX_DUMP_RESULT Results[6];
} HEX_DUMP_ENCODED_CASE;

static const HEX_DUMP_CASE HexDumpCases[] =
{
    {"enc4",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\r\n73 7a 81 88 8f 96 9d a4  ab b2 b9 c0 c7 ce d"
        "5 dc\r\ne3 ea f1 f8 ff 06 0d 14\r\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc4-lf",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\n73 7a 81 88 8f 96 9d a4  ab b2 b9 c0 c7 ce d5 "
        "dc\ne3 ea f1 f8 ff 06 0d 14\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc4-notrail",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\r\n73 7a 81 88 8f 96 9d a4  ab b2 b9 c0 c7 ce d"
        "5 dc\r\ne3 ea f1 f8 ff 06 0d 14",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc4-upper",
        "48 65 6C 6C 6F 2C 20 68  65 78 20 64 75 6D 70 21\r\n73 7A 81 88 8F 96 9D A4  AB B2 B9 C0 C7 CE D"
        "5 DC\r\nE3 EA F1 F8 FF 06 0D 14\r\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc5",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\r\n73 7a 81 88 8f 96 9d a4  "
        "ab b2 b9 c0 c7 ce d5 dc   sz..............\r\ne3 ea f1 f8 ff 06 0d 14                           "
        " ........\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc5-lf",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\n73 7a 81 88 8f 96 9d a4  ab"
        " b2 b9 c0 c7 ce d5 dc   sz..............\ne3 ea f1 f8 ff 06 0d 14                            ..."
        ".....\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc5-notrail",
        "48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\r\n73 7a 81 88 8f 96 9d a4  "
        "ab b2 b9 c0 c7 ce d5 dc   sz..............\r\ne3 ea f1 f8 ff 06 0d 14                           "
        " ........",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc5-upper",
        "48 65 6C 6C 6F 2C 20 68  65 78 20 64 75 6D 70 21   HEllo, hEx Dump!\r\n73 7A 81 88 8F 96 9D A4  "
        "AB B2 B9 C0 C7 CE D5 DC   sz..............\r\nE3 EA F1 F8 FF 06 0D 14                           "
        " ........\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {8, 1, 0, 40, 5, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc10",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\r\n0010\t73 7a 81 88 8f 96 9d a4  ab b2 b"
        "9 c0 c7 ce d5 dc\r\n0020\te3 ea f1 f8 ff 06 0d 14\r\n",
        {{4, 1, 0, 46, 4, 1, 46, 0x48543786ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {10, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 1, 0, 46, 12, 1, 46, 0x48543786ul}}},
    {"enc10-lf",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\n0010\t73 7a 81 88 8f 96 9d a4  ab b2 b9 "
        "c0 c7 ce d5 dc\n0020\te3 ea f1 f8 ff 06 0d 14\n",
        {{4, 1, 0, 46, 4, 1, 46, 0x48543786ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {10, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 1, 0, 46, 12, 1, 46, 0x48543786ul}}},
    {"enc10-notrail",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21\r\n0010\t73 7a 81 88 8f 96 9d a4  ab b2 b"
        "9 c0 c7 ce d5 dc\r\n0020\te3 ea f1 f8 ff 06 0d 14",
        {{4, 1, 0, 46, 4, 1, 46, 0x48543786ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {10, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 1, 0, 46, 12, 1, 46, 0x48543786ul}}},
    {"enc10-upper",
        "0000\t48 65 6C 6C 6F 2C 20 68  65 78 20 64 75 6D 70 21\r\n0010\t73 7A 81 88 8F 96 9D A4  AB B2 B"
        "9 C0 C7 CE D5 DC\r\n0020\tE3 EA F1 F8 FF 06 0D 14\r\n",
        {{4, 1, 0, 46, 4, 1, 46, 0x48543786ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {10, 1, 0, 40, 10, 1, 40, 0x15964a56ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 1, 0, 46, 12, 1, 46, 0x48543786ul}}},
    {"enc11",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\r\n0010\t73 7a 81 88 8"
        "f 96 9d a4  ab b2 b9 c0 c7 ce d5 dc   sz..............\r\n0020\te3 ea f1 f8 ff 06 0d 14         "
        "                   ........\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc11-lf",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\n0010\t73 7a 81 88 8f "
        "96 9d a4  ab b2 b9 c0 c7 ce d5 dc   sz..............\n0020\te3 ea f1 f8 ff 06 0d 14             "
        "               ........\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc11-notrail",
        "0000\t48 65 6c 6c 6f 2c 20 68  65 78 20 64 75 6d 70 21   Hello, hex dump!\r\n0010\t73 7a 81 88 8"
        "f 96 9d a4  ab b2 b9 c0 c7 ce d5 dc   sz..............\r\n0020\te3 ea f1 f8 ff 06 0d 14         "
        "                   ........",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc11-upper",
        "0000\t48 65 6C 6C 6F 2C 20 68  65 78 20 64 75 6D 70 21   HEllo, hEx Dump!\r\n0010\t73 7A 81 88 8"
        "F 96 9D A4  AB B2 B9 C0 C7 CE D5 DC   sz..............\r\n0020\tE3 EA F1 F8 FF 06 0D 14         "
        "                   ........\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 40, 11, 1, 40, 0x15964a56ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"enc12",
        "48656c6c6f2c206865782064756d7021737a81888f969da4abb2b9c0c7ced5dce3eaf1f8ff060d14\r\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc12-lf",
        "48656c6c6f2c206865782064756d7021737a81888f969da4abb2b9c0c7ced5dce3eaf1f8ff060d14\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc12-notrail",
        "48656c6c6f2c206865782064756d7021737a81888f969da4abb2b9c0c7ced5dce3eaf1f8ff060d14",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"enc12-upper",
        "48656C6C6F2C206865782064756D7021737A81888F969DA4ABB2B9C0C7CED5DCE3EAF1F8FF060D14\r\n",
        {{4, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 40, 4, 1, 40, 0x15964a56ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 40, 12, 1, 40, 0x15964a56ul}}},
    {"ascii-noascii",
        "48 65 6c 6c 6f\r\n",
        {{4, 1, 0, 5, 4, 1, 5, 0x042628b2ul}, {5, 1, 0, 5, 5, 1, 5, 0x042628b2ul}, {8, 1, 0, 5, 4, 1, 5, 0x042628b2ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 5, 12, 1, 5, 0x042628b2ul}}},
    {"ascii-short",
        "48 65 6c 6c 6f                                     Hello\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 5, 5, 1, 5, 0x042628b2ul}, {8, 1, 0, 5, 5, 1, 5, 0x042628b2ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"addr-plain",
        "0000  48 65 6c 6c 6f\r\n",
        {{4, 1, 0, 7, 4, 1, 7, 0x042628b2ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {10, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {11, 1, 0, 5, 11, 1, 5, 0x042628b2ul}, {12, 1, 0, 7, 12, 1, 7, 0x042628b2ul}}},
    {"addr-8digit",
        "00000000  48 65 6c 6c 6f\r\n",
        {{4, 1, 0, 9, 4, 1, 9, 0x042628b2ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {10, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {11, 1, 0, 5, 11, 1, 5, 0x042628b2ul}, {12, 1, 0, 9, 12, 1, 9, 0x042628b2ul}}},
    {"addr-onespace",
        "0000 48 65 6c 6c 6f\r\n",
        {{4, 1, 0, 7, 4, 1, 7, 0x042628b2ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {10, 1, 0, 5, 10, 1, 5, 0x042628b2ul}, {11, 1, 0, 5, 11, 1, 5, 0x042628b2ul}, {12, 1, 0, 7, 12, 1, 7, 0x042628b2ul}}},
    {"addrascii-plain",
        "0000  48 65 6c 6c 6f                                     Hello\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 5, 11, 1, 5, 0x042628b2ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 5, 11, 1, 5, 0x042628b2ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"raw-spaced",
        "48 65 6c\r\n6c 6f\r\n",
        {{4, 1, 0, 5, 4, 1, 5, 0x042628b2ul}, {5, 1, 0, 5, 5, 1, 5, 0x042628b2ul}, {8, 1, 0, 5, 4, 1, 5, 0x042628b2ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 5, 12, 1, 5, 0x042628b2ul}}},
    {"raw-dash",
        "48-65-6c",
        {{4, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {5, 1, 0, 3, 5, 1, 3, 0x00011aeful}, {8, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 3, 12, 1, 3, 0x00011aeful}}},
    {"tab",
        "48\t65\t6c",
        {{4, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {5, 1, 0, 3, 5, 1, 3, 0x00011aeful}, {8, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 3, 12, 1, 3, 0x00011aeful}}},
    {"ascol51-hexlike",
        "48 65                                              ab cd\r\n",
        {{4, 1, 0, 4, 4, 1, 4, 0x00224b5ful}, {5, 1, 0, 4, 5, 1, 4, 0x00224b5ful}, {8, 1, 0, 4, 4, 1, 4, 0x00224b5ful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 4, 12, 1, 4, 0x00224b5ful}}},
    {"ascol-near",
        "48 65   ab cd\r\n",
        {{4, 1, 0, 4, 4, 1, 4, 0x00224b5ful}, {5, 1, 0, 4, 5, 1, 4, 0x00224b5ful}, {8, 1, 0, 4, 4, 1, 4, 0x00224b5ful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 4, 12, 1, 4, 0x00224b5ful}}},
    {"badtoken-mid",
        "48 65 zz 6c\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 0, 13, 0, 0, 0, 0, 0x0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"badline-mid",
        "48 65\r\nzz\r\n6c\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 0, 13, 0, 0, 0, 0, 0x0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"joined-ascii",
        "4865 6c\r\n",
        {{4, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 1, 10, 1, 1, 0x0000006cul}, {10, 1, 0, 1, 10, 1, 1, 0x0000006cul}, {11, 1, 0, 1, 11, 1, 1, 0x0000006cul}, {12, 1, 0, 3, 12, 1, 3, 0x00011aeful}}},
    {"single-digit",
        "48 6 6c\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 0, 13, 0, 0, 0, 0, 0x0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"addr2",
        "00 48 65\r\n",
        {{4, 1, 0, 3, 4, 1, 3, 0x0000091dul}, {5, 1, 0, 3, 5, 1, 3, 0x0000091dul}, {8, 1, 0, 3, 4, 1, 3, 0x0000091dul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 3, 12, 1, 3, 0x0000091dul}}},
    {"addr3",
        "000 48 65\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 0, 13, 0, 0, 0, 0, 0x0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"addr6",
        "000000 48 65\r\n",
        {{4, 1, 0, 5, 4, 1, 5, 0x0000091dul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 2, 10, 1, 2, 0x0000091dul}, {10, 1, 0, 2, 10, 1, 2, 0x0000091dul}, {11, 1, 0, 2, 11, 1, 2, 0x0000091dul}, {12, 1, 0, 5, 12, 1, 5, 0x0000091dul}}},
    {"addr-value",
        "0010  48 65\r\n",
        {{4, 1, 0, 4, 4, 1, 4, 0x0000452dul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 2, 10, 1, 2, 0x0000091dul}, {10, 1, 0, 2, 10, 1, 2, 0x0000091dul}, {11, 1, 0, 2, 11, 1, 2, 0x0000091dul}, {12, 1, 0, 4, 12, 1, 4, 0x0000452dul}}},
    {"addr-gap",
        "0000  48 65\r\n0100  6c\r\n",
        {{4, 1, 0, 7, 4, 1, 7, 0x042489f0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 7, 4, 1, 7, 0x042489f0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 7, 12, 1, 7, 0x042489f0ul}}},
    {"addr-missing-line2",
        "0000  48 65\r\n6c 6f\r\n",
        {{4, 1, 0, 6, 4, 1, 6, 0x00224360ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 4, 10, 1, 4, 0x00224360ul}, {10, 1, 0, 4, 10, 1, 4, 0x00224360ul}, {11, 1, 0, 4, 11, 1, 4, 0x00224360ul}, {12, 1, 0, 6, 12, 1, 6, 0x00224360ul}}},
    {"addr-onlyaddr",
        "0000\r\n",
        {{4, 1, 0, 2, 4, 1, 2, 0x00000000ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 2, 4, 1, 2, 0x00000000ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 2, 12, 1, 2, 0x00000000ul}}},
    {"addr-ascii-hexlike",
        "0000  48 65                                        ab cd\r\n",
        {{4, 1, 0, 6, 4, 1, 6, 0x00224b5ful}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 4, 10, 1, 4, 0x00224b5ful}, {10, 1, 0, 4, 10, 1, 4, 0x00224b5ful}, {11, 1, 0, 4, 11, 1, 4, 0x00224b5ful}, {12, 1, 0, 6, 12, 1, 6, 0x00224b5ful}}},
    {"addr-ascii-near",
        "0000  48 65   ab\r\n",
        {{4, 1, 0, 5, 4, 1, 5, 0x00011b2eul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 3, 10, 1, 3, 0x00011b2eul}, {10, 1, 0, 3, 10, 1, 3, 0x00011b2eul}, {11, 1, 0, 3, 11, 1, 3, 0x00011b2eul}, {12, 1, 0, 5, 12, 1, 5, 0x00011b2eul}}},
    {"lead-blank",
        "\r\n\r\n48 65\r\n",
        {{4, 1, 0, 2, 4, 1, 2, 0x0000091dul}, {5, 1, 0, 2, 5, 1, 2, 0x0000091dul}, {8, 1, 0, 2, 4, 1, 2, 0x0000091dul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 2, 12, 1, 2, 0x0000091dul}}},
    {"empty",
        "",
        {{4, 1, 0, 0, 4, 1, 0, 0x00000000ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 0, 4, 1, 0, 0x00000000ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 0, 12, 1, 0, 0x00000000ul}}},
    {"spaces-only",
        "   \r\n",
        {{4, 1, 0, 0, 4, 1, 0, 0x00000000ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 0, 4, 1, 0, 0x00000000ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 0, 12, 1, 0, 0x00000000ul}}},
    {"raw-odd",
        "48656",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 0, 13, 0, 0, 0, 0, 0x0ul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"raw-commas",
        "48,65,6c",
        {{4, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {5, 1, 0, 3, 5, 1, 3, 0x00011aeful}, {8, 1, 0, 3, 4, 1, 3, 0x00011aeful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 1, 0, 3, 12, 1, 3, 0x00011aeful}}},
    {"ascii-commas",
        "48,65,6c   Hel\r\n",
        {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 1, 0, 3, 5, 1, 3, 0x00011aeful}, {8, 1, 0, 3, 5, 1, 3, 0x00011aeful}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 0, 13, 0, 0, 0, 0, 0x0ul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
};

static const HEX_DUMP_ENCODED_CASE HexDumpEncodedCases[] =
{
    {"addrascii-512", 11, {{4, 0, 13, 0, 0, 0, 0, 0x0ul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 512, 11, 1, 512, 0xef361c4aul}, {10, 0, 13, 0, 0, 0, 0, 0x0ul}, {11, 1, 0, 512, 11, 1, 512, 0xef361c4aul}, {12, 0, 13, 0, 0, 0, 0, 0x0ul}}},
    {"addr-512", 10, {{4, 1, 0, 576, 4, 1, 576, 0xf46995baul}, {5, 0, 13, 0, 0, 0, 0, 0x0ul}, {8, 1, 0, 512, 10, 1, 512, 0xef361c4aul}, {10, 1, 0, 512, 10, 1, 512, 0xef361c4aul}, {11, 1, 0, 512, 11, 1, 512, 0xef361c4aul}, {12, 1, 0, 576, 12, 1, 576, 0xf46995baul}}},
};

static DWORD HexDumpSum(const BYTE *Data, DWORD Length)
{
    DWORD Sum = 0;

    for (DWORD i = 0; i < Length; i++)
        Sum = Sum * 31 + Data[i];
    return Sum;
}

static void HexDumpCheck(PCSTR Label, PCSTR Text, const HEX_DUMP_RESULT *Expect)
{
    static BYTE Buffer[1024];
    DWORD Length = sizeof(Buffer), Skip = 99, Flags = 99, SizeLength = 0, Error;
    BOOL Ok, SizeOk;

    SetLastError(0xdeadbeef);
    Ok = CryptStringToBinaryA(Text, (DWORD)strlen(Text), Expect->Fmt, Buffer, &Length, &Skip, &Flags);
    Error = Ok ? 0 : GetLastError();
    ok(Ok == Expect->Ok, "%s fmt %lu: returned %d, error %lu\n", Label, Expect->Fmt, Ok, Error);
    if (!Ok)
    {
        ok(Error == Expect->Error, "%s fmt %lu: error %lu, expected %lu\n", Label, Expect->Fmt, Error, Expect->Error);
    }
    else
    {
        ok(Length == Expect->Length, "%s fmt %lu: length %lu, expected %lu\n", Label, Expect->Fmt, Length, Expect->Length);
        ok(Flags == Expect->Flags, "%s fmt %lu: flags %lu, expected %lu\n", Label, Expect->Fmt, Flags, Expect->Flags);
        ok(Skip == 0, "%s fmt %lu: skip %lu\n", Label, Expect->Fmt, Skip);
        ok(HexDumpSum(Buffer, Length) == Expect->Sum, "%s fmt %lu: data sum %08lx, expected %08lx\n",
           Label, Expect->Fmt, HexDumpSum(Buffer, Length), Expect->Sum);
    }
    SetLastError(0xdeadbeef);
    SizeOk = CryptStringToBinaryA(Text, (DWORD)strlen(Text), Expect->Fmt, NULL, &SizeLength, NULL, NULL);
    ok(SizeOk == Expect->SizeOk, "%s fmt %lu: size query returned %d\n", Label, Expect->Fmt, SizeOk);
    if (SizeOk)
        ok(SizeLength == Expect->SizeLength, "%s fmt %lu: size query length %lu, expected %lu\n",
           Label, Expect->Fmt, SizeLength, Expect->SizeLength);
}

START_TEST(CryptStringToBinaryHexDump)
{
    static char Encoded[8192];
    BYTE Data[512];

    for (SIZE_T c = 0; c < _countof(HexDumpCases); c++)
    {
        for (SIZE_T r = 0; r < _countof(HexDumpCases[c].Results); r++)
            HexDumpCheck(HexDumpCases[c].Label, HexDumpCases[c].Text, &HexDumpCases[c].Results[r]);
    }

    for (int i = 0; i < 512; i++)
        Data[i] = (BYTE)(i * 7 + 3);
    memcpy(Data, "Hello, hex dump!", 16);
    for (SIZE_T c = 0; c < _countof(HexDumpEncodedCases); c++)
    {
        DWORD Size = sizeof(Encoded);

        ok(CryptBinaryToStringA(Data, sizeof(Data), HexDumpEncodedCases[c].EncodeFmt, Encoded, &Size),
           "%s: CryptBinaryToStringA failed: %lu\n", HexDumpEncodedCases[c].Label, GetLastError());
        for (SIZE_T r = 0; r < _countof(HexDumpEncodedCases[c].Results); r++)
            HexDumpCheck(HexDumpEncodedCases[c].Label, Encoded, &HexDumpEncodedCases[c].Results[r]);
    }
}
