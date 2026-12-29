/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Realtek RTL8188EU CCMP and TKIP TX header insertion and RX stripping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <string.h>

#define _In_
#define _Inout_
#define _Inout_updates_bytes_(x)
#define FALSE 0
#define TRUE 1
#define RtlMoveMemory memmove
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef unsigned long long ULONGLONG;
typedef int BOOLEAN;

#define R8E_CIPHER_AES 4
#define R8E_CIPHER_TKIP 3

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

#include "rtl8188eu_crypto_code.h"

int main(void)
{
    UCHAR Frame[64], Saved[64];
    ULONG Length;

    memset(Frame, 0, sizeof(Frame));
    for (ULONG i = 0; i < 24; i++)
        Frame[i] = (UCHAR)i;
    Frame[24] = 0xAA; Frame[25] = 0xBB; Frame[26] = 0xCC;
    Length = 27;
    CHECK(Rtl8InsertTxCryptoHeader(Frame, &Length, 24, R8E_CIPHER_AES, 2, 0x0000060504030201ULL, 64));
    CHECK(Length == 35);
    CHECK(Frame[0] == 0 && Frame[23] == 23);
    CHECK(Frame[24] == 0x01 && Frame[25] == 0x02 && Frame[26] == 0x00 && Frame[27] == 0xA0);
    CHECK(Frame[28] == 0x03 && Frame[29] == 0x04 && Frame[30] == 0x05 && Frame[31] == 0x06);
    CHECK(Frame[32] == 0xAA && Frame[33] == 0xBB && Frame[34] == 0xCC);

    memset(Frame, 0, sizeof(Frame));
    for (ULONG i = 0; i < 24; i++)
        Frame[i] = (UCHAR)i;
    Frame[24] = 0xAA; Frame[25] = 0xBB; Frame[26] = 0xCC;
    Length = 27;
    CHECK(Rtl8InsertTxCryptoHeader(Frame, &Length, 24, R8E_CIPHER_TKIP, 2, 0x000000112233445566ULL, 64));
    CHECK(Length == 35);
    CHECK(Frame[24] == 0x55 && Frame[25] == 0x75 && Frame[26] == 0x66 && Frame[27] == 0xA0);
    CHECK(Frame[28] == 0x44 && Frame[29] == 0x33 && Frame[30] == 0x22 && Frame[31] == 0x11);
    CHECK(Frame[32] == 0xAA && Frame[33] == 0xBB && Frame[34] == 0xCC);

    memset(Frame, 0x5A, sizeof(Frame));
    memcpy(Saved, Frame, sizeof(Frame));
    Length = 33;
    CHECK(!Rtl8InsertTxCryptoHeader(Frame, &Length, 24, R8E_CIPHER_AES, 0, 1, 40));
    CHECK(Length == 33 && memcmp(Frame, Saved, sizeof(Frame)) == 0);
    CHECK(!Rtl8InsertTxCryptoHeader(Frame, &Length, 24, 9, 0, 1, 64));
    CHECK(Length == 33 && memcmp(Frame, Saved, sizeof(Frame)) == 0);
    CHECK(!Rtl8InsertTxCryptoHeader(Frame, &Length, 34, R8E_CIPHER_AES, 0, 1, 64));
    Length = 33;
    CHECK(Rtl8InsertTxCryptoHeader(Frame, &Length, 24, R8E_CIPHER_AES, 2, 1, 41));
    CHECK(Length == 41);

    memset(Frame, 0, sizeof(Frame));
    for (ULONG i = 0; i < 24; i++)
        Frame[i] = (UCHAR)i;
    Frame[24] = 0x01; Frame[25] = 0x02; Frame[26] = 0; Frame[27] = 0xA0;
    Frame[28] = 1; Frame[29] = 2; Frame[30] = 3; Frame[31] = 4;
    Frame[32] = 0xAA; Frame[33] = 0xBB; Frame[34] = 0xCC; Frame[35] = 0xDD;
    Frame[36] = 0xEE; Frame[37] = 1; Frame[38] = 2; Frame[39] = 3;
    Frame[40] = 4; Frame[41] = 5; Frame[42] = 6; Frame[43] = 7;
    Frame[44] = 8;
    Length = 45;
    CHECK(Rtl8StripRxCrypto(Frame, &Length, 24, 4));
    CHECK(Length == 29);
    CHECK(Frame[0] == 0 && Frame[23] == 23);
    CHECK(Frame[24] == 0xAA && Frame[25] == 0xBB && Frame[26] == 0xCC && Frame[27] == 0xDD && Frame[28] == 0xEE);

    memset(Frame, 0x33, sizeof(Frame));
    memcpy(Saved, Frame, sizeof(Frame));
    Length = 39;
    CHECK(!Rtl8StripRxCrypto(Frame, &Length, 24, 4));
    CHECK(Length == 39 && memcmp(Frame, Saved, sizeof(Frame)) == 0);
    CHECK(!Rtl8StripRxCrypto(Frame, &Length, 40, 4));
    CHECK(!Rtl8StripRxCrypto(Frame, &Length, 24, 0));
    CHECK(!Rtl8StripRxCrypto(Frame, &Length, 24, 6));

    memset(Frame, 0, sizeof(Frame));
    for (ULONG i = 0; i < 24; i++)
        Frame[i] = (UCHAR)i;
    for (ULONG i = 0; i < 5; i++)
        Frame[32 + i] = (UCHAR)(0xA0 + i);
    Length = 41;
    CHECK(Rtl8StripRxCrypto(Frame, &Length, 24, 3));
    CHECK(Length == 29);
    CHECK(Frame[24] == 0xA0 && Frame[28] == 0xA4);

    Length = 33;
    CHECK(Rtl8StripRxCrypto(Frame, &Length, 24, 1));
    CHECK(Length == 29);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
