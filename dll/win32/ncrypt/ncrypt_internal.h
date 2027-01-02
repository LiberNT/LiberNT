/*
 * Copyright (c) 2021 Santino Mazza
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <bcrypt.h>

enum algid
{
    /* symmetric */
    AES,
#ifdef __LIBERNT__
    RC2,
    TDES,
    DES,
    DESX,
    TDES_112,
#endif
    /* asymmetric */
    RSA,
    DSA,
    ECDSA,
    ECDSA_P256,
#ifdef __LIBERNT__
    ECDSA_P384,
    ECDSA_P521,
    ECDH,
    ECDH_P256,
    ECDH_P384,
    ECDH_P521,
#endif
};

struct key
{
    enum algid algid;
    BCRYPT_KEY_HANDLE bcrypt_key;
#ifdef __LIBERNT__
    BOOL finalized;
    BOOL imported;
    BOOL public_only;
    const struct ecc_curve *curve;
    BOOL unnamed_curve;
    WCHAR *name;
    DWORD flags;
    UCHAR iv[16];
#endif
};

struct storage_provider
{
#ifdef _MSC_VER
    char unused;
#endif
};

enum object_type
{
    KEY,
    STORAGE_PROVIDER,
#ifdef __LIBERNT__
    SECRET,
#endif
};

struct object_property
{
    WCHAR *key;
    DWORD value_size;
    void *value;
#ifdef __LIBERNT__
    BOOL custom;
#endif
};

#ifdef __LIBERNT__
#define NCRYPT_OBJECT_MAGIC 0x4A424F4E
#endif

struct object
{
#ifdef __LIBERNT__
    DWORD magic;
#endif
    enum object_type type;
    LONG refs;
    DWORD num_properties;
    struct object_property *properties;
    union
    {
        struct key key;
        struct storage_provider storage_provider;
#ifdef __LIBERNT__
        BCRYPT_SECRET_HANDLE secret;
#endif
    };
};

#ifdef __LIBERNT__
SECURITY_STATUS map_ntstatus(NTSTATUS status);
#endif
