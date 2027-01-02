/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Asymmetric key algorithms of the software key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "ncrypt.h"
#include "bcrypt.h"
#include "ncrypt_internal.h"
#include "asymmetric.h"
#include "pkcs8.h"

static const struct asymmetric_algorithm algorithms[] =
{
    { RSA, BCRYPT_RSA_ALGORITHM, NCRYPT_RSA_ALGORITHM_GROUP, BCRYPT_RSA_ALG_HANDLE, { 512, 16384, 8, 1024 }, 64, 0, 0 },
    { DSA, BCRYPT_DSA_ALGORITHM, NCRYPT_DSA_ALGORITHM_GROUP, BCRYPT_DSA_ALG_HANDLE, { 512, 3072, 64, 1024 }, 64,
      BCRYPT_DSA_PUBLIC_MAGIC, BCRYPT_DSA_PRIVATE_MAGIC },
    { ECDSA_P256, BCRYPT_ECDSA_P256_ALGORITHM, NCRYPT_ECDSA_ALGORITHM_GROUP, BCRYPT_ECDSA_P256_ALG_HANDLE,
      { 256, 256, 0, 256 }, 256, BCRYPT_ECDSA_PUBLIC_P256_MAGIC, BCRYPT_ECDSA_PRIVATE_P256_MAGIC },
    { ECDSA_P384, BCRYPT_ECDSA_P384_ALGORITHM, NCRYPT_ECDSA_ALGORITHM_GROUP, BCRYPT_ECDSA_P384_ALG_HANDLE,
      { 384, 384, 0, 384 }, 384, BCRYPT_ECDSA_PUBLIC_P384_MAGIC, BCRYPT_ECDSA_PRIVATE_P384_MAGIC },
    { ECDSA_P521, BCRYPT_ECDSA_P521_ALGORITHM, NCRYPT_ECDSA_ALGORITHM_GROUP, BCRYPT_ECDSA_P521_ALG_HANDLE,
      { 521, 521, 0, 521 }, 521, BCRYPT_ECDSA_PUBLIC_P521_MAGIC, BCRYPT_ECDSA_PRIVATE_P521_MAGIC },
    { ECDSA, BCRYPT_ECDSA_ALGORITHM, NCRYPT_ECDSA_ALGORITHM_GROUP, NULL, { 0 }, 0,
      BCRYPT_ECDSA_PUBLIC_GENERIC_MAGIC, BCRYPT_ECDSA_PRIVATE_GENERIC_MAGIC },
    { ECDH_P256, BCRYPT_ECDH_P256_ALGORITHM, NCRYPT_ECDH_ALGORITHM_GROUP, BCRYPT_ECDH_P256_ALG_HANDLE,
      { 256, 256, 0, 256 }, 256, BCRYPT_ECDH_PUBLIC_P256_MAGIC, BCRYPT_ECDH_PRIVATE_P256_MAGIC },
    { ECDH_P384, BCRYPT_ECDH_P384_ALGORITHM, NCRYPT_ECDH_ALGORITHM_GROUP, BCRYPT_ECDH_P384_ALG_HANDLE,
      { 384, 384, 0, 384 }, 384, BCRYPT_ECDH_PUBLIC_P384_MAGIC, BCRYPT_ECDH_PRIVATE_P384_MAGIC },
    { ECDH_P521, BCRYPT_ECDH_P521_ALGORITHM, NCRYPT_ECDH_ALGORITHM_GROUP, BCRYPT_ECDH_P521_ALG_HANDLE,
      { 521, 521, 0, 521 }, 521, BCRYPT_ECDH_PUBLIC_P521_MAGIC, BCRYPT_ECDH_PRIVATE_P521_MAGIC },
    { ECDH, BCRYPT_ECDH_ALGORITHM, NCRYPT_ECDH_ALGORITHM_GROUP, NULL, { 0 }, 0,
      BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC, BCRYPT_ECDH_PRIVATE_GENERIC_MAGIC },
};

static const struct ecc_curve curves[] =
{
    { BCRYPT_ECC_CURVE_NISTP256, ECDSA_P256, ECDH_P256, 256, { 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07 }, 8 },
    { BCRYPT_ECC_CURVE_NISTP384, ECDSA_P384, ECDH_P384, 384, { 0x2b, 0x81, 0x04, 0x00, 0x22 }, 5 },
    { BCRYPT_ECC_CURVE_NISTP521, ECDSA_P521, ECDH_P521, 521, { 0x2b, 0x81, 0x04, 0x00, 0x23 }, 5 },
    { BCRYPT_ECC_CURVE_SECP256R1, ECDSA_P256, ECDH_P256, 256, { 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07 }, 8 },
    { BCRYPT_ECC_CURVE_SECP384R1, ECDSA_P384, ECDH_P384, 384, { 0x2b, 0x81, 0x04, 0x00, 0x22 }, 5 },
    { BCRYPT_ECC_CURVE_SECP521R1, ECDSA_P521, ECDH_P521, 521, { 0x2b, 0x81, 0x04, 0x00, 0x23 }, 5 },
    { BCRYPT_ECC_CURVE_BRAINPOOLP256R1, ECDSA, ECDH, 256, { 0x2b, 0x24, 0x03, 0x03, 0x02, 0x08, 0x01, 0x01, 0x07 }, 9 },
    { BCRYPT_ECC_CURVE_BRAINPOOLP384R1, ECDSA, ECDH, 384, { 0x2b, 0x24, 0x03, 0x03, 0x02, 0x08, 0x01, 0x01, 0x0b }, 9 },
};

const struct asymmetric_algorithm *asymmetric_from_algid(enum algid algid)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(algorithms); i++)
        if (algorithms[i].algid == algid) return &algorithms[i];
    return NULL;
}

const struct asymmetric_algorithm *asymmetric_from_name(const WCHAR *name)
{
    unsigned int i;

    for (i = 0; name && i < ARRAYSIZE(algorithms); i++)
        if (!lstrcmpiW(algorithms[i].name, name)) return &algorithms[i];
    return NULL;
}

static const struct asymmetric_algorithm *asymmetric_from_magic(ULONG magic, BOOL *private)
{
    unsigned int i;

    *private = magic == BCRYPT_RSAPRIVATE_MAGIC || magic == BCRYPT_RSAFULLPRIVATE_MAGIC;
    if (*private || magic == BCRYPT_RSAPUBLIC_MAGIC) return asymmetric_from_algid(RSA);
    for (i = 0; magic && i < ARRAYSIZE(algorithms); i++)
    {
        *private = algorithms[i].private_magic == magic;
        if (*private || algorithms[i].public_magic == magic) return &algorithms[i];
    }
    return NULL;
}

const struct ecc_curve *curve_from_name(const WCHAR *name)
{
    unsigned int i;

    for (i = 0; name && i < ARRAYSIZE(curves); i++)
        if (!lstrcmpiW(curves[i].name, name)) return &curves[i];
    return NULL;
}

static const struct ecc_curve *curve_from_oid(const BYTE *oid, DWORD size)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(curves); i++)
        if (curves[i].oid_size == size && !memcmp(curves[i].oid, oid, size)) return &curves[i];
    return NULL;
}

static const struct ecc_curve *curve_from_fixed_algid(enum algid algid)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(curves); i++)
        if (curves[i].ecdsa == algid || curves[i].ecdh == algid) return &curves[i];
    return NULL;
}

BOOL is_ecdh_algid(enum algid algid)
{
    return algid == ECDH || algid == ECDH_P256 || algid == ECDH_P384 || algid == ECDH_P521;
}

BOOL is_generic_ecc_algid(enum algid algid)
{
    return algid == ECDSA || algid == ECDH;
}

static BOOL is_ecc_algid(enum algid algid)
{
    return is_ecdh_algid(algid) || algid == ECDSA || algid == ECDSA_P256 || algid == ECDSA_P384 || algid == ECDSA_P521;
}

static const struct asymmetric_algorithm *native_algorithm(const struct key *key, BOOL ecdh)
{
    const struct ecc_curve *curve = key->curve;

    if (!is_ecc_algid(key->algid)) return asymmetric_from_algid(key->algid);
    if (!is_generic_ecc_algid(key->algid)) curve = curve_from_fixed_algid(key->algid);
    if (!curve) return NULL;
    return asymmetric_from_algid(ecdh ? curve->ecdh : curve->ecdsa);
}

static NTSTATUS open_algorithm(const struct key *key, BOOL ecdh, BCRYPT_ALG_HANDLE *handle, BOOL *opened)
{
    const struct asymmetric_algorithm *algorithm = native_algorithm(key, ecdh);
    NTSTATUS status;

    *opened = FALSE;
    if (!algorithm) return STATUS_INVALID_PARAMETER;
    *handle = algorithm->handle;
    if (*handle) return STATUS_SUCCESS;

    assert(is_generic_ecc_algid(algorithm->algid));
    if ((status = BCryptOpenAlgorithmProvider(handle, algorithm->name, NULL, 0))) return status;
    status = BCryptSetProperty(*handle, BCRYPT_ECC_CURVE_NAME, (UCHAR *)key->curve->name,
                               (lstrlenW(key->curve->name) + 1) * sizeof(WCHAR), 0);
    if (status)
        BCryptCloseAlgorithmProvider(*handle, 0);
    else
        *opened = TRUE;
    return status;
}

BOOL asymmetric_lengths(const struct key *key, NCRYPT_SUPPORTED_LENGTHS *lengths)
{
    if (!is_generic_ecc_algid(key->algid))
    {
        *lengths = asymmetric_from_algid(key->algid)->lengths;
        return TRUE;
    }
    if (!key->curve)
    {
        lengths->dwMinLength = 112;
        lengths->dwMaxLength = 528;
        lengths->dwIncrement = 1;
        lengths->dwDefaultLength = 0;
        return FALSE;
    }
    lengths->dwMinLength = lengths->dwMaxLength = lengths->dwDefaultLength = key->curve->bits;
    lengths->dwIncrement = 0;
    return TRUE;
}

SECURITY_STATUS asymmetric_check_length(const struct key *key, DWORD length)
{
    const struct asymmetric_algorithm *algorithm = asymmetric_from_algid(key->algid);
    NCRYPT_SUPPORTED_LENGTHS lengths;

    if (!asymmetric_lengths(key, &lengths)) return NTE_INVALID_PARAMETER;
    if (length < lengths.dwMinLength || length > lengths.dwMaxLength) return NTE_NOT_SUPPORTED;
    if (algorithm->step && length % algorithm->step) return NTE_NOT_SUPPORTED;
    return ERROR_SUCCESS;
}

SECURITY_STATUS asymmetric_generate(struct key *key, DWORD length)
{
    BCRYPT_ALG_HANDLE handle;
    NTSTATUS status;
    BOOL opened;

    assert(!key->bcrypt_key);
    if ((status = open_algorithm(key, is_ecdh_algid(key->algid), &handle, &opened))) return map_ntstatus(status);
    status = BCryptGenerateKeyPair(handle, &key->bcrypt_key, length, 0);
    if (opened) BCryptCloseAlgorithmProvider(handle, 0);
    if (status)
    {
        key->bcrypt_key = NULL;
        return map_ntstatus(status);
    }
    if ((status = BCryptFinalizeKeyPair(key->bcrypt_key, 0)))
    {
        BCryptDestroyKey(key->bcrypt_key);
        key->bcrypt_key = NULL;
    }
    return map_ntstatus(status);
}

static NTSTATUS import_blob(const struct key *key, BOOL ecdh, const WCHAR *type, BYTE *data, DWORD size,
                            BCRYPT_KEY_HANDLE *imported)
{
    BCRYPT_ALG_HANDLE handle;
    NTSTATUS status;
    BOOL opened;

    if ((status = open_algorithm(key, ecdh, &handle, &opened))) return status;
    status = BCryptImportKeyPair(handle, NULL, type, imported, data, size, 0);
    if (opened) BCryptCloseAlgorithmProvider(handle, 0);
    if (status) *imported = NULL;
    return status;
}

static NTSTATUS import_ecc_blob(const struct key *key, BOOL ecdh, const WCHAR *type, const BYTE *data, DWORD size,
                                BOOL private, BCRYPT_KEY_HANDLE *imported)
{
    const struct asymmetric_algorithm *algorithm = native_algorithm(key, ecdh);
    BYTE *copy;
    NTSTATUS status;

    *imported = NULL;
    if (!algorithm || size < sizeof(ULONG)) return STATUS_INVALID_PARAMETER;
    if (!(copy = malloc(size))) return STATUS_NO_MEMORY;
    memcpy(copy, data, size);
    *(ULONG *)copy = private ? algorithm->private_magic : algorithm->public_magic;
    status = import_blob(key, ecdh, type, copy, size, imported);
    SecureZeroMemory(copy, size);
    free(copy);
    return status;
}

static SECURITY_STATUS import_pkcs8(struct key *key, const BYTE *data, DWORD size)
{
    struct pkcs8_key decoded;
    SECURITY_STATUS ret;

    if ((ret = pkcs8_decode(data, size, &decoded))) return ret;
    if (decoded.rsa)
    {
        key->algid = RSA;
        ret = map_ntstatus(import_blob(key, FALSE, BCRYPT_RSAFULLPRIVATE_BLOB, decoded.blob, decoded.blob_size,
                                       &key->bcrypt_key));
    }
    else if ((key->curve = curve_from_oid(decoded.curve_oid, decoded.curve_oid_size)))
    {
        key->algid = decoded.ecdh ? key->curve->ecdh : key->curve->ecdsa;
        ret = map_ntstatus(import_ecc_blob(key, decoded.ecdh, BCRYPT_ECCPRIVATE_BLOB, decoded.blob, decoded.blob_size,
                                           TRUE, &key->bcrypt_key));
        if (!is_generic_ecc_algid(key->algid)) key->curve = NULL;
    }
    else
        ret = NTE_NOT_SUPPORTED;
    SecureZeroMemory(decoded.blob, decoded.blob_size);
    free(decoded.blob);
    return ret;
}

static NTSTATUS import_full_ecc(struct key *key, BOOL ecdh, BOOL private, const WCHAR *type, const BYTE *data, DWORD size)
{
    NTSTATUS status = STATUS_INVALID_PARAMETER;
    unsigned int i;

    key->algid = ecdh ? ECDH : ECDSA;
    for (i = 0; i < ARRAYSIZE(curves); i++)
    {
        key->curve = &curves[i];
        status = import_ecc_blob(key, ecdh, type, data, size, private, &key->bcrypt_key);
        if (status != STATUS_INVALID_PARAMETER) break;
    }
    if (status) return status;

    key->algid = ecdh ? key->curve->ecdh : key->curve->ecdsa;
    if (is_generic_ecc_algid(key->algid)) key->unnamed_curve = TRUE;
    else key->curve = NULL;
    return STATUS_SUCCESS;
}

static BOOL is_private_ecc_blob(const WCHAR *type)
{
    return !lstrcmpW(type, BCRYPT_ECCPRIVATE_BLOB) || !lstrcmpW(type, BCRYPT_ECCFULLPRIVATE_BLOB);
}

static BOOL is_generic_ecc_curve(const struct ecc_curve *curve)
{
    return curve && is_generic_ecc_algid(curve->ecdsa);
}

static BOOL is_generic_ecc_magic(ULONG magic)
{
    return magic == BCRYPT_ECDSA_PUBLIC_GENERIC_MAGIC || magic == BCRYPT_ECDSA_PRIVATE_GENERIC_MAGIC ||
           magic == BCRYPT_ECDH_PUBLIC_GENERIC_MAGIC || magic == BCRYPT_ECDH_PRIVATE_GENERIC_MAGIC;
}

static const WCHAR *public_blob_type(enum algid algid, BOOL full)
{
    if (full) return BCRYPT_ECCFULLPUBLIC_BLOB;
    return algid == RSA ? BCRYPT_RSAPUBLIC_BLOB : algid == DSA ? BCRYPT_DSA_PUBLIC_BLOB : BCRYPT_ECCPUBLIC_BLOB;
}

static const WCHAR *private_blob_type(enum algid algid, BOOL full)
{
    if (full) return BCRYPT_ECCFULLPRIVATE_BLOB;
    return algid == RSA ? BCRYPT_RSAPRIVATE_BLOB : algid == DSA ? BCRYPT_DSA_PRIVATE_BLOB : BCRYPT_ECCPRIVATE_BLOB;
}

SECURITY_STATUS asymmetric_import(struct key *key, const WCHAR *type, const WCHAR *curve_name, BYTE *data, DWORD size)
{
    const struct asymmetric_algorithm *algorithm;
    SECURITY_STATUS ret = NTE_INVALID_PARAMETER;
    BOOL private;

    assert(!key->bcrypt_key);
    if (!type || size < sizeof(ULONG)) return NTE_INVALID_PARAMETER;
    if (!lstrcmpW(type, NCRYPT_PKCS8_PRIVATE_KEY_BLOB)) return import_pkcs8(key, data, size);
    if (!lstrcmpW(type, LEGACY_RSAPRIVATE_BLOB))
    {
        key->algid = RSA;
        return map_ntstatus(import_blob(key, FALSE, type, data, size, &key->bcrypt_key));
    }

    if ((algorithm = asymmetric_from_magic(*(ULONG *)data, &private)))
    {
        key->algid = algorithm->algid;
        key->public_only = !private;
        if (!lstrcmpW(type, BCRYPT_PUBLIC_KEY_BLOB) || !lstrcmpW(type, BCRYPT_PRIVATE_KEY_BLOB))
        {
            if (*(ULONG *)data == BCRYPT_RSAFULLPRIVATE_MAGIC) type = BCRYPT_RSAFULLPRIVATE_BLOB;
            else
            {
                BOOL full = is_generic_ecc_magic(*(ULONG *)data);
                type = private ? private_blob_type(key->algid, full) : public_blob_type(key->algid, full);
            }
        }
        if ((!lstrcmpW(type, BCRYPT_ECCFULLPUBLIC_BLOB) || !lstrcmpW(type, BCRYPT_ECCFULLPRIVATE_BLOB)) &&
            is_ecc_algid(key->algid))
            ret = map_ntstatus(import_full_ecc(key, is_ecdh_algid(key->algid), private, type, data, size));
        else if (is_generic_ecc_algid(key->algid) && curve_name && !(key->curve = curve_from_name(curve_name)))
            return NTE_INVALID_PARAMETER;
        else if (is_ecc_algid(key->algid))
            ret = map_ntstatus(import_ecc_blob(key, is_ecdh_algid(key->algid), type, data, size, private,
                                               &key->bcrypt_key));
        else
            ret = map_ntstatus(import_blob(key, FALSE, type, data, size, &key->bcrypt_key));
    }
    if ((ret == NTE_INVALID_PARAMETER || ret == NTE_BUFFER_TOO_SMALL) && is_private_ecc_blob(type))
        return NTE_NOT_SUPPORTED;
    return ret;
}

DWORD asymmetric_length(const struct key *key)
{
    DWORD bits = 0;
    ULONG size;

    if (is_generic_ecc_algid(key->algid)) return key->curve ? key->curve->bits : 0;
    if (is_ecc_algid(key->algid)) return asymmetric_from_algid(key->algid)->lengths.dwDefaultLength;
    if (BCryptGetProperty(key->bcrypt_key, BCRYPT_KEY_STRENGTH, (UCHAR *)&bits, sizeof(bits), &size, 0)) return 0;
    return bits;
}

static SECURITY_STATUS export_blob(BCRYPT_KEY_HANDLE handle, const WCHAR *type, DWORD extra, BYTE **blob, DWORD *size)
{
    NTSTATUS status;

    *blob = NULL;
    if ((status = BCryptExportKey(handle, NULL, type, NULL, 0, size, 0))) return map_ntstatus(status);
    if (!(*blob = malloc(*size + extra))) return NTE_NO_MEMORY;
    if ((status = BCryptExportKey(handle, NULL, type, *blob, *size, size, 0)))
    {
        free(*blob);
        *blob = NULL;
    }
    return map_ntstatus(status);
}

static SECURITY_STATUS export_pkcs8(const struct key *key, BYTE *output, DWORD output_size, DWORD *size)
{
    const struct ecc_curve *curve = NULL;
    SECURITY_STATUS ret;
    DWORD blob_size;
    BYTE *blob;

    /* TODO: DSA keys are not written as PKCS #8 */
    if (key->algid == DSA) return NTE_NOT_SUPPORTED;
    if (is_ecc_algid(key->algid))
    {
        curve = is_generic_ecc_algid(key->algid) ? key->curve : curve_from_fixed_algid(key->algid);
        assert(curve);
    }
    if ((ret = export_blob(key->bcrypt_key, curve ? BCRYPT_ECCPRIVATE_BLOB : BCRYPT_RSAFULLPRIVATE_BLOB, 0, &blob,
                           &blob_size)))
        return ret;
    if (curve)
        *size = pkcs8_encode_ecc(blob, blob_size, curve->oid, curve->oid_size, is_ecdh_algid(key->algid), NULL);
    else
        *size = pkcs8_encode_rsa(blob, blob_size, NULL);
    if (output && output_size < *size)
        ret = NTE_BUFFER_TOO_SMALL;
    else if (output && curve)
        pkcs8_encode_ecc(blob, blob_size, curve->oid, curve->oid_size, is_ecdh_algid(key->algid), output);
    else if (output)
        pkcs8_encode_rsa(blob, blob_size, output);
    SecureZeroMemory(blob, blob_size);
    free(blob);
    return ret;
}

SECURITY_STATUS asymmetric_export(const struct key *key, const WCHAR *type, BYTE *output, DWORD output_size, DWORD *size)
{
    static const struct
    {
        const WCHAR *type;
        enum algid algid;
    } families[] =
    {
        { BCRYPT_RSAPUBLIC_BLOB, RSA }, { BCRYPT_RSAPRIVATE_BLOB, RSA }, { BCRYPT_RSAFULLPRIVATE_BLOB, RSA },
        { BCRYPT_DSA_PUBLIC_BLOB, DSA }, { BCRYPT_DSA_PRIVATE_BLOB, DSA },
        { BCRYPT_ECCPUBLIC_BLOB, ECDSA }, { BCRYPT_ECCPRIVATE_BLOB, ECDSA },
        { BCRYPT_ECCFULLPUBLIC_BLOB, ECDSA }, { BCRYPT_ECCFULLPRIVATE_BLOB, ECDSA },
    };
    enum algid family = is_ecc_algid(key->algid) ? ECDSA : key->algid;
    NTSTATUS status;
    unsigned int i;

    if (!lstrcmpW(type, NCRYPT_PKCS8_PRIVATE_KEY_BLOB)) return export_pkcs8(key, output, output_size, size);
    if (!lstrcmpW(type, BCRYPT_PUBLIC_KEY_BLOB))
        type = public_blob_type(family, is_generic_ecc_curve(key->curve));
    else if (!lstrcmpW(type, BCRYPT_PRIVATE_KEY_BLOB))
        type = private_blob_type(family, is_generic_ecc_curve(key->curve));
    for (i = 0; i < ARRAYSIZE(families); i++)
        if (!lstrcmpW(type, families[i].type) && families[i].algid != family) return NTE_BAD_TYPE;
    status = BCryptExportKey(key->bcrypt_key, NULL, type, output, output_size, size, 0);
    if (status == STATUS_NOT_IMPLEMENTED) return NTE_INVALID_PARAMETER;
    return map_ntstatus(status);
}

static const WCHAR *stored_blob_type(enum algid algid)
{
    if (algid == RSA) return BCRYPT_RSAFULLPRIVATE_BLOB;
    if (algid == DSA) return BCRYPT_DSA_PRIVATE_BLOB;
    return BCRYPT_ECCPRIVATE_BLOB;
}

SECURITY_STATUS asymmetric_store_blob(const struct key *key, BYTE **blob, DWORD *size)
{
    DWORD name_size = is_generic_ecc_algid(key->algid) ? (lstrlenW(key->curve->name) + 1) * sizeof(WCHAR) : 0;
    SECURITY_STATUS ret;

    if ((ret = export_blob(key->bcrypt_key, stored_blob_type(key->algid), name_size, blob, size))) return ret;
    if (name_size) memcpy(*blob + *size, key->curve->name, name_size);
    *size += name_size;
    return ERROR_SUCCESS;
}

SECURITY_STATUS asymmetric_load_blob(struct key *key, BYTE *blob, DWORD size)
{
    const BCRYPT_ECCKEY_BLOB *header = (const BCRYPT_ECCKEY_BLOB *)blob;
    const WCHAR *type = stored_blob_type(key->algid);
    WCHAR name[32];
    DWORD name_size;

    assert(!key->bcrypt_key);
    if (!is_ecc_algid(key->algid)) return map_ntstatus(import_blob(key, FALSE, type, blob, size, &key->bcrypt_key));
    if (is_generic_ecc_algid(key->algid))
    {
        if (size < sizeof(*header) || header->cbKey > (size - sizeof(*header)) / 3) return NTE_BAD_KEYSET;
        name_size = size - sizeof(*header) - header->cbKey * 3;
        if (name_size < sizeof(WCHAR) || name_size > sizeof(name) || name_size % sizeof(WCHAR)) return NTE_BAD_KEYSET;
        size -= name_size;
        memcpy(name, blob + size, name_size);
        if (name[name_size / sizeof(WCHAR) - 1] || !(key->curve = curve_from_name(name))) return NTE_BAD_KEYSET;
    }
    return map_ntstatus(import_ecc_blob(key, is_ecdh_algid(key->algid), type, blob, size, TRUE, &key->bcrypt_key));
}

SECURITY_STATUS asymmetric_signature_key(const struct key *key, BCRYPT_KEY_HANDLE *handle)
{
    const WCHAR *type = key->public_only ? BCRYPT_ECCPUBLIC_BLOB : BCRYPT_ECCPRIVATE_BLOB;
    SECURITY_STATUS ret;
    DWORD size;
    BYTE *blob;

    assert(is_ecdh_algid(key->algid));
    *handle = NULL;
    if ((ret = export_blob(key->bcrypt_key, type, 0, &blob, &size))) return ret;
    ret = map_ntstatus(import_ecc_blob(key, FALSE, type, blob, size, !key->public_only, handle));
    SecureZeroMemory(blob, size);
    free(blob);
    return ret;
}
