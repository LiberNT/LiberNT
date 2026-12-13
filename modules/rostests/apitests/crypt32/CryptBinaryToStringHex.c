/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CryptBinaryToString hex formats, expectations measured on Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wincrypt.h>

typedef struct
{
    DWORD Fmt;
    DWORD Flags;
    DWORD Length;
    BOOL QueryOk;
    DWORD QueryError;
    DWORD QueryLength;
    BOOL QueryWideOk;
    DWORD QueryWideLength;
    DWORD SmallError;
    PCSTR Text;
} HEX_ENCODE_CASE;

static const HEX_ENCODE_CASE HexEncodeCases[] =
{
    {4, 0x00000000ul, 18, 1, 0, 58, 1, 58, 234, "20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68\r\n69 6a\r\n"},
    {4, 0x00000000ul, 1, 1, 0, 5, 1, 5, 234, "20\r\n"},
    {4, 0x00000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {4, 0x80000000ul, 18, 1, 0, 56, 1, 56, 234, "20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68\n69 6a\n"},
    {4, 0x80000000ul, 1, 1, 0, 4, 1, 4, 234, "20\n"},
    {4, 0x80000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {4, 0x40000000ul, 18, 1, 0, 54, 1, 54, 234, "20 41 7e 7f 80 00 5c 22 61 62 63 64 65 66 67 68 69 6a"},
    {4, 0x40000000ul, 1, 1, 0, 3, 1, 3, 234, "20"},
    {4, 0x40000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {5, 0x00000000ul, 18, 1, 0, 125, 1, 125, 234, "20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh\r\n69 6a                                              ij\r\n"},
    {5, 0x00000000ul, 1, 1, 0, 55, 1, 55, 234, "20                                                  \r\n"},
    {5, 0x00000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {5, 0x80000000ul, 18, 1, 0, 123, 1, 123, 234, "20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh\n69 6a                                              ij\n"},
    {5, 0x80000000ul, 1, 1, 0, 54, 1, 54, 234, "20                                                  \n"},
    {5, 0x80000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {5, 0x40000000ul, 18, 1, 0, 121, 1, 121, 234, "20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh69 6a                                              ij"},
    {5, 0x40000000ul, 1, 1, 0, 53, 1, 53, 234, "20                                                  "},
    {5, 0x40000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {10, 0x00000000ul, 18, 1, 0, 68, 1, 68, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68\r\n0010\t69 6a\r\n"},
    {10, 0x00000000ul, 1, 1, 0, 10, 1, 10, 234, "0000\t20\r\n"},
    {10, 0x00000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {10, 0x80000000ul, 18, 1, 0, 66, 1, 66, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68\n0010\t69 6a\n"},
    {10, 0x80000000ul, 1, 1, 0, 9, 1, 9, 234, "0000\t20\n"},
    {10, 0x80000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {10, 0x40000000ul, 18, 1, 0, 64, 1, 64, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 680010\t69 6a"},
    {10, 0x40000000ul, 1, 1, 0, 8, 1, 8, 234, "0000\t20"},
    {10, 0x40000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {11, 0x00000000ul, 18, 1, 0, 135, 1, 135, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh\r\n0010\t69 6a                                              ij\r\n"},
    {11, 0x00000000ul, 1, 1, 0, 60, 1, 60, 234, "0000\t20                                                  \r\n"},
    {11, 0x00000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {11, 0x80000000ul, 18, 1, 0, 133, 1, 133, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh\n0010\t69 6a                                              ij\n"},
    {11, 0x80000000ul, 1, 1, 0, 59, 1, 59, 234, "0000\t20                                                  \n"},
    {11, 0x80000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {11, 0x40000000ul, 18, 1, 0, 131, 1, 131, 234, "0000\t20 41 7e 7f 80 00 5c 22  61 62 63 64 65 66 67 68    A~...\\\"abcdefgh0010\t69 6a                                              ij"},
    {11, 0x40000000ul, 1, 1, 0, 58, 1, 58, 234, "0000\t20                                                  "},
    {11, 0x40000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {12, 0x00000000ul, 18, 1, 0, 39, 1, 39, 234, "20417e7f80005c226162636465666768696a\r\n"},
    {12, 0x00000000ul, 1, 1, 0, 5, 1, 5, 234, "20\r\n"},
    {12, 0x00000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {12, 0x80000000ul, 18, 1, 0, 38, 1, 38, 234, "20417e7f80005c226162636465666768696a\n"},
    {12, 0x80000000ul, 1, 1, 0, 4, 1, 4, 234, "20\n"},
    {12, 0x80000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
    {12, 0x40000000ul, 18, 1, 0, 37, 1, 37, 234, "20417e7f80005c226162636465666768696a"},
    {12, 0x40000000ul, 1, 1, 0, 3, 1, 3, 234, "20"},
    {12, 0x40000000ul, 0, 0, 87, 0, 0, 0, 87, ""},
};

START_TEST(CryptBinaryToStringHex)
{
    static const BYTE Data[18] = {0x20, 0x41, 0x7e, 0x7f, 0x80, 0x00, 0x5c, 0x22, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66,
                                  0x67, 0x68, 0x69, 0x6a};
    char Buffer[1024];
    WCHAR WideBuffer[1024];

    for (SIZE_T c = 0; c < _countof(HexEncodeCases); c++)
    {
        const HEX_ENCODE_CASE *Case = &HexEncodeCases[c];
        DWORD Flags = Case->Fmt | Case->Flags, Size = 0, WideSize = 0, Small, Error;
        BOOL Ok;

        winetest_push_context("fmt %lu flags %08lx len %lu", Case->Fmt, Case->Flags, Case->Length);
        SetLastError(0xdeadbeef);
        Ok = CryptBinaryToStringA(Data, Case->Length, Flags, NULL, &Size);
        Error = Ok ? 0 : GetLastError();
        ok(Ok == Case->QueryOk, "size query returned %d, error %lu\n", Ok, Error);
        if (!Ok)
            ok(Error == Case->QueryError, "size query error %lu, expected %lu\n", Error, Case->QueryError);
        else
            ok(Size == Case->QueryLength, "size query length %lu, expected %lu\n", Size, Case->QueryLength);
        Ok = CryptBinaryToStringW(Data, Case->Length, Flags, NULL, &WideSize);
        ok(Ok == Case->QueryWideOk, "wide size query returned %d\n", Ok);
        if (Ok)
            ok(WideSize == Case->QueryWideLength, "wide size query length %lu, expected %lu\n", WideSize, Case->QueryWideLength);
        if (Case->QueryOk && Size == Case->QueryLength)
        {
            DWORD Length = Size;

            Ok = CryptBinaryToStringA(Data, Case->Length, Flags, Buffer, &Length);
            ok(Ok, "encode failed: %lu\n", GetLastError());
            ok(Ok && Length == strlen(Case->Text) && !memcmp(Buffer, Case->Text, Length + 1),
               "encoded \"%s\" (%lu chars), expected \"%s\"\n", Ok ? Buffer : "", Length, Case->Text);
            Small = Size - 1;
            SetLastError(0xdeadbeef);
            Ok = CryptBinaryToStringA(Data, Case->Length, Flags, Buffer, &Small);
            ok(!Ok && GetLastError() == Case->SmallError, "short buffer returned %d, error %lu\n", Ok, GetLastError());
            ok(Small == Size - 1, "short buffer length changed to %lu\n", Small);
        }
        if (Case->QueryWideOk && WideSize == Case->QueryWideLength)
        {
            DWORD Length = WideSize, i;
            BOOL Same;

            Ok = CryptBinaryToStringW(Data, Case->Length, Flags, WideBuffer, &Length);
            ok(Ok, "wide encode failed: %lu\n", GetLastError());
            Same = Ok && Length == strlen(Case->Text);
            for (i = 0; Same && i < Length; i++)
                Same = WideBuffer[i] == (WCHAR)(BYTE)Case->Text[i];
            ok(Same, "wide output differs from \"%s\"\n", Case->Text);
        }
        winetest_pop_context();
    }
}
