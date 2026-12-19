/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Mock Windows processor-feature and secure-zeroing calls
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifndef MBEDTLS_HOST_WINDOWS_H
#define MBEDTLS_HOST_WINDOWS_H

#include <stddef.h>
#include <stdint.h>

#define PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE 30

int IsProcessorFeaturePresent(uint32_t Feature);

static inline void *SecureZeroMemory(void *Buffer, size_t Size)
{
    volatile unsigned char *Bytes = Buffer;
    while (Size--)
        *Bytes++ = 0;
    return Buffer;
}

#endif
