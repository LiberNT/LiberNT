/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MPTCP v1 nonces and authentication through Windows CNG
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <bcrypt.h>
#include "mptcp.h"

int
MpRandom(uint8_t *Buffer, uint32_t Size)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return NT_SUCCESS(BCryptGenRandom(NULL, Buffer, Size, BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

int
MpDigest(const uint8_t *Key, uint32_t KeySize, const uint8_t *Bytes, uint32_t Size, uint8_t *Hash)
{
    BCRYPT_ALG_HANDLE Algorithm = Key ? BCRYPT_HMAC_SHA256_ALG_HANDLE : BCRYPT_SHA256_ALG_HANDLE;
    BCRYPT_HASH_HANDLE Handle;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!KeySize || Key);
    Status = BCryptCreateHash(Algorithm, &Handle, NULL, 0, (PUCHAR)Key, KeySize, 0);
    if (!NT_SUCCESS(Status))
        return 0;
    Status = BCryptHashData(Handle, (PUCHAR)Bytes, Size, 0);
    if (NT_SUCCESS(Status))
        Status = BCryptFinishHash(Handle, Hash, 32, 0);
    BCryptDestroyHash(Handle);
    return NT_SUCCESS(Status);
}

void
MpClear(void *Buffer, size_t Size)
{
    RtlSecureZeroMemory(Buffer, Size);
}
