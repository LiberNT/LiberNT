/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Verify AES fallback and acceleration selection against FIPS 197 vectors
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aesce.h"
#include <windows.h>

#define CHECK(Expression) do { \
    if (!(Expression)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Expression); \
        exit(1); \
    } \
} while (0)

static int CryptoSupported;
static unsigned int FeatureQueries, HardwareKeys;

BOOL WINAPI IsProcessorFeaturePresent(DWORD Feature)
{
    CHECK(Feature == PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE);
    ++FeatureQueries;
    return CryptoSupported;
}

int mbedtls_aesce_setkey_enc(unsigned char *RoundKeys,
                           const unsigned char *Key, size_t Bits)
{
    (void)RoundKeys;
    CHECK(Key != NULL && Bits == 128);
    CHECK(CryptoSupported);
    ++HardwareKeys;
    return 0;
}

void mbedtls_aesce_inverse_key(unsigned char *Inverse,
                              const unsigned char *Forward, int Rounds)
{
    (void)Inverse;
    (void)Forward;
    (void)Rounds;
    CHECK(0);
}

int mbedtls_aesce_crypt_ecb(mbedtls_aes_context *Context, int Mode,
                          const unsigned char Input[16],
                          unsigned char Output[16])
{
    (void)Context;
    (void)Mode;
    (void)Input;
    (void)Output;
    CHECK(0);
    return -1;
}

static void TestSoftware(void)
{
    static const unsigned char Plaintext[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
    };
    static const unsigned char Ciphertext[3][16] = {
        {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
         0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a},
        {0xdd, 0xa9, 0x7c, 0xa4, 0x86, 0x4c, 0xdf, 0xe0,
         0x6e, 0xaf, 0x70, 0xa0, 0xec, 0x0d, 0x71, 0x91},
        {0x8e, 0xa2, 0xb7, 0xca, 0x51, 0x67, 0x45, 0xbf,
         0xea, 0xfc, 0x49, 0x90, 0x4b, 0x49, 0x60, 0x89}
    };
    unsigned char Key[32], Output[16];
    mbedtls_aes_context Context;
    unsigned int Queries = FeatureQueries;

    CryptoSupported = 0;
    for (unsigned int i = 0; i < sizeof(Key); ++i)
        Key[i] = (unsigned char)i;

    for (unsigned int i = 0; i < 3; ++i)
    {
        mbedtls_aes_init(&Context);
        CHECK(mbedtls_aes_setkey_enc(&Context, Key, 128 + i * 64) == 0);
        CHECK(mbedtls_aes_crypt_ecb(&Context, MBEDTLS_AES_ENCRYPT,
                                  Plaintext, Output) == 0);
        CHECK(memcmp(Output, Ciphertext[i], sizeof(Output)) == 0);
        CHECK(mbedtls_aes_setkey_dec(&Context, Key, 128 + i * 64) == 0);
        CHECK(mbedtls_aes_crypt_ecb(&Context, MBEDTLS_AES_DECRYPT,
                                  Ciphertext[i], Output) == 0);
        CHECK(memcmp(Output, Plaintext, sizeof(Output)) == 0);
        mbedtls_aes_free(&Context);
    }
    CHECK(FeatureQueries > Queries);
}

int main(void)
{
    mbedtls_aes_context Context;
    unsigned char Key[16] = {0};

    TestSoftware();
    CHECK(HardwareKeys == 0);
    CryptoSupported = 1;
    mbedtls_aes_init(&Context);
    CHECK(mbedtls_aes_setkey_enc(&Context, Key, 128) == 0);
    CHECK(HardwareKeys == 1);
    mbedtls_aes_free(&Context);
    TestSoftware();
    CHECK(HardwareKeys == 1);
    puts("Windows ARM AES dispatch and FIPS 197 vectors passed");
    return 0;
}
