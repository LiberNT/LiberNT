/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Asymmetric key algorithms of the software key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef NCRYPT_ASYMMETRIC_H
#define NCRYPT_ASYMMETRIC_H

struct asymmetric_algorithm
{
    enum algid algid;
    const WCHAR *name;
    const WCHAR *group;
    BCRYPT_ALG_HANDLE handle;
    NCRYPT_SUPPORTED_LENGTHS lengths;
    DWORD step;
    ULONG public_magic;
    ULONG private_magic;
};

struct ecc_curve
{
    const WCHAR *name;
    enum algid ecdsa;
    enum algid ecdh;
    DWORD bits;
    BYTE oid[9];
    BYTE oid_size;
};

const struct asymmetric_algorithm *asymmetric_from_algid(enum algid algid);
const struct asymmetric_algorithm *asymmetric_from_name(const WCHAR *name);
const struct ecc_curve *curve_from_name(const WCHAR *name);
BOOL is_ecdh_algid(enum algid algid);
BOOL is_generic_ecc_algid(enum algid algid);
BOOL asymmetric_lengths(const struct key *key, NCRYPT_SUPPORTED_LENGTHS *lengths);
SECURITY_STATUS asymmetric_check_length(const struct key *key, DWORD length);
SECURITY_STATUS asymmetric_generate(struct key *key, DWORD length);
SECURITY_STATUS asymmetric_import(struct key *key, const WCHAR *type, const WCHAR *curve_name, BYTE *data, DWORD size);
SECURITY_STATUS asymmetric_export(const struct key *key, const WCHAR *type, BYTE *output, DWORD output_size, DWORD *size);
DWORD asymmetric_length(const struct key *key);
SECURITY_STATUS asymmetric_store_blob(const struct key *key, BYTE **blob, DWORD *size);
SECURITY_STATUS asymmetric_load_blob(struct key *key, BYTE *blob, DWORD size);
SECURITY_STATUS asymmetric_signature_key(const struct key *key, BCRYPT_KEY_HANDLE *handle);

#endif
