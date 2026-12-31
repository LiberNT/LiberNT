/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SHA-256 the driver takes from the kernel, from the library of the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <openssl/hmac.h>
#include <openssl/sha.h>
#include "mptcp.h"

int MpDigest(const uint8_t *Key, uint32_t KeySize, const uint8_t *Bytes, uint32_t Size, uint8_t *Hash)
{
    if (Key)
        return HMAC(EVP_sha256(), Key, (int)KeySize, Bytes, Size, Hash, NULL) != NULL;
    return SHA256(Bytes, Size, Hash) != NULL;
}
