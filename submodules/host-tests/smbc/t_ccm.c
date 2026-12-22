/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The encryption of SMB 3 messages, AES-128-CCM, with and without the AES instructions of the processor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define _U_ __attribute__((unused))
#define _COMPAT_H_
#include "sdk/lib/3rdparty/libsmb2/lib/aes_reference.c"
#include "sdk/lib/3rdparty/libsmb2/lib/aes.c"
#include "sdk/lib/3rdparty/libsmb2/lib/aes128ccm.c"
#include <hostcheck.h>

/* NIST SP 800-38C, example 3, with a 32-bit length as SMB has it */
static void TestPublished(void)
{
    static const uint8_t Sealed[24] = { 0xe3, 0xb2, 0x01, 0xa9, 0xf5, 0xb7, 0x1a, 0x7a, 0x9b, 0x1c, 0xea, 0xec,
                                        0xcd, 0x97, 0xe7, 0x0b, 0x61, 0x76, 0xaa, 0xd9, 0xa4, 0x42, 0x8a, 0xa5 };
    static const uint8_t Tag[8] = { 0x48, 0x43, 0x92, 0xfb, 0xc1, 0xb0, 0x99, 0x51 };
    uint8_t Key[16], Nonce[12], Aad[20], Data[24], Mac[8];
    int i;

    for (i = 0; i < 24; i++)
    {
        if (i < 16) Key[i] = 0x40 + i;
        if (i < 12) Nonce[i] = 0x10 + i;
        if (i < 20) Aad[i] = i;
        Data[i] = 0x20 + i;
    }
    aes128ccm_encrypt(Key, Nonce, 12, Aad, 20, Data, 24, Mac, 8);
    HOST_CHECK(memcmp(Data, Sealed, 24) == 0 && memcmp(Mac, Tag, 8) == 0);
    HOST_CHECK(aes128ccm_decrypt(Key, Nonce, 12, Aad, 20, Data, 24, Mac, 8) == 0 && Data[23] == 0x37);
}

/* what python-cryptography (OpenSSL) makes of the bytes of Fill, as SMB seals: 11 bytes of nonce, 32 of header */
static const struct { size_t Length; uint32_t Sum; uint8_t Tag[16]; } Known[] =
{
    { 1, 0x5d0b54a7, { 0x96, 0x17, 0xc9, 0x73, 0x36, 0xce, 0x7b, 0x7b, 0x18, 0xb4, 0xd2, 0xdf, 0xe6, 0x13, 0xba, 0x0f } },
    { 15, 0xbcda6f91, { 0x84, 0x23, 0xa0, 0x4f, 0x94, 0x6d, 0xe5, 0xea, 0x32, 0x73, 0x39, 0xa0, 0x87, 0x66, 0xb4, 0xe1 } },
    { 16, 0x0cddecd3, { 0xe3, 0xe3, 0xa6, 0x9b, 0x41, 0xd0, 0x14, 0xf4, 0xa5, 0xfd, 0xc9, 0x83, 0x9d, 0xd7, 0xdc, 0x73 } },
    { 17, 0x965b09cf, { 0xc7, 0xc5, 0xdf, 0x99, 0x67, 0x26, 0x6c, 0x56, 0x3c, 0xa6, 0x77, 0xca, 0x6c, 0x6d, 0x7d, 0x0b } },
    { 31, 0xe0e9c29c, { 0x7f, 0xfa, 0xf2, 0x39, 0x70, 0xe1, 0x45, 0x83, 0x4a, 0xf8, 0x02, 0x94, 0xd9, 0xd9, 0x99, 0xbb } },
    { 32, 0x84fd1e2f, { 0x06, 0xeb, 0xb9, 0x3d, 0x49, 0xc2, 0xbf, 0x5c, 0x09, 0x65, 0x51, 0xfe, 0xe1, 0xcc, 0xe1, 0x3d } },
    { 33, 0x36779454, { 0xe5, 0xa3, 0x82, 0x0f, 0x7b, 0xb4, 0x4e, 0x02, 0x9a, 0xeb, 0xaa, 0xd7, 0x9d, 0x7f, 0x69, 0x57 } },
    { 64, 0x9e717712, { 0x7d, 0x11, 0x6b, 0x12, 0xb5, 0x65, 0x54, 0x2d, 0x52, 0x19, 0x6a, 0xd5, 0x20, 0x6c, 0x12, 0x21 } },
    { 100, 0xfc4e408b, { 0xcf, 0xec, 0xb7, 0x1b, 0xaf, 0x80, 0x5e, 0x22, 0x0c, 0x1f, 0xb2, 0x66, 0xf3, 0x38, 0x52, 0xbf } },
    { 255, 0x96161ec4, { 0x4d, 0xd4, 0xab, 0x5d, 0x29, 0xca, 0xab, 0x61, 0x37, 0x67, 0x09, 0xe2, 0xd9, 0xa7, 0x9c, 0xff } },
    { 4096, 0xa2642ac3, { 0x69, 0xf2, 0x37, 0x5d, 0x52, 0x3b, 0x79, 0x37, 0xdb, 0x18, 0xe5, 0x49, 0x70, 0x7b, 0xd2, 0x9e } },
    { 65660, 0x795334e9, { 0x9d, 0x49, 0x70, 0x9d, 0x0f, 0x4f, 0x58, 0x08, 0x9f, 0x84, 0x00, 0x08, 0x4f, 0x4f, 0x0a, 0x8a } },
    { 1048656, 0xf888ffd7, { 0x0e, 0x4e, 0xc7, 0x27, 0x24, 0xb9, 0x86, 0x89, 0x67, 0x60, 0xc1, 0xab, 0x84, 0x4a, 0xfa, 0x8b } },
};

static void Fill(uint8_t *Data, size_t Length, uint32_t Seed)
{
    size_t i;

    for (i = 0; i < Length; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Data[i] = (uint8_t)(Seed >> 16);
    }
}

static uint32_t Sum(const uint8_t *Data, size_t Length)
{
    uint32_t Hash = 0x811c9dc5;
    size_t i;

    for (i = 0; i < Length; i++)
        Hash = (Hash ^ Data[i]) * 0x01000193;
    return Hash;
}

static void TestKnown(void)
{
    uint8_t Key[16], Nonce[11], Aad[32], Mac[16], *Data, *Plain;
    size_t i, Length;

    Fill(Key, sizeof(Key), 1);
    Fill(Nonce, sizeof(Nonce), 2);
    Fill(Aad, sizeof(Aad), 3);
    for (i = 0; i < sizeof(Known) / sizeof(Known[0]); i++)
    {
        Length = Known[i].Length;
        /* one byte in, so that nothing relies on where the message starts */
        Data = (uint8_t *)malloc(Length + 1) + 1;
        Plain = malloc(Length);
        Fill(Plain, Length, 4);
        memcpy(Data, Plain, Length);
        aes128ccm_encrypt(Key, Nonce, 11, Aad, 32, Data, Length, Mac, 16);
        HOST_CHECK_MSG(Sum(Data, Length) == Known[i].Sum && memcmp(Mac, Known[i].Tag, 16) == 0, "%zu bytes", Length);
        HOST_CHECK(aes128ccm_decrypt(Key, Nonce, 11, Aad, 32, Data, Length, Mac, 16) == 0);
        HOST_CHECK(memcmp(Data, Plain, Length) == 0);

        memcpy(Data, Plain, Length);
        aes128ccm_encrypt(Key, Nonce, 11, Aad, 32, Data, Length, Mac, 16);
        Data[Length - 1] ^= 1;
        HOST_CHECK_MSG(aes128ccm_decrypt(Key, Nonce, 11, Aad, 32, Data, Length, Mac, 16) != 0, "%zu bytes", Length);
        Data[Length - 1] ^= 1;
        Aad[31] ^= 1;
        HOST_CHECK(aes128ccm_decrypt(Key, Nonce, 11, Aad, 32, Data, Length, Mac, 16) != 0);
        Aad[31] ^= 1;
        free(Data - 1);
        free(Plain);
    }
}

int main(void)
{
    TestPublished();
    TestKnown();
#ifdef SMB2_HAVE_AESNI
    HOST_CHECK(smb2_aesni_known == 0 || smb2_aesni_known == 1);
    smb2_aesni_known = 0;
    TestPublished();
    TestKnown();
#endif
    return HOST_CHECK_DONE();
}
