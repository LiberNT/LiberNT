/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CryptStringToBinary CRYPT_STRING_HEX separators between byte pairs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winnls.h>
#include <wincrypt.h>

typedef struct
{
    PCSTR String;
    BOOL Expected;
    DWORD Length;
    BYTE Bytes[6];
} HEX_CASE;

static const HEX_CASE HexCases[] =
{
    { "61621A630D0A\r\n", TRUE, 6, {0x61, 0x62, 0x1a, 0x63, 0x0d, 0x0a} },
    { "00 01 02 ff\r\n", TRUE, 4, {0x00, 0x01, 0x02, 0xff} },
    { "000102FF", TRUE, 4, {0x00, 0x01, 0x02, 0xff} },
    { "00 01 02 FF\r\n", TRUE, 4, {0x00, 0x01, 0x02, 0xff} },
    { "0001 02ff\r\n", TRUE, 4, {0x00, 0x01, 0x02, 0xff} },
    { "00\t01\r\n02\nff", TRUE, 4, {0x00, 0x01, 0x02, 0xff} },
    { "aa,BB-ff,-,", TRUE, 3, {0xaa, 0xbb, 0xff} },
    { "0000  00 01 02 ff                                       ....\r\n", FALSE, 0, {0} },
    { "00 01 02 ff                                       ....\r\n", FALSE, 0, {0} },
    { "0 001", FALSE, 0, {0} },
    { "1-2", FALSE, 0, {0} },
};

static void TestHexCase(const HEX_CASE *Case, BOOL Wide)
{
    WCHAR WideString[96];
    BYTE Buffer[32];
    DWORD Size = sizeof(Buffer), Skip = 0xdeadbeef, Flags = 0xdeadbeef;
    BOOL Result;

    SetLastError(0xdeadbeef);
    if (Wide)
    {
        MultiByteToWideChar(CP_ACP, 0, Case->String, -1, WideString, _countof(WideString));
        Result = CryptStringToBinaryW(WideString, (DWORD)wcslen(WideString), CRYPT_STRING_HEX, Buffer, &Size, &Skip, &Flags);
    }
    else
    {
        Result = CryptStringToBinaryA(Case->String, (DWORD)strlen(Case->String), CRYPT_STRING_HEX, Buffer, &Size, &Skip, &Flags);
    }
    ok(Result == Case->Expected, "%c '%s' returned %d, error %lu\n", Wide ? 'W' : 'A', Case->String, Result, GetLastError());
    if (!Result)
    {
        ok(GetLastError() == ERROR_INVALID_DATA, "%c '%s' error %lu\n", Wide ? 'W' : 'A', Case->String, GetLastError());
        return;
    }
    ok(Size == Case->Length && !memcmp(Buffer, Case->Bytes, Case->Length), "%c '%s' decoded %lu bytes\n",
       Wide ? 'W' : 'A', Case->String, Size);
    ok(Skip == 0, "%c '%s' skipped %lu\n", Wide ? 'W' : 'A', Case->String, Skip);
    ok(Flags == CRYPT_STRING_HEX, "%c '%s' flags %lu\n", Wide ? 'W' : 'A', Case->String, Flags);
}

START_TEST(CryptStringToBinaryHex)
{
    for (SIZE_T i = 0; i < _countof(HexCases); i++)
    {
        TestHexCase(&HexCases[i], FALSE);
        TestHexCase(&HexCases[i], TRUE);
    }
}
