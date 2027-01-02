/*
 * PROJECT:     LiberNT Cryptography
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     PKCS #8 private key blobs of the software key storage provider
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
#include "pkcs8.h"

#define DER_INTEGER      0x02
#define DER_BIT_STRING   0x03
#define DER_OCTET_STRING 0x04
#define DER_NULL         0x05
#define DER_OID          0x06
#define DER_SEQUENCE     0x30
#define DER_SET          0x31
#define DER_CONTEXT_0    0xa0
#define DER_CONTEXT_1    0xa1

#define KEY_USAGE_SIGNATURE 0x80
#define KEY_USAGE_AGREEMENT 0x08

static const BYTE rsa_oid[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01 };
static const BYTE ecc_oid[] = { 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01 };
static const BYTE key_usage_oid[] = { 0x55, 0x1d, 0x0f };

struct der_writer
{
    BYTE *end;
    DWORD used;
};

struct der_reader
{
    const BYTE *data;
    DWORD size;
};

static void put_bytes(struct der_writer *writer, const void *data, DWORD size)
{
    writer->used += size;
    if (writer->end) memcpy(writer->end - writer->used, data, size);
}

static void put_byte(struct der_writer *writer, BYTE value)
{
    put_bytes(writer, &value, 1);
}

static void put_header(struct der_writer *writer, BYTE tag, DWORD start)
{
    DWORD size = writer->used - start, count = 0;

    assert(writer->used >= start);
    if (size < 0x80)
        put_byte(writer, (BYTE)size);
    else
    {
        for (; size; size >>= 8, count++) put_byte(writer, (BYTE)size);
        put_byte(writer, (BYTE)(0x80 | count));
    }
    put_byte(writer, tag);
}

static void put_value(struct der_writer *writer, BYTE tag, const BYTE *data, DWORD size)
{
    DWORD start = writer->used;

    put_bytes(writer, data, size);
    put_header(writer, tag, start);
}

static void put_integer(struct der_writer *writer, const BYTE *data, DWORD size)
{
    DWORD start = writer->used;

    assert(size);
    while (size > 1 && !*data)
    {
        data++;
        size--;
    }
    put_bytes(writer, data, size);
    if (*data & 0x80) put_byte(writer, 0);
    put_header(writer, DER_INTEGER, start);
}

static void put_small_integer(struct der_writer *writer, BYTE value)
{
    put_integer(writer, &value, 1);
}

static void write_rsa(struct der_writer *writer, const BCRYPT_RSAKEY_BLOB *blob)
{
    const BYTE *exponent = (const BYTE *)(blob + 1), *modulus = exponent + blob->cbPublicExp;
    const BYTE *prime1 = modulus + blob->cbModulus, *prime2 = prime1 + blob->cbPrime1;
    const BYTE *exponent1 = prime2 + blob->cbPrime2, *exponent2 = exponent1 + blob->cbPrime1;
    const BYTE *coefficient = exponent2 + blob->cbPrime2, *private = coefficient + blob->cbPrime1;
    DWORD start;

    put_integer(writer, coefficient, blob->cbPrime1);
    put_integer(writer, exponent2, blob->cbPrime2);
    put_integer(writer, exponent1, blob->cbPrime1);
    put_integer(writer, prime2, blob->cbPrime2);
    put_integer(writer, prime1, blob->cbPrime1);
    put_integer(writer, private, blob->cbModulus);
    put_integer(writer, exponent, blob->cbPublicExp);
    put_integer(writer, modulus, blob->cbModulus);
    put_small_integer(writer, 0);
    put_header(writer, DER_SEQUENCE, 0);
    put_header(writer, DER_OCTET_STRING, 0);

    start = writer->used;
    put_header(writer, DER_NULL, start);
    put_value(writer, DER_OID, rsa_oid, sizeof(rsa_oid));
    put_header(writer, DER_SEQUENCE, start);
    put_small_integer(writer, 0);
    put_header(writer, DER_SEQUENCE, 0);
}

static void write_ecc(struct der_writer *writer, const BCRYPT_ECCKEY_BLOB *blob, const BYTE *curve_oid,
                      DWORD curve_oid_size, BOOL ecdh)
{
    const BYTE *public = (const BYTE *)(blob + 1), *private = public + blob->cbKey * 2;
    DWORD key, start;

    put_byte(writer, ecdh ? KEY_USAGE_SIGNATURE | KEY_USAGE_AGREEMENT : KEY_USAGE_SIGNATURE);
    put_byte(writer, 0);
    put_header(writer, DER_BIT_STRING, 0);
    put_header(writer, DER_SET, 0);
    put_value(writer, DER_OID, key_usage_oid, sizeof(key_usage_oid));
    put_header(writer, DER_SEQUENCE, 0);
    put_header(writer, DER_CONTEXT_0, 0);

    key = writer->used;
    put_bytes(writer, public, blob->cbKey * 2);
    put_byte(writer, 4);
    put_byte(writer, 0);
    put_header(writer, DER_BIT_STRING, key);
    put_header(writer, DER_CONTEXT_1, key);
    start = writer->used;
    put_value(writer, DER_OID, curve_oid, curve_oid_size);
    put_header(writer, DER_CONTEXT_0, start);
    put_value(writer, DER_OCTET_STRING, private, blob->cbKey);
    put_small_integer(writer, 1);
    put_header(writer, DER_SEQUENCE, key);
    put_header(writer, DER_OCTET_STRING, key);

    start = writer->used;
    put_value(writer, DER_OID, curve_oid, curve_oid_size);
    put_value(writer, DER_OID, ecc_oid, sizeof(ecc_oid));
    put_header(writer, DER_SEQUENCE, start);
    put_small_integer(writer, 0);
    put_header(writer, DER_SEQUENCE, 0);
}

DWORD pkcs8_encode_rsa(const BYTE *blob, DWORD blob_size, BYTE *output)
{
    const BCRYPT_RSAKEY_BLOB *key = (const BCRYPT_RSAKEY_BLOB *)blob;
    struct der_writer writer = { NULL, 0 };

    assert(blob_size == sizeof(*key) + key->cbPublicExp + key->cbModulus * 2 + key->cbPrime1 * 3 + key->cbPrime2 * 2);
    write_rsa(&writer, key);
    if (output)
    {
        writer.end = output + writer.used;
        writer.used = 0;
        write_rsa(&writer, key);
        assert(writer.end - writer.used == output);
    }
    return writer.used;
}

DWORD pkcs8_encode_ecc(const BYTE *blob, DWORD blob_size, const BYTE *curve_oid, DWORD curve_oid_size, BOOL ecdh, BYTE *output)
{
    const BCRYPT_ECCKEY_BLOB *key = (const BCRYPT_ECCKEY_BLOB *)blob;
    struct der_writer writer = { NULL, 0 };

    assert(blob_size == sizeof(*key) + key->cbKey * 3);
    write_ecc(&writer, key, curve_oid, curve_oid_size, ecdh);
    if (output)
    {
        writer.end = output + writer.used;
        writer.used = 0;
        write_ecc(&writer, key, curve_oid, curve_oid_size, ecdh);
        assert(writer.end - writer.used == output);
    }
    return writer.used;
}

static BOOL get_value(struct der_reader *reader, BYTE tag, struct der_reader *value)
{
    DWORD size, count, pos = 2;

    if (reader->size < 2 || reader->data[0] != tag) return FALSE;
    size = reader->data[1];
    if (size & 0x80)
    {
        count = size & 0x7f;
        if (!count || count > sizeof(DWORD) || count > reader->size - pos) return FALSE;
        for (size = 0; count; count--) size = size << 8 | reader->data[pos++];
    }
    if (size > reader->size - pos) return FALSE;
    value->data = reader->data + pos;
    value->size = size;
    reader->data += pos + size;
    reader->size -= pos + size;
    return TRUE;
}

static BOOL get_integer(struct der_reader *reader, struct der_reader *value)
{
    if (!get_value(reader, DER_INTEGER, value) || !value->size || (value->data[0] & 0x80)) return FALSE;
    while (value->size > 1 && !value->data[0])
    {
        value->data++;
        value->size--;
    }
    return TRUE;
}

static BOOL is_oid(const struct der_reader *value, const BYTE *oid, DWORD size)
{
    return value->size == size && !memcmp(value->data, oid, size);
}

static BYTE *copy_padded(BYTE *output, const struct der_reader *value, DWORD size)
{
    assert(value->size <= size);
    memset(output, 0, size - value->size);
    memcpy(output + size - value->size, value->data, value->size);
    return output + size;
}

static SECURITY_STATUS decode_rsa(struct der_reader *reader, struct pkcs8_key *key)
{
    struct der_reader sequence, version, modulus, exponent, private, prime1, prime2, exponent1, exponent2, coefficient;
    BCRYPT_RSAKEY_BLOB *blob;
    DWORD bits;
    BYTE *pos;

    if (!get_value(reader, DER_SEQUENCE, &sequence) || !get_integer(&sequence, &version) ||
        !get_integer(&sequence, &modulus) || !get_integer(&sequence, &exponent) || !get_integer(&sequence, &private) ||
        !get_integer(&sequence, &prime1) || !get_integer(&sequence, &prime2) || !get_integer(&sequence, &exponent1) ||
        !get_integer(&sequence, &exponent2) || !get_integer(&sequence, &coefficient) || !modulus.data[0])
        return CRYPT_E_BAD_ENCODE;
    if (private.size > modulus.size || exponent1.size > prime1.size || exponent2.size > prime2.size ||
        coefficient.size > prime1.size)
        return CRYPT_E_BAD_ENCODE;

    for (bits = modulus.size * 8; !(modulus.data[0] >> ((bits - 1) % 8) & 1); bits--);
    key->blob_size = sizeof(*blob) + exponent.size + modulus.size * 2 + prime1.size * 3 + prime2.size * 2;
    if (!(blob = malloc(key->blob_size))) return NTE_NO_MEMORY;
    blob->Magic = BCRYPT_RSAFULLPRIVATE_MAGIC;
    blob->BitLength = bits;
    blob->cbPublicExp = exponent.size;
    blob->cbModulus = modulus.size;
    blob->cbPrime1 = prime1.size;
    blob->cbPrime2 = prime2.size;
    pos = copy_padded((BYTE *)(blob + 1), &exponent, exponent.size);
    pos = copy_padded(pos, &modulus, modulus.size);
    pos = copy_padded(pos, &prime1, prime1.size);
    pos = copy_padded(pos, &prime2, prime2.size);
    pos = copy_padded(pos, &exponent1, prime1.size);
    pos = copy_padded(pos, &exponent2, prime2.size);
    pos = copy_padded(pos, &coefficient, prime1.size);
    pos = copy_padded(pos, &private, modulus.size);
    assert(pos == (BYTE *)blob + key->blob_size);
    key->blob = (BYTE *)blob;
    key->rsa = TRUE;
    return ERROR_SUCCESS;
}

static SECURITY_STATUS decode_ecc(struct der_reader *reader, struct pkcs8_key *key)
{
    struct der_reader sequence, version, private, value, public;
    BCRYPT_ECCKEY_BLOB *blob;
    DWORD size;
    BYTE *pos;

    if (!get_value(reader, DER_SEQUENCE, &sequence) || !get_integer(&sequence, &version) ||
        !get_value(&sequence, DER_OCTET_STRING, &private))
        return CRYPT_E_BAD_ENCODE;
    get_value(&sequence, DER_CONTEXT_0, &value);
    /* TODO: a key without its public point is refused; the point would have to be computed */
    if (!get_value(&sequence, DER_CONTEXT_1, &value)) return NTE_NOT_SUPPORTED;
    if (!get_value(&value, DER_BIT_STRING, &public) || public.size < 4 || public.data[0] || public.size % 2)
        return CRYPT_E_BAD_ENCODE;
    if (public.data[1] != 4) return NTE_NOT_SUPPORTED;
    size = (public.size - 2) / 2;
    if (private.size > size) return CRYPT_E_BAD_ENCODE;

    key->blob_size = sizeof(*blob) + size * 3;
    if (!(blob = malloc(key->blob_size))) return NTE_NO_MEMORY;
    blob->dwMagic = 0;
    blob->cbKey = size;
    pos = (BYTE *)(blob + 1);
    memcpy(pos, public.data + 2, size * 2);
    pos = copy_padded(pos + size * 2, &private, size);
    assert(pos == (BYTE *)blob + key->blob_size);
    key->blob = (BYTE *)blob;
    return ERROR_SUCCESS;
}

static BOOL has_agreement_usage(struct der_reader attributes)
{
    struct der_reader attribute, oid, values, usage;

    while (get_value(&attributes, DER_SEQUENCE, &attribute))
    {
        if (get_value(&attribute, DER_OID, &oid) && is_oid(&oid, key_usage_oid, sizeof(key_usage_oid)) &&
            get_value(&attribute, DER_SET, &values) && get_value(&values, DER_BIT_STRING, &usage) && usage.size >= 2)
            return !!(usage.data[1] & KEY_USAGE_AGREEMENT);
    }
    return FALSE;
}

SECURITY_STATUS pkcs8_decode(const BYTE *data, DWORD size, struct pkcs8_key *key)
{
    struct der_reader reader = { data, size }, info, version, algorithm, oid, curve, private, attributes;
    SECURITY_STATUS ret;

    memset(key, 0, sizeof(*key));
    if (!get_value(&reader, DER_SEQUENCE, &info) || !get_integer(&info, &version) ||
        !get_value(&info, DER_SEQUENCE, &algorithm) || !get_value(&algorithm, DER_OID, &oid) ||
        !get_value(&info, DER_OCTET_STRING, &private))
        return CRYPT_E_BAD_ENCODE;

    if (is_oid(&oid, rsa_oid, sizeof(rsa_oid))) return decode_rsa(&private, key);
    if (!is_oid(&oid, ecc_oid, sizeof(ecc_oid))) return NTE_NOT_SUPPORTED;
    if (!get_value(&algorithm, DER_OID, &curve)) return NTE_NOT_SUPPORTED;
    if ((ret = decode_ecc(&private, key))) return ret;
    key->curve_oid = curve.data;
    key->curve_oid_size = curve.size;
    if (get_value(&info, DER_CONTEXT_0, &attributes)) key->ecdh = has_agreement_usage(attributes);
    return ERROR_SUCCESS;
}
