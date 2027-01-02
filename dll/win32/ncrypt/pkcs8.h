/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     PKCS #8 private key blobs of the software key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef NCRYPT_PKCS8_H
#define NCRYPT_PKCS8_H

struct pkcs8_key
{
    BOOL rsa;
    BOOL ecdh;
    const BYTE *curve_oid;
    DWORD curve_oid_size;
    BYTE *blob;
    DWORD blob_size;
};

DWORD pkcs8_encode_rsa(const BYTE *blob, DWORD blob_size, BYTE *output);
DWORD pkcs8_encode_ecc(const BYTE *blob, DWORD blob_size, const BYTE *curve_oid, DWORD curve_oid_size, BOOL ecdh, BYTE *output);
SECURITY_STATUS pkcs8_decode(const BYTE *data, DWORD size, struct pkcs8_key *key);

#endif
