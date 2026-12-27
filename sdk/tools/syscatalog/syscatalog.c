/*
 * PROJECT:     LiberNT build tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the PE files of an image in signed catalogs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <mbedtls/bignum.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/rsa.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>

#define KEY_BITS 3072
#define SHA1_SIZE 20
#define SHA256_SIZE 32

enum
{
    DER_BOOLEAN = 0x01, DER_INTEGER = 0x02, DER_BIT_STRING = 0x03, DER_OCTET_STRING = 0x04, DER_NULL = 0x05, DER_OID = 0x06,
    DER_UTF8_STRING = 0x0c, DER_UTC_TIME = 0x17, DER_BMP_STRING = 0x1e, DER_SEQUENCE = 0x30, DER_SET = 0x31,
    DER_CONTEXT = 0x80, DER_CONTEXT_CONSTRUCTED = 0xa0
};

typedef struct
{
    unsigned char *data;
    size_t size, room;
} blob_t;

typedef struct
{
    unsigned char sha1[SHA1_SIZE], sha256[SHA256_SIZE];
} member_t;

typedef struct
{
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context random;
    mbedtls_rsa_context rsa;
} signer_t;

static void fail(const char *what, const char *name)
{
    fprintf(stderr, "syscatalog: %s: %s\n", what, name);
    exit(1);
}

static void put(blob_t *blob, const void *data, size_t size)
{
    if (size > SIZE_MAX / 2 - blob->size)
        fail("too large", "output");
    if (blob->size + size > blob->room)
    {
        blob->room = (blob->size + size) * 2;
        if (!(blob->data = realloc(blob->data, blob->room)))
            fail("out of memory", "output");
    }
    if (size)
        memcpy(blob->data + blob->size, data, size);
    blob->size += size;
}

static size_t der_length(unsigned char *out, size_t size)
{
    size_t count = 0, i;

    if (size < 0x80)
    {
        out[0] = (unsigned char)size;
        return 1;
    }
    for (i = size; i; i >>= 8)
        count++;
    out[0] = (unsigned char)(0x80 | count);
    for (i = 0; i < count; i++)
        out[1 + i] = (unsigned char)(size >> (8 * (count - 1 - i)));
    return 1 + count;
}

static void der(blob_t *blob, unsigned char tag, const void *data, size_t size)
{
    unsigned char header[2 + sizeof(size_t)];

    header[0] = tag;
    put(blob, header, 1 + der_length(header + 1, size));
    put(blob, data, size);
}

static size_t der_open(blob_t *blob, unsigned char tag)
{
    put(blob, &tag, 1);
    return blob->size;
}

static void der_close(blob_t *blob, size_t start)
{
    unsigned char length[1 + sizeof(size_t)];
    size_t size = blob->size - start, count = der_length(length, size);

    put(blob, length, count);
    memmove(blob->data + start + count, blob->data + start, size);
    memcpy(blob->data + start, length, count);
}

static void der_oid(blob_t *blob, const char *text)
{
    unsigned char out[32];
    size_t size = 1;
    char *next;
    unsigned long value;

    out[0] = (unsigned char)(40 * strtoul(text, &next, 10));
    out[0] = (unsigned char)(out[0] + strtoul(next + 1, &next, 10));
    while (*next)
    {
        unsigned char part[5];
        int count = 0;

        value = strtoul(next + 1, &next, 10);
        do
            part[count++] = (unsigned char)(value & 0x7f);
        while ((value >>= 7) != 0);
        while (count--)
            out[size++] = (unsigned char)(part[count] | (count ? 0x80 : 0));
    }
    der(blob, DER_OID, out, size);
}

static void der_unsigned(blob_t *blob, const unsigned char *data, size_t size)
{
    size_t start = der_open(blob, DER_INTEGER);

    while (size > 1 && !data[0])
        data++, size--;
    if (data[0] & 0x80)
        put(blob, "", 1);
    put(blob, data, size);
    der_close(blob, start);
}

static void der_number(blob_t *blob, unsigned int value)
{
    unsigned char data[4] = { (unsigned char)(value >> 24), (unsigned char)(value >> 16), (unsigned char)(value >> 8), (unsigned char)value };

    der_unsigned(blob, data, sizeof(data));
}

static void der_mpi(blob_t *blob, const mbedtls_mpi *value)
{
    unsigned char data[KEY_BITS / 8];

    if (mbedtls_mpi_write_binary(value, data, sizeof(data)))
        fail("key too large", "RSA");
    der_unsigned(blob, data, sizeof(data));
}

static void der_wide(blob_t *blob, unsigned char tag, const char *text)
{
    size_t start = der_open(blob, tag);

    for (; *text; text++)
    {
        unsigned char wide[2] = { 0, (unsigned char)*text };

        put(blob, wide, sizeof(wide));
    }
    der_close(blob, start);
}

static void der_algorithm(blob_t *blob, const char *oid)
{
    size_t start = der_open(blob, DER_SEQUENCE);

    der_oid(blob, oid);
    der(blob, DER_NULL, NULL, 0);
    der_close(blob, start);
}

static int read_file(const char *name, blob_t *blob)
{
    FILE *file = fopen(name, "rb");
    unsigned char buffer[65536];
    size_t got;

    blob->size = 0;
    if (!file)
        return 0;
    while ((got = fread(buffer, 1, sizeof(buffer), file)) != 0)
        put(blob, buffer, got);
    if (ferror(file))
        fail("cannot read", name);
    fclose(file);
    return 1;
}

/* An unchanged file keeps its time stamp, so nothing that depends on it is built again */
static void write_file(const char *name, const blob_t *blob, int private_file)
{
    char temporary[4096];
    blob_t old = { 0 };
    FILE *file;
    int same = read_file(name, &old) && old.size == blob->size && !memcmp(old.data, blob->data, blob->size);

    free(old.data);
    if (same)
        return;
    if (snprintf(temporary, sizeof(temporary), "%s.%ld", name, (long)getpid()) >= (int)sizeof(temporary))
        fail("name too long", name);
    remove(temporary);
#ifndef _WIN32
    {
        int descriptor = open(temporary, O_CREAT | O_EXCL | O_WRONLY, private_file ? 0600 : 0644);

        file = descriptor < 0 ? NULL : fdopen(descriptor, "wb");
    }
#else
    (void)private_file;
    file = fopen(temporary, "wb");
#endif
    if (!file || fwrite(blob->data, 1, blob->size, file) != blob->size || fclose(file))
        fail("cannot write", temporary);
#ifdef _WIN32
    remove(name);
#endif
    if (rename(temporary, name))
        fail("cannot rename", temporary);
}

static void signer_open(signer_t *signer)
{
    mbedtls_entropy_init(&signer->entropy);
    mbedtls_ctr_drbg_init(&signer->random);
    mbedtls_rsa_init(&signer->rsa);
    if (mbedtls_ctr_drbg_seed(&signer->random, mbedtls_entropy_func, &signer->entropy, NULL, 0))
        fail("no random numbers", "entropy source");
}

static void signer_close(signer_t *signer)
{
    mbedtls_rsa_free(&signer->rsa);
    mbedtls_ctr_drbg_free(&signer->random);
    mbedtls_entropy_free(&signer->entropy);
}

static void sign_data(signer_t *signer, const void *data, size_t size, unsigned char signature[KEY_BITS / 8])
{
    unsigned char hash[SHA256_SIZE];

    if (mbedtls_sha256(data, size, hash, 0) ||
        mbedtls_rsa_pkcs1_sign(&signer->rsa, mbedtls_ctr_drbg_random, &signer->random, MBEDTLS_MD_SHA256, sizeof(hash), hash, signature))
        fail("cannot sign", "RSA");
}

/* The key file holds an RSAPrivateKey (RFC 8017, A.1.2) */
static void save_key(signer_t *signer, const char *name)
{
    mbedtls_mpi part[8];
    blob_t blob = { 0 };
    size_t start;
    int i;

    for (i = 0; i < 8; i++)
        mbedtls_mpi_init(&part[i]);
    if (mbedtls_rsa_export(&signer->rsa, &part[0], &part[3], &part[4], &part[2], &part[1]) ||
        mbedtls_rsa_export_crt(&signer->rsa, &part[5], &part[6], &part[7]))
        fail("cannot export the key", name);
    start = der_open(&blob, DER_SEQUENCE);
    der_number(&blob, 0);
    for (i = 0; i < 8; i++)
    {
        der_mpi(&blob, &part[i]);
        mbedtls_mpi_free(&part[i]);
    }
    der_close(&blob, start);
    write_file(name, &blob, 1);
    memset(blob.data, 0, blob.size);
    free(blob.data);
}

static int der_next(const unsigned char **data, const unsigned char *end, unsigned char tag, const unsigned char **value, size_t *size)
{
    size_t length, count;

    if (end - *data < 2 || (*data)[0] != tag)
        return 0;
    length = (*data)[1];
    *data += 2;
    if (length & 0x80)
    {
        count = length & 0x7f;
        if (!count || count > 4 || (size_t)(end - *data) < count)
            return 0;
        for (length = 0; count; count--)
            length = length << 8 | *(*data)++;
    }
    if ((size_t)(end - *data) < length)
        return 0;
    *value = *data;
    *size = length;
    *data += length;
    return 1;
}

static void load_key(signer_t *signer, const char *name)
{
    const unsigned char *data, *end, *value[9];
    blob_t blob = { 0 };
    size_t size[9];
    int i;

    if (!read_file(name, &blob))
        fail("cannot open", name);
    data = blob.data;
    if (!der_next(&data, blob.data + blob.size, DER_SEQUENCE, &value[0], &size[0]))
        fail("not a private key", name);
    data = value[0];
    end = data + size[0];
    for (i = 0; i < 9; i++)
    {
        if (!der_next(&data, end, DER_INTEGER, &value[i], &size[i]))
            fail("not a private key", name);
    }
    if (mbedtls_rsa_import_raw(&signer->rsa, value[1], size[1], value[4], size[4], value[5], size[5], value[3], size[3], value[2], size[2]) ||
        mbedtls_rsa_complete(&signer->rsa) || mbedtls_rsa_check_privkey(&signer->rsa) || mbedtls_rsa_get_len(&signer->rsa) != KEY_BITS / 8)
        fail("not a usable private key", name);
    memset(blob.data, 0, blob.size);
    free(blob.data);
}

static void put_name(blob_t *blob)
{
    static const char name[] = "LiberNT system files";
    size_t sequence = der_open(blob, DER_SEQUENCE), set = der_open(blob, DER_SET), pair = der_open(blob, DER_SEQUENCE);

    der_oid(blob, "2.5.4.3");
    der(blob, DER_UTF8_STRING, name, sizeof(name) - 1);
    der_close(blob, pair);
    der_close(blob, set);
    der_close(blob, sequence);
}

static void put_extension(blob_t *blob, const char *oid, int critical, const void *value, size_t size)
{
    size_t start = der_open(blob, DER_SEQUENCE);

    der_oid(blob, oid);
    if (critical)
        der(blob, DER_BOOLEAN, "\xff", 1);
    der(blob, DER_OCTET_STRING, value, size);
    der_close(blob, start);
}

static void make_certificate(signer_t *signer, blob_t *certificate)
{
    unsigned char serial[16], identifier[SHA1_SIZE], signature[KEY_BITS / 8];
    blob_t body = { 0 }, key = { 0 }, value = { 0 };
    mbedtls_mpi modulus, exponent;
    size_t tbs, start, inner;

    mbedtls_mpi_init(&modulus);
    mbedtls_mpi_init(&exponent);
    if (mbedtls_rsa_export(&signer->rsa, &modulus, NULL, NULL, NULL, &exponent) ||
        mbedtls_ctr_drbg_random(&signer->random, serial, sizeof(serial)))
        fail("cannot export the key", "RSA");
    serial[0] = (unsigned char)((serial[0] & 0x7f) | 0x40);
    start = der_open(&key, DER_SEQUENCE);
    der_mpi(&key, &modulus);
    der_mpi(&key, &exponent);
    der_close(&key, start);
    if (mbedtls_sha1(key.data, key.size, identifier))
        fail("cannot hash", "public key");

    tbs = der_open(&body, DER_SEQUENCE);
    start = der_open(&body, DER_CONTEXT_CONSTRUCTED | 0);
    der_number(&body, 2);
    der_close(&body, start);
    der_unsigned(&body, serial, sizeof(serial));
    der_algorithm(&body, "1.2.840.113549.1.1.11");
    put_name(&body);
    start = der_open(&body, DER_SEQUENCE);
    der(&body, DER_UTC_TIME, "260101000000Z", 13);
    der(&body, DER_UTC_TIME, "460101000000Z", 13);
    der_close(&body, start);
    put_name(&body);
    start = der_open(&body, DER_SEQUENCE);
    der_algorithm(&body, "1.2.840.113549.1.1.1");
    inner = der_open(&body, DER_BIT_STRING);
    put(&body, "", 1);
    put(&body, key.data, key.size);
    der_close(&body, inner);
    der_close(&body, start);

    start = der_open(&body, DER_CONTEXT_CONSTRUCTED | 3);
    inner = der_open(&body, DER_SEQUENCE);
    put_extension(&body, "2.5.29.19", 1, "\x30\x00", 2);
    put_extension(&body, "2.5.29.15", 1, "\x03\x02\x07\x80", 4);
    {
        size_t usage = der_open(&value, DER_SEQUENCE);

        der_oid(&value, "1.3.6.1.5.5.7.3.3");
        der_close(&value, usage);
    }
    put_extension(&body, "2.5.29.37", 0, value.data, value.size);
    value.size = 0;
    der(&value, DER_OCTET_STRING, identifier, sizeof(identifier));
    put_extension(&body, "2.5.29.14", 0, value.data, value.size);
    der_close(&body, inner);
    der_close(&body, start);
    der_close(&body, tbs);

    sign_data(signer, body.data, body.size, signature);
    start = der_open(certificate, DER_SEQUENCE);
    put(certificate, body.data, body.size);
    der_algorithm(certificate, "1.2.840.113549.1.1.11");
    inner = der_open(certificate, DER_BIT_STRING);
    put(certificate, "", 1);
    put(certificate, signature, sizeof(signature));
    der_close(certificate, inner);
    der_close(certificate, start);

    mbedtls_mpi_free(&modulus);
    mbedtls_mpi_free(&exponent);
    free(body.data);
    free(key.data);
    free(value.data);
}

static void write_header(const char *name, const blob_t *certificate)
{
    static const char start[] = "/* The certificate that signs the catalog of the system files in this build */\n"
                                "static const BYTE system_files_root[] = {";
    char item[16];
    blob_t text = { 0 };
    size_t i;

    put(&text, start, sizeof(start) - 1);
    for (i = 0; i < certificate->size; i++)
        put(&text, item, (size_t)snprintf(item, sizeof(item), "%s0x%02x,", i % 16 ? "" : "\n", certificate->data[i]));
    put(&text, "\n};\n", 4);
    write_file(name, &text, 0);
    free(text.data);
}

static unsigned int read32(const unsigned char *data)
{
    return data[0] | (unsigned int)data[1] << 8 | (unsigned int)data[2] << 16 | (unsigned int)data[3] << 24;
}

/* The Authenticode digest leaves out the checksum, the certificate directory entry and the certificates at the end of the file */
static int hash_image(const blob_t *file, member_t *member)
{
    static const unsigned char zero[8];
    const unsigned char *data = file->data;
    mbedtls_sha1_context sha1;
    mbedtls_sha256_context sha256;
    size_t header, checksum, directories, security, end, part[3][2], padding;
    unsigned int magic;
    int i, error = 0;

    if (file->size < 0x40 || data[0] != 'M' || data[1] != 'Z')
        return 0;
    header = read32(data + 0x3c);
    if (header > file->size || file->size - header < 24 + 112 + 5 * 8 || memcmp(data + header, "PE\0\0", 4))
        return 0;
    magic = read32(data + header + 24) & 0xffff;
    if (magic != 0x10b && magic != 0x20b)
        return 0;
    checksum = header + 24 + 64;
    directories = header + 24 + (magic == 0x20b ? 112 : 96);
    security = directories + 4 * 8;
    if (read32(data + directories - 4) < 5)
        return 0;
    end = file->size;
    if (read32(data + security + 4))
    {
        end = read32(data + security);
        if (end < security + 8 || end > file->size || file->size - end != read32(data + security + 4))
            return 0;
    }

    part[0][0] = 0, part[0][1] = checksum;
    part[1][0] = checksum + 4, part[1][1] = security;
    part[2][0] = security + 8, part[2][1] = end;
    padding = (8 - end % 8) % 8;
    mbedtls_sha1_init(&sha1);
    mbedtls_sha256_init(&sha256);
    error |= mbedtls_sha1_starts(&sha1) | mbedtls_sha256_starts(&sha256, 0);
    for (i = 0; i < 3; i++)
    {
        error |= mbedtls_sha1_update(&sha1, data + part[i][0], part[i][1] - part[i][0]);
        error |= mbedtls_sha256_update(&sha256, data + part[i][0], part[i][1] - part[i][0]);
    }
    error |= mbedtls_sha1_update(&sha1, zero, padding) | mbedtls_sha256_update(&sha256, zero, padding);
    error |= mbedtls_sha1_finish(&sha1, member->sha1) | mbedtls_sha256_finish(&sha256, member->sha256);
    mbedtls_sha1_free(&sha1);
    mbedtls_sha256_free(&sha256);
    if (error)
        fail("cannot hash", "image");
    return 1;
}

static int compare_sha1(const void *left, const void *right)
{
    return memcmp(((const member_t *)left)->sha1, ((const member_t *)right)->sha1, SHA1_SIZE);
}

static int compare_sha256(const void *left, const void *right)
{
    return memcmp(((const member_t *)left)->sha256, ((const member_t *)right)->sha256, SHA256_SIZE);
}

static void put_indirect_data(blob_t *blob, const char *algorithm, const unsigned char *hash, size_t size)
{
    size_t attribute = der_open(blob, DER_SEQUENCE), set, data, start, image, link, file;

    der_oid(blob, "1.3.6.1.4.1.311.2.1.4");
    set = der_open(blob, DER_SET);
    data = der_open(blob, DER_SEQUENCE);
    start = der_open(blob, DER_SEQUENCE);
    der_oid(blob, "1.3.6.1.4.1.311.2.1.15");
    image = der_open(blob, DER_SEQUENCE);
    der(blob, DER_BIT_STRING, "", 1);
    link = der_open(blob, DER_CONTEXT_CONSTRUCTED | 0);
    file = der_open(blob, DER_CONTEXT_CONSTRUCTED | 2);
    der_wide(blob, DER_CONTEXT | 0, "<<<Obsolete>>>");
    der_close(blob, file);
    der_close(blob, link);
    der_close(blob, image);
    der_close(blob, start);
    start = der_open(blob, DER_SEQUENCE);
    der_algorithm(blob, algorithm);
    der(blob, DER_OCTET_STRING, hash, size);
    der_close(blob, start);
    der_close(blob, data);
    der_close(blob, set);
    der_close(blob, attribute);
}

static void put_member(blob_t *blob, const member_t *member, int version2)
{
    size_t start = der_open(blob, DER_SEQUENCE), set, attribute, value, info;
    unsigned char tag[SHA1_SIZE * 4 + 2] = { 0 };
    int i;

    if (version2)
    {
        der(blob, DER_OCTET_STRING, member->sha256, SHA256_SIZE);
    }
    else
    {
        for (i = 0; i < SHA1_SIZE * 2; i++)
            tag[i * 2] = (unsigned char)"0123456789ABCDEF"[member->sha1[i / 2] >> (i % 2 ? 0 : 4) & 15];
        der(blob, DER_OCTET_STRING, tag, sizeof(tag));
    }

    set = der_open(blob, DER_SET);
    if (version2)
    {
        attribute = der_open(blob, DER_SEQUENCE);
        der_oid(blob, "1.3.6.1.4.1.311.12.2.3");
        value = der_open(blob, DER_SET);
        der(blob, DER_CONTEXT | 0, NULL, 0);
        der_close(blob, value);
        der_close(blob, attribute);
        put_indirect_data(blob, "2.16.840.1.101.3.4.2.1", member->sha256, SHA256_SIZE);
    }
    else
    {
        attribute = der_open(blob, DER_SEQUENCE);
        der_oid(blob, "1.3.6.1.4.1.311.12.2.2");
        value = der_open(blob, DER_SET);
        info = der_open(blob, DER_SEQUENCE);
        der_wide(blob, DER_BMP_STRING, "{C689AAB8-8E78-11D0-8C47-00C04FC295EE}");
        der_number(blob, 0x200);
        der_close(blob, info);
        der_close(blob, value);
        der_close(blob, attribute);
        put_indirect_data(blob, "1.3.14.3.2.26", member->sha1, SHA1_SIZE);
    }
    der_close(blob, set);
    der_close(blob, start);
}

static void put_attribute(blob_t *blob, const char *oid, const blob_t *value)
{
    size_t start = der_open(blob, DER_SEQUENCE), set;

    der_oid(blob, oid);
    set = der_open(blob, DER_SET);
    put(blob, value->data, value->size);
    der_close(blob, set);
    der_close(blob, start);
}

static void write_catalog(signer_t *signer, const blob_t *certificate, member_t *members, size_t count, int version2, const char *name)
{
    unsigned char hash[SHA256_SIZE], signature[KEY_BITS / 8];
    blob_t list = { 0 }, attributes = { 0 }, value = { 0 }, catalog = { 0 };
    const unsigned char *data, *end, *serial;
    size_t start, inner, message, content, i, serial_size;

    /* The identifier follows from the members, so the same files give the same list */
    qsort(members, count, sizeof(*members), version2 ? compare_sha256 : compare_sha1);
    if (mbedtls_sha256((const unsigned char *)members, count * sizeof(*members), hash, 0))
        fail("cannot hash", name);

    start = der_open(&list, DER_SEQUENCE);
    der_oid(&list, "1.3.6.1.4.1.311.12.1.1");
    der_close(&list, start);
    der(&list, DER_OCTET_STRING, hash, 16);
    der(&list, DER_UTC_TIME, "260101000000Z", 13);
    der_algorithm(&list, version2 ? "1.3.6.1.4.1.311.12.1.3" : "1.3.6.1.4.1.311.12.1.2");
    start = der_open(&list, DER_SEQUENCE);
    for (i = 0; i < count; i++)
    {
        blob_t member = { 0 };

        if (i && !(version2 ? compare_sha256 : compare_sha1)(&members[i - 1], &members[i]))
            continue;
        put_member(&member, &members[i], version2);
        put(&list, member.data, member.size);
        free(member.data);
    }
    der_close(&list, start);

    if (mbedtls_sha256(list.data, list.size, hash, 0))
        fail("cannot hash", name);
    der_oid(&value, "1.3.6.1.4.1.311.10.1");
    put_attribute(&attributes, "1.2.840.113549.1.9.3", &value);
    value.size = 0;
    der(&value, DER_OCTET_STRING, hash, sizeof(hash));
    put_attribute(&attributes, "1.2.840.113549.1.9.4", &value);
    value.size = 0;
    der(&value, DER_SET, attributes.data, attributes.size);
    sign_data(signer, value.data, value.size, signature);

    data = certificate->data;
    if (!der_next(&data, certificate->data + certificate->size, DER_SEQUENCE, &serial, &serial_size))
        fail("not a certificate", "signer");
    data = serial;
    end = serial + serial_size;
    if (!der_next(&data, end, DER_SEQUENCE, &serial, &serial_size))
        fail("not a certificate", "signer");
    data = serial;
    end = serial + serial_size;
    if (!der_next(&data, end, DER_CONTEXT_CONSTRUCTED | 0, &serial, &serial_size) || !der_next(&data, end, DER_INTEGER, &serial, &serial_size))
        fail("not a certificate", "signer");

    message = der_open(&catalog, DER_SEQUENCE);
    der_oid(&catalog, "1.2.840.113549.1.7.2");
    content = der_open(&catalog, DER_CONTEXT_CONSTRUCTED | 0);
    inner = der_open(&catalog, DER_SEQUENCE);
    der_number(&catalog, 1);
    start = der_open(&catalog, DER_SET);
    der_algorithm(&catalog, "2.16.840.1.101.3.4.2.1");
    der_close(&catalog, start);
    start = der_open(&catalog, DER_SEQUENCE);
    der_oid(&catalog, "1.3.6.1.4.1.311.10.1");
    {
        size_t outer = der_open(&catalog, DER_CONTEXT_CONSTRUCTED | 0);

        der(&catalog, DER_SEQUENCE, list.data, list.size);
        der_close(&catalog, outer);
    }
    der_close(&catalog, start);
    der(&catalog, DER_CONTEXT_CONSTRUCTED | 0, certificate->data, certificate->size);
    start = der_open(&catalog, DER_SET);
    {
        size_t info = der_open(&catalog, DER_SEQUENCE), issuer;

        der_number(&catalog, 1);
        issuer = der_open(&catalog, DER_SEQUENCE);
        put_name(&catalog);
        der(&catalog, DER_INTEGER, serial, serial_size);
        der_close(&catalog, issuer);
        der_algorithm(&catalog, "2.16.840.1.101.3.4.2.1");
        der(&catalog, DER_CONTEXT_CONSTRUCTED | 0, attributes.data, attributes.size);
        der_algorithm(&catalog, "1.2.840.113549.1.1.1");
        der(&catalog, DER_OCTET_STRING, signature, sizeof(signature));
        der_close(&catalog, info);
    }
    der_close(&catalog, start);
    der_close(&catalog, inner);
    der_close(&catalog, content);
    der_close(&catalog, message);
    write_file(name, &catalog, 0);

    free(list.data);
    free(attributes.data);
    free(value.data);
    free(catalog.data);
}

static int is_directory(const char *name)
{
    struct stat info;

    return !stat(name, &info) && (info.st_mode & S_IFMT) == S_IFDIR;
}

/* A list may name optional files before they exist, no image holds them then */
static int is_missing(const char *name)
{
    struct stat info;

    return stat(name, &info) && errno == ENOENT;
}

static int is_below(const char *name, const char *root)
{
    size_t size = strlen(root);

    return !strncmp(name, root, size) && (name[size] == '/' || name[size] == '\\');
}

static int command_key(char **argument)
{
    blob_t certificate = { 0 }, key = { 0 };
    signer_t signer;

    if (!read_file(argument[0], &key) || !read_file(argument[1], &certificate))
    {
        signer_open(&signer);
        if (mbedtls_rsa_gen_key(&signer.rsa, mbedtls_ctr_drbg_random, &signer.random, KEY_BITS, 65537))
            fail("cannot make a key", argument[0]);
        save_key(&signer, argument[0]);
        certificate.size = 0;
        make_certificate(&signer, &certificate);
        write_file(argument[1], &certificate, 0);
        signer_close(&signer);
    }
    if (key.data)
        memset(key.data, 0, key.size);
    write_header(argument[2], &certificate);
    free(key.data);
    free(certificate.data);
    return 0;
}

static int command_sign(char **argument)
{
    blob_t certificate = { 0 }, list = { 0 }, file = { 0 };
    member_t *members = NULL;
    size_t count = 0, room = 0;
    signer_t signer;
    char *line, *next;

    if (!read_file(argument[1], &certificate))
        fail("cannot open", argument[1]);
    if (!read_file(argument[3], &list))
        fail("cannot open", argument[3]);
    put(&list, "", 1);
    for (line = (char *)list.data; *line; line = next)
    {
        char *source = strchr(line, '=');

        next = line + strcspn(line, "\r\n");
        if (source && source < next)
            source++;
        else
            source = NULL;
        while (*next == '\r' || *next == '\n')
            *next++ = 0;
        if (!source || !is_below(source, argument[2]) || is_directory(source))
            continue;
        if (!strcmp(source, argument[4]) || !strcmp(source, argument[5]) || is_missing(source))
            continue;
        if (!read_file(source, &file))
            fail("cannot open", source);
        if (count == room && !(members = realloc(members, (room = room * 2 + 256) * sizeof(*members))))
            fail("out of memory", argument[3]);
        count += hash_image(&file, &members[count]);
    }
    if (!count)
        fail("no system files in", argument[3]);

    signer_open(&signer);
    load_key(&signer, argument[0]);
    write_catalog(&signer, &certificate, members, count, 0, argument[4]);
    write_catalog(&signer, &certificate, members, count, 1, argument[5]);
    signer_close(&signer);
    free(members);
    free(file.data);
    free(list.data);
    free(certificate.data);
    return 0;
}

int main(int count, char **argument)
{
    if (count == 5 && !strcmp(argument[1], "key"))
        return command_key(argument + 2);
    if (count == 8 && !strcmp(argument[1], "sign"))
        return command_sign(argument + 2);
    fprintf(stderr, "syscatalog key <key> <certificate> <header>\n"
                    "syscatalog sign <key> <certificate> <build directory> <image list> <SHA-1 catalog> <SHA-256 catalog>\n");
    return 2;
}
